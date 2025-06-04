/*
 * k_task.c
 *
 *  Created on: May 27, 2025
 *      Author:
 */

#include "k_task.h"
#include "common.h"
#include <stdio.h>
#include "stm32f4xx.h"  // or the appropriate family for your chip

uint32_t* ADDR_STACK;

TCB tcb_array[MAX_TASKS];
U8 tcb_used[MAX_TASKS];
task_t current_tid;
task_t ready_queue[MAX_TASKS-1];
int ready_head, ready_tail;
U32 stacks[MAX_TASKS*STACK_SIZE];
int initialized = 0;
int kernel_started = 0;
FreeSpace free_space[MAX_TASKS];

void null_task(void* args) {
	printf("In the Null Task!\r\n");
	osYield();
}

/*
 * Helper Functions
 */

// Update kernel's TCB object for a given task
void update_tcb(task_t tid, int task_state, void (*task_fn)(void* args), U16 stack_size, U32* stack_high) {
	tcb_array[tid].tid = tid;
	tcb_array[tid].stack_high = (U32)stack_high;
	tcb_array[tid].state = task_state;
	tcb_array[tid].ptask = task_fn;
	tcb_array[tid].stack_size = stack_size;
	tcb_used[tid] = 1;
}

// Retrieves first available tid to be given to new task
task_t assign_tid(){
	for (int i=0; i < MAX_TASKS; i++){
		if (tcb_used[i] == 0){
			return i;
		}
	}

	return 0;
}

// Initializes stack for a new task
void init_stack(task_t tid, void (*task_fn)(void*), U32* stack_ptr) {
	// MDV Need to figure out a space for the stack before we start messing with it
	// or return error if there's no room for the stack
    U32* sp = stack_ptr;

    *(--sp) = 1 << 24;           // xPSR
    *(--sp) = (U32)task_fn;      // PC
    *(--sp) = 0xFFFFFFFD;        // LR (return to thread using PSP)
	*(--sp) = 0x0A;              // R12
	*(--sp) = 0x0A;              // R3
	*(--sp) = 0x0A;              // R2
	*(--sp) = 0x0A;              // R1
	*(--sp) = 0x0A;              // R0

	// Manually popped/pushed in PendSV
	for (int i = 0; i < 8; i++) {
		*(--sp) = 0x0A;          // R4–R11
	}

    tcb_array[tid].stack_ptr = (U32)sp; // Set adjusted stack pointer
}

// Scheduler that uses a round robin algorithm to get next ready task
task_t get_next_task(){
	if (ready_tail == ready_head){
		return TID_NULL;
	}

	// Get current task
	task_t current = ready_queue[ready_head];

	// Move current to end of queue
	ready_queue[ready_tail] = current;
	ready_tail = (ready_tail + 1) % (MAX_TASKS-1);

	// Move head forward
	ready_head = (ready_head + 1) % (MAX_TASKS-1);

	// Return the next task to run
	return current;
}

/**
 * @brief  Maps a system call number to a function to run
 * @argval svc_args - Pointer to stack with register values
 */
void SVC_Handler_Main( unsigned int *svc_args )
{
  unsigned int svc_number;
  U32* stack_high;
  int allocated;

  /*
  * Stack contains:
  * r0, r1, r2, r3, r12, r14, the return address and xPSR
  * First argument (r0) is svc_args[0]
  */
  svc_number = ( ( char * )svc_args[ 6 ] )[ -2 ] ;
  switch( svc_number )
  {
    case 0:  /* EnablePrivilegedMode */
      __set_CONTROL( __get_CONTROL( ) & ~CONTROL_nPRIV_Msk ) ;
      break;
    case 1:  /* Kernel Init */
		// Initialize free space with the entire stacks array
		free_space[0] = (FreeSpace){stacks, MAX_TASKS*STACK_SIZE};
		for (int i = 1; i < MAX_TASKS; i++) {
			free_space[i] = (FreeSpace){0, 0};
		}

		for (int i = 0; i < MAX_TASKS; i++){
			// Set all tasks as not currently used
			tcb_used[i] = 0;
		}

		// Clear all stacks
		for (int j = 0; j < MAX_TASKS*STACK_SIZE; j++) {
			stacks[j] = 0;
		}

		// Create a null task that will run when no other tasks are ready
		allocated = allocate_stack(STACK_SIZE, &stack_high);
		if (allocated != RTX_OK) {
			svc_args[0] = RTX_ERR;
			break;
		}

		update_tcb(TID_NULL, READY, null_task, STACK_SIZE, stack_high);
		init_stack(TID_NULL, null_task, stack_high);

		// Ready queue is empty
		ready_head = 0;
		ready_tail = 0;

		// Flag for kernel being initialized
		initialized = 1;

    	break;
    case 2:  /* Create task */
    	// Gets task argument
    	TCB *task = (TCB *)svc_args[0];

    	// Ensure that stack size matches our requirements
		if (task == NULL || task->stack_size < STACK_SIZE){
			svc_args[0] = RTX_ERR;
			break;
		}

		// Helper to get a t_id
		task_t tid = assign_tid();

		// Already at max number of tasks
		if (tid < 1){
			svc_args[0] = RTX_ERR;
			break;
		}

		task->tid = tid;

		// Helpers to set up task
		allocated = allocate_stack(task->stack_size, &stack_high);
		if (allocated != RTX_OK) {
			svc_args[0] = RTX_ERR;
			break;
		}

		update_tcb(tid, READY, task->ptask, task->stack_size, stack_high);
		init_stack(tid, task->ptask, stack_high);

		// Add task to ready queue
		ready_queue[ready_tail] = tid;
		ready_tail = (ready_tail + 1) % (MAX_TASKS-1);

		// Return success code
		svc_args[0] = RTX_OK;
		break;
    case 3:  /* Start Kernel */
    	// Can't start if not initialized yet
    	if (initialized != 1){
    		break;
    	}

    	// So above condition will fail if SVC 3 called again
    	initialized ++;

    	// Trigger PendSV interrupt to context switch
		// (preferred to SVC since PendSV is lowest priority/won't interrupt kernel)
    	SCB->ICSR |= SCB_ICSR_PENDSVSET_Msk;

    	break;
    case 4: /* OS Yield */
    	// Trigger PendSV interrupt to context switch
    	SCB->ICSR |= SCB_ICSR_PENDSVSET_Msk;
    	break;
	case 5: /* OS Task Exit */

		// Validation
		if (kernel_started == 0 || current_tid >= MAX_TASKS || tcb_used[current_tid] == 0) {
			break;
		}

		// Calculate stack bottom from stack_high and stack_size
		U32* stack_bottom = (U32*)((U8*)tcb_array[current_tid].stack_high - (tcb_array[current_tid].stack_size * sizeof(U32)));
		U16 stack_size = tcb_array[current_tid].stack_size;

		// Mark TCB as unused
		tcb_used[current_tid] = 0;

		// Return stack space to free list
		for (int i = 0; i < MAX_TASKS; i++) {
			if (free_space[i].size == 0) {
				free_space[i].start = stack_bottom;
				free_space[i].size = stack_size;
				break;
			}
		}

		update_tcb(current_tid, DORMANT, null_task, 0, NULL);

		// If task exit was successful, trigger PendSV to switch tasks
		SCB->ICSR |= SCB_ICSR_PENDSVSET_Msk;

		break;

    default: /* unknown SVC */
    	printf("SVC number %i\r\n", svc_number);
      break;
  }
}

