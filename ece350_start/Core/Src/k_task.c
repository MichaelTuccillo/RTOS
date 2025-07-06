/*
 * k_task.c
 *
 *  Created on: May 27, 2025
 *  Authors: Michael, Gavin, Ethan, Madhav
 *  CITATION: Claude Sonnet wrote the function docstrings and provided the steps to implement coalescing in deallocate_stack.
 */

// ===========================================
// Global stuff
// ===========================================

#include "k_task.h"
#include "k_mem.h"
#include "common.h"
#include <stdio.h>
#include "stm32f4xx.h"  // or the appropriate family for your chip
#include "core_cm4.h"

// Unsure what this is for
uint32_t* ADDR_STACK_1;

// TCB management
TCB tcb_array[MAX_TASKS];
U8 tcb_used[MAX_TASKS];
task_t current_tid = TID_NULL;

// Ready queue management
//task_t ready_queue[MAX_TASKS+5];
//int ready_head, ready_tail;

// Memory management
U8 pool_data[MAX_TASKS * STACK_SIZE] __attribute__((aligned(8)));
FreeSpace free_space[MAX_TASKS];
U8 free_node_valid[MAX_TASKS];
MemoryPool mem_pool;

// Kenrel management
int initialized = 0;
int kernel_started = 0;

// ===========================================
// Helper functions
// ===========================================

/*
 * @brief  Null task that runs when no other tasks are ready
 * This task simply yields control to the scheduler.
 */
void null_task(void* args) {
	printf("In the Null Task!\r\n");
	osYield();
}

TCB* get_current_task(void) {
    return &tcb_array[current_tid];
}

U32* get_current_task_stack_ptr(void) {
    return &tcb_array[current_tid].stack_ptr;
}


/**
 * @brief  Switches from main thread to another thread
 */
void thread_switch(void) {
	// Set stack pointer - note: uses ADDR_STACK_1 initialised in //?A
	__asm("MOV R0, %0"				// %0 is arbitrary placeholder
		:							// No outputs
		: "r" (ADDR_STACK_1)		// Input placeholder of register (r) type
	);
	// Pop stack - note: relies on values pushed in //?B
	__asm("LDMIA R0!, {R4-R11}");
	// Update PSP register (MSR = move special register)
	//__asm("MOV R0, SP");
	__asm("MSR PSP, R0");
	// Return such that SP = PSP not MSP
	// special value for LR: https://developer.arm.com/documentation/dui0646/c/The-Cortex-M7-Processor/Exception-model/Exception-entry-and-return (Table 2.15)
	__asm("LDR LR, =%0"
		:
		: "i" (0xFFFFFFFD)
	);
	__asm("BX LR");
}

/**
 * @brief Updates the TCB for a task
 * @argval tid - Task ID of the task to update
 * @argval task_state - New state of the task (READY, RUNNING, DORMANT)
 * @argval task_fn - Function pointer to the task's entry point
 * @argval stack_size - Size of the stack for the task
 * @argval stack_base - Pointer to the base of the stack
 * @argval stack_ptr - Pointer to the top of the stack
 * @argval time_remaining - number of ms till task deadline
 * @argval time_slice - initial task deadline
 */
void update_tcb(task_t tid, int task_state, void (*task_fn)(void* args), U16 stack_size, U32* stack_base, U32* stack_ptr, U16 time_remaining, U16 time_slice) {
	tcb_array[tid].tid = tid;
	tcb_array[tid].state = task_state;
	tcb_array[tid].ptask = task_fn;
	tcb_array[tid].stack_size = stack_size;
	tcb_array[tid].stack_base = (U32)stack_base;
	tcb_array[tid].stack_ptr = (U32)stack_ptr;
	tcb_array[tid].stack_high = (U32)stack_base + stack_size; // Calculate stack high address
	tcb_array[tid].time_remaining = time_remaining;
	tcb_array[tid].time_slice = time_slice;
	tcb_used[tid] = 1;
}

/**
 * @brief Assigns a task ID to a new task
 * @return task_t - The assigned task ID, or 0 if no IDs are available
 */
task_t assign_tid(){
	for (int i=0; i < MAX_TASKS; ++i){
		if (tcb_used[i] == 0) return i;
	}
	return 0;
}

/**
 * @brief Initializes the stack for a task
 * @param tid - Task ID of the task to initialize
 * @param task_fn - Function pointer to the task's entry point
 * @param stack_ptr - Pointer to the stack memory location
 */
void init_stack(task_t tid, void (*task_fn)(void*), U32* stack_ptr) {
    U32* sp = stack_ptr;

    *(--sp) = 1 << 24;           // xPSR
    *(--sp) = (U32)task_fn;      // PC
    //7*(--sp) = 0xFFFFFFFD;        // LR (return to thread using PSP)

	// Manually popped/pushed in PendSV
	for (int i = 0; i < 14; i++) {
		*(--sp) = 0x0A;          // R4–R11
	}

    tcb_array[tid].stack_ptr = (U32)sp; // Set adjusted stack pointer
}

void schedule_next(void) {
	// if kernel not started, just go to null task
	if (kernel_started == 0) {
		current_tid = 0;
		return;
	}

	TCB current_tcb = tcb_array[current_tid];

	// Reset time for current task if deadline expired (pre-emption just occurred)
	if (tcb_array[current_tid].time_remaining == 0)
		tcb_array[current_tid].time_remaining = tcb_array[current_tid].time_slice;

	// If no tasks, go to null task (equivalent: tcb_used[0] and no other tcb_used
	U8 rest_free = (U8)0;
	for (U8 i = 1; i < MAX_TASKS; ++i) {
		rest_free = rest_free | tcb_used[(U32)i];
	}

	if (tcb_used[0] && !rest_free){
		current_tid = 0;
	} else {
		// Move current TCB into ready state
		if (tcb_array[current_tid].state == RUNNING){
			tcb_array[current_tid].state = READY;
			// Move current to end of queue
			//ready_queue[ready_tail] = current_tid;
			//ready_tail = (ready_tail + 1) % (MAX_TASKS+5);
		}

		// Get next task
		int earliest_idx = -1;
		for (int i = MAX_TASKS - 1; i > 0; --i) {
			if (!tcb_used[i]) continue;

			if (
					earliest_idx == -1 ||
					tcb_array[earliest_idx].time_remaining >= tcb_array[i].time_remaining
			   )
				earliest_idx = i;
		}

		//task_t next = ready_queue[ready_head];

		// Set new task to running
		//tcb_array[next].state = RUNNING;
		// Move head forward
		//ready_head = (ready_head + 1) % (MAX_TASKS+5);
		// Update current TID
		//current_tid = next;

		tcb_array[earliest_idx].state = RUNNING;
		current_tid = earliest_idx;
	}

	// Reset deadline only if the chosen task's time has expired
	if (tcb_array[current_tid].time_remaining == 0) {
		tcb_array[current_tid].time_remaining = tcb_array[current_tid].time_slice;
	}
}


/*
 * @brief  Allocates a stack for a task
 * @param size - Pointer to the size of the stack
 * @param ptr - Pointer to the stack pointer
 * @param base - Pointer to the base of the stack
 * @return RTX_OK on success, RTX_ERR on failure
 */
int allocate_stack(U16 size, U32** ptr, U32* base) {
	// Validate size to be byte aligned (by remoivng LSBs)
	U16 aligned_size = (size+7) & ~0x7;		// +7 to round up

	int curr = mem_pool.head;				// idx to current node in free space linked list
	int prev = -1;							// idx to previous node in free space linked list

	while (curr != -1) {
		if (free_node_valid[curr] && free_space[curr].size >= aligned_size) {
			// Update outputs
			*base = free_space[curr].start;
			*ptr = (U32*)( free_space[curr].start + aligned_size );

			// Update memory management

			// If free space is exactly necessary size, update linked list
			if (free_space[curr].size == aligned_size) {
				free_node_valid[curr] = 0;
				// If first node, update head
				if (prev == -1) mem_pool.head = free_space[curr].next;
				// If intermediate node, bpyass node
				else free_space[prev].next = free_space[curr].next;

			// Else if more free space than necessary size, shrink space
			} else {
				free_space[curr].start += aligned_size; // Move start pointer forward
				free_space[curr].size -= aligned_size;  // Reduce size of this free space
			}

			return RTX_OK; // Successfully allocated stack
		}

		prev = curr;					   // Update previous node
		curr = free_space[curr].next; // Move to next node in linked list
	}

   	return RTX_ERR; // No space found
}

/*
 * @brief    Deallocates a stack and handles coalescing
 * @param   base - Base address of the allocated stack
 * @param   size - Size of the stack in bytes
 * @return   RTX_OK on success, RTX_ERR on failure
 * @CITATION I got the steps to implement coalescing from Anthropic's Claude
 */