void PendSV_Handler_Main(void){
	U32* stack_ptr;

	// Ensure we have started kernel since we can't save current task if no task was running
	if (kernel_started == 1){
		// Save current task context (R4-R11) onto its stack
		__asm volatile(
			"MRS %0, PSP\n\t"             // Read current PSP to stack_ptr
			"STMDB %0!, {R4-R11}\n\t"     // Push R4-R11 to current stack
			: "=r" (stack_ptr)
			:
			: "memory"
		);

		// Save updated stack pointer into TCB
		tcb_array[current_tid].stack_ptr = (U32)stack_ptr;
		tcb_array[current_tid].state = READY;
	}

	// Round robin scheduler runs here to choose next task ID
	task_t next_tid = get_next_task();
	current_tid = next_tid;

	stack_ptr = (U32*)tcb_array[current_tid].stack_ptr;
	tcb_array[current_tid].state = RUNNING;

	// Restore next task context (R4-R11) from its stack and set PSP
	__asm volatile(
		"LDMIA %0!, {R4-R11}\n\t"     // Load R4-R11 from stack
		"MSR PSP, %0\n\t"             // Set PSP to updated stack pointer
		"ISB\n\t"
		:
		: "r" (stack_ptr)
		: "memory"
	);

	kernel_started = 1;

	// Return to thread mode using PSP
	__asm volatile("BX %0" : : "r" (0xFFFFFFFD));
}


/*
 * @brief  Allocates a stack for a task
 * @argval size - Pointer to the size of the stack
 * @argval ptr - Pointer to the stack pointer
 * @return RTX_OK on success, RTX_ERR on failure
 */
int allocate_stack(U16 size, U32** ptr) {
   	// Try to find a big enough free space for requested size
	for (int i = 0; i < MAX_TASKS; i++) {
		if (free_space[i].size >= size) {
			// Found a free space, allocate it
			// Calculate top of allocated stack (highest address)
			*ptr = (U32*)((U8*)free_space[i].start + (size * sizeof(U32)));

			// align to 8-byte boundary
			*ptr = (U32*)((uintptr_t)(*ptr) & ~0x7);

			// Update free space (fix pointer arithmetic)
			free_space[i].start = (U32*)((U8*)free_space[i].start + (size * sizeof(U32)));
			free_space[i].size -= (size);
			return RTX_OK;
		}
	}

	return RTX_ERR;
}


void osKernelInit(void){
	__asm("SVC #1");
}

int osCreateTask(TCB* task){
	int result;
	__asm volatile (
		"mov r0, %1 \n"   // Pass task pointer as arg in r0 (becomes args[0])
		"svc #2 \n"       // Trigger SVC
		"mov %0, r0 \n"   // Retrieve return value from r0
		: "=r" (result)   // output
		: "r" (task)      // input
		: "r0", "memory"            // clobbered
	);
	return result;
}

int osKernelStart(void){
	__asm("SVC #3");
	return RTX_ERR;
}

void osYield(void){
	__asm("SVC #4");
}

int osTaskInfo(task_t TID, TCB* task_copy) {
    // Check TID validity
    if (TID >= MAX_TASKS || tcb_used[TID] == 0) {
        return RTX_ERR;
    }

    // Copy kernel-managed TCB to user provided pointer
    *task_copy = tcb_array[TID];

    return RTX_OK;
}

task_t osGetTID(void) {
    return kernel_started ? current_tid : TID_NULL;
}

/* 
 * @brief  Exits the current task and cleans up its resources. Called by SVC #5
 * @return RTX_ERR on failure, else none
 */
int osTaskExit(void) {
	__asm("SVC #5");
	return RTX_ERR;
}