int deallocate_stack(U32 base, U16 size) {
	U16 aligned_size = (size + 7) & ~7;

	// 1. Update free space book-keeping

	// Find node that will take up deallocated space
	int new_node = -1;
	for (int i = 0; i < MAX_TASKS; ++i) {
		if (!free_node_valid[i]) {
			new_node = i;
			break;
		}
	}
	if (new_node == -1) return RTX_ERR; // No free space node available (something v. wrong)

	// Update new node with deallocated space
	free_node_valid[new_node] = 1;
	free_space[new_node].start = base;
	free_space[new_node].size = aligned_size;
	free_space[new_node].next = -1;		// need to fix next

	// 2. Insert new node into the free space linked list

	// Find where new node ought to be spaicallly
	int curr = mem_pool.head;
	int prev = -1;

	while (curr != -1 && free_space[curr].start < base) {
		prev = curr;
		curr = free_space[curr].next;
	}

	// Add new node to the linked list (either to the head or in the middle)
	if (prev == -1) {
		free_space[new_node].next = mem_pool.head;
		mem_pool.head = new_node;
	} else {
		free_space[new_node].next = curr;
		free_space[prev].next = new_node;
	}

	// 3. Coalesce adjacent free spaces (next then previous)

	// Coalesce with next node
	if (free_space[new_node].next != -1) {
		int next_node = free_space[new_node].next;

		// I'm unconfident about byte alignment so doing a +- check here
		int next_start = free_space[next_node].start;
		int next_center = base + aligned_size;

		if (next_start <= (next_center + 1) && next_start >= (next_center - 1)) {
			// Coalesce with next node
			free_node_valid[next_node] = 0;
			free_space[new_node].size += free_space[next_node].size;
			free_space[new_node].next = free_space[next_node].next;
		}
	}

	// Coalesce with previous node
	if (prev != -1) {
		int prev_end = free_space[prev].start + free_space[prev].size;
		int new_start = free_space[new_node].start;

		// Again, doing a +- check here
		if (prev_end <= (new_start + 1) && prev_end >= (new_start - 1)) {
			// Coalesce with previous node
			free_node_valid[new_node] = 0;
			free_space[prev].size += free_space[new_node].size;
			free_space[prev].next = free_space[new_node].next;
		}
	}

	return RTX_OK; // Successfully deallocated stack
}


// ===========================================
// Interrupt Handlers
// ===========================================

/**
 * @brief  Maps a system call number to a function to run
 * @param svc_args - Pointer to stack with register values
 */
void SVC_Handler_Main( unsigned int *svc_args )
{
  unsigned int svc_number;
  U32* stack_ptr;
  U32 stack_base;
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
		// Initialize memory management
		mem_pool.start = (U32)pool_data;
		mem_pool.size = sizeof(pool_data);
		mem_pool.head = 0;

		for (int j = 0; j < sizeof(pool_data); ++j) {
			pool_data[j] = 0;
		}

		free_space[0] = (FreeSpace){			// First/only block of free space
			.start = (U32)mem_pool.start,
			.size = mem_pool.size,
			.next = -1						// -1 marks end of linked list
		};
		free_node_valid[0] = 1;

		// Other free spaces are empty
		for (int i = 1; i < MAX_TASKS; ++i) {
			free_node_valid[i] = 0;
			free_space[i] = (FreeSpace){
				.start = (U32)NULL,
				.size = 0,
				.next = -1
			};
		}

		// Initialise thread control
		for (int i = 0; i < MAX_TASKS; ++i){
			tcb_used[i] = 0;
		}

		// Create a null task that will run when no other tasks are ready
		allocated = allocate_stack(STACK_SIZE, &stack_ptr, &stack_base);
		if (allocated != RTX_OK) {
			svc_args[0] = RTX_ERR;
			break;
		}

		update_tcb(TID_NULL, READY, null_task, STACK_SIZE, (U32*)stack_base, stack_ptr, DEAD_DFLT, DEAD_DFLT);
		init_stack(TID_NULL, null_task, stack_ptr);

		current_tid = 0;

		// Ready queue is empty
		//ready_head = 0;
		//ready_tail = 0;

		// Flag for kernel being initialized
		initialized = 1;

		// Configure interrupt priorities
		SHPR3 = (SHPR3 & ~(0xFFU << 24)) | (0xF0U << 24);//SysTick is lowest priority (highest number)
		SHPR3 = (SHPR3 & ~(0xFFU << 16)) | (0xE0U << 16);//PendSV is in the middle
		SHPR2 = (SHPR2 & ~(0xFFU << 24)) | (0xD0U << 24);//SVC is highest priority (lowest number)

    	break;
    case 2:  /* Create task */
    	// Gets task argument
    	TCB *task = (TCB *)svc_args[0];

    	// Ensure that stack size matches our requirements
		if (task == NULL || task->stack_size < STACK_SIZE || task->stack_size > (MAX_TASKS * STACK_SIZE)){
			svc_args[0] = RTX_ERR;
			break;
		}

		// Helpers to set up task
		allocated = allocate_stack(task->stack_size, &stack_ptr, &stack_base);
		if (allocated != RTX_OK) {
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

		update_tcb(tid, READY, task->ptask, task->stack_size, (U32*)stack_base, stack_ptr, task->time_slice, task->time_slice);
		init_stack(tid, task->ptask, stack_ptr);

		// Add task to ready queue
		//ready_queue[ready_tail] = tid;
		//ready_tail = (ready_tail + 1) % (MAX_TASKS+5);
		schedule_next();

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

    	schedule_next();
    	ADDR_STACK_1 = (uint32_t*)(tcb_array[current_tid].stack_ptr);

    	kernel_started = 1;
    	thread_switch();
    	break;
    case 4: /* OS Yield */
    	// Always reset deadline on osYield
    	tcb_array[current_tid].time_remaining = tcb_array[current_tid].time_slice;

    	// Trigger PendSV interrupt to context switch
    	SCB->ICSR |= SCB_ICSR_PENDSVSET_Msk;
    	break;
	case 5: /* OS Task Exit */

		// Validation
		if (kernel_started == 0 || current_tid >= MAX_TASKS || tcb_used[current_tid] == 0) {
			break;
		}

		// Update memory management
		deallocate_stack(tcb_array[current_tid].stack_base, tcb_array[current_tid].stack_size);

		// Mark TCB as unused
		update_tcb(current_tid, DORMANT, null_task, 0, NULL, NULL, DEAD_DFLT, DEAD_DFLT);
		tcb_used[current_tid] = 0;

		// If task exit was successful, trigger PendSV to switch tasks
		SCB->ICSR |= SCB_ICSR_PENDSVSET_Msk;

		break;
	case 6: /* osTaskInfo */
		task_t TID = (task_t)svc_args[0];
		TCB *tcb = (TCB *)svc_args[1];

		// Check TID validity
		if (TID >= MAX_TASKS || tcb_used[TID] == 0) {
			svc_args[0] = RTX_ERR;
			break;
		}

		// Copy kernel-managed TCB to user provided pointer
		*tcb = tcb_array[TID];

		svc_args[0] = RTX_OK;
		break;
	case 7: /* osTaskInfo */
		svc_args[0] = kernel_started ? current_tid : TID_NULL;
		break;
	case 8: /*Alloc mem */
		size_t size = (size_t)svc_args[0];
		svc_args[0] = (U32)k_mem_alloc_runner(size);
		break;
	case 9:
		void* ptr = (void*)svc_args[0];
		svc_args[0] = k_mem_dealloc_runner(ptr);
		break;
	case 10:
		svc_args[0] = k_mem_init_runner();
		break;
    default: /* unknown SVC */
    	printf("SVC number %i\r\n", svc_number);
      break;
  }
}


// ===========================================
// Public API functions
// ===========================================

/*
 * @brief  Initializes the kernel data structures
 * @return None
 */
void osKernelInit(void){
	__asm("SVC #1");
}

/*
 * @brief  Starts a null task on the kernel
 * @return RTX_ERR if kernel already started, else RTX_OK
 */
int osKernelStart(void){
	__asm("SVC #3");
	return RTX_ERR;
}

/*
 * @brief  Creates a task and adds it to the ready queue
 * @param task - Pointer to a TCB structure with task info
 * @warn default creates deadline of 5 ms. Use osCreateDeadlineTask for custom deadline
 * @return RTX_OK on success, RTX_ERR on failure
 */
int osCreateTask(TCB* task){
	task->time_slice = DEAD_DFLT;
	task->time_remaining = DEAD_DFLT;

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


/*
 * @brief  Voluntaily stops the current task and allows the scheduler to run
 * @return None
 */
void osYield(void){
	__asm("SVC #4");
	return;
}

/*
 * @brief  Gets TCB for a task
 * @param TID - Task ID of the task to get ifno for
 * @param task_copy - Pointer to a TCB structure to copy the task info into
 * @return RTX_OK on success, RTX_ERR on failure
 */
int osTaskInfo(task_t TID, TCB* task_copy) {
	int result;
	__asm volatile (
		"mov r0, %1 \n"   // Pass tid as arg in r0 (becomes args[0])
		"mov r1, %2 \n"   // r1 = task_copy
		"svc #6 \n"       // Trigger SVC
		"mov %0, r0 \n"   // Retrieve return value from r0
		: "=r" (result)   // output
		: "r" (TID), "r" (task_copy)      // inputs
		: "r0", "r1", "memory"            // clobbered
	);
	return result;
}

/*
 * @brief  Gets the current task ID
 * @return TID of the current task, or TID_NULL if kernel not started
 */
task_t osGetTID(void) {
	task_t result;
	__asm volatile (
		"svc #7 \n"       // Trigger SVC
		"mov %0, r0 \n"   // Retrieve return value from r0
		: "=r" (result)   // output
		:
		: "r0", "memory"            // clobbered
	);
	return result;
}

/*
 * @brief  Exits the current task and cleans up its resources. Called by SVC #5
 * @return RTX_ERR on failure, else none
 */
int osTaskExit(void) {
	__asm("SVC #5");
	return RTX_ERR;
}

