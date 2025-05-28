/*
 * k_task.c
 *
 *  Created on: May 27, 2025
 *      Author: micha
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
U32 stacks[MAX_TASKS][STACK_SIZE];
int initialized = 0;
int kernel_started = 0;

/*
 * Helper Functions
 */
void null_task(void* args) {
    while (1) {
        // Idle loop or low-power instruction
    }
}

void update_tcb(task_t tid, int task_state, void (*task_fn)(void* args)){
	tcb_array[tid].tid = tid;
	tcb_array[tid].stack_high = (U32)&stacks[tid][STACK_SIZE - 1];
	tcb_array[tid].state = task_state;
	tcb_array[tid].ptask = task_fn;
	tcb_array[tid].stack_size = STACK_SIZE;

	tcb_used[tid] = 1;
}

task_t assign_tid(){
	for (int i=0; i < MAX_TASKS; i++){
		if (tcb_used[i] == 0){
			return i;
		}
	}

	return 0;
}

void init_stack(task_t tid, void (*task_fn)(void*)) {
    U32* sp = &stacks[tid][STACK_SIZE];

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

    tcb_array[tid].stack_high = (U32)sp; // Set adjusted stack pointer
}

task_t get_next_task(){
	if (ready_tail == ready_head){
		return TID_NULL;
	}

	// Get current task
	task_t current = ready_queue[ready_head];

	// Move current to end of queue
	ready_queue[ready_tail] = current;
	ready_tail = (ready_tail + 1) % MAX_TASKS;

	// Move head forward
	ready_head = (ready_head + 1) % MAX_TASKS;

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
    case 1:  /* thread context switch */
    	// Initial Null task
		for (int i=0; i < MAX_TASKS; i++){
			// Set all tasks as not currently used
			tcb_used[i] = 0;

			for (int j = 0; j < STACK_SIZE; j++) {
				stacks[i][j] = 0;
			}
		}

		update_tcb(TID_NULL, READY, null_task);

		init_stack(TID_NULL, null_task);

		// Set queue to null task to start
		ready_head = 0;
		ready_tail = 0;

		initialized = 1;

    	break;
    case 2:  /* thread context switch */
    	TCB *task = (TCB *)svc_args[0];

    	// Ensure that stack size matches our requirements (Later will only check min)
		if (task == NULL || task->stack_size != STACK_SIZE){
			svc_args[0] = -1;
			break;
		}

		// Helper to get a t_id
		task_t tid = assign_tid();

		// Already at max number of tasks
		if (tid < 1){
			svc_args[0] = -1;
			break;
		}

		task->tid = tid;

		update_tcb(tid, READY, task->ptask);

		init_stack(tid, task->ptask);

		ready_queue[ready_tail] = tid;
		ready_tail = (ready_tail + 1) % MAX_TASKS;

		svc_args[0] = 0;  // success
		break;
    case 3:  /* thread context switch */
    	if (initialized != 1){
    		svc_args[0] = -1;
    		break;
    	}

    	initialized ++;

    	SCB->ICSR |= SCB_ICSR_PENDSVSET_Msk;

    	if (SCB->ICSR & SCB_ICSR_PENDSVSET_Msk) {
    		printf("interrupt!\r\n");
    	}

    	//while (1);
    default: /* unknown SVC */
    	printf("SVC number %i\r\n", svc_number);
      break;
  }
}

void PendSV_Handler_Main(void){
	printf("test!\r\n");
	U32* stack_ptr;

	if (kernel_started == 1){
		// Save current task context (R4-R11) onto its stack
		__asm volatile(
			"MRS %0, PSP\n\t"             // Read current PSP to stack_ptr
			"STMDB %0!, {R4-R11}\n\t"     // Push R4-R11 to current stack
			: "=r" (stack_ptr)
		);

		// Save updated stack pointer into TCB
		tcb_array[current_tid].stack_high = (U32)stack_ptr;
	}

	task_t next_tid = get_next_task();
	current_tid = next_tid;

	stack_ptr = (U32*)tcb_array[current_tid].stack_high;

	// Restore next task context (R4-R11) from its stack
	__asm("MOV SP, %0"				// %0 is arbitrary placeholder
		:							// No outputs
		: "r" (stack_ptr)			// Input placeholder of register (r) type
	);
	__asm("LDMIA SP!, {R4-R11}");
	__asm("MOV R0, SP");
	__asm("MSR PSP, R0");

	// Might have to link
	kernel_started = 1;
	__asm("LDR LR, =%0"
		:
		: "i" (0xFFFFFFFD)
	);
	__asm("BX LR");
//	__asm volatile(
//		"LDMIA %0!, {R4-R11}\n\t"     // Pop R4-R11
//		"MSR PSP, %0\n\t"             // Write new PSP
//		:
//		: "r" (stack_ptr)
//	);
}

void osKernelInit(void){
	__asm("SVC #1");
}

int osCreateTask(TCB* task){
	int result;
	__asm volatile (
		"mov r0, %1 \n"   // Pass 'task' as argument in r0
		"svc #2 \n"       // Trigger SVC
		"mov %0, r0 \n"   // Retrieve return value from r0
		: "=r" (result)   // output
		: "r" (task)      // input
		: "r0"            // clobbered
	);
	return result;
}

int osKernelStart(void){
	int result;
	__asm volatile (
		"svc #3 \n"       // Trigger SVC
		"mov %0, r0 \n"   // Retrieve return value from r0
		: "=r" (result)   // output
		:
		: "r0"            // clobbered
	);
	return result;
}

/**
 * @brief  Switches from main thread to another thread
 */
void thread_switch(void) {
	// Set stack pointer - note: uses ADDR_STACK initialised in //?A
	__asm("MOV SP, %0"				// %0 is arbitrary placeholder
		:							// No outputs
		: "r" (ADDR_STACK)			// Input placeholder of register (r) type
	);
	// Pop stack - note: relies on values pushed in //?B
	__asm("LDMIA SP!, {R4-R11}");
	// Update PSP register (MSR = move special register)
	__asm("MOV R0, SP");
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
 * @brief Temporary function to test thread execution
 */
void print_continuously(void) {
	while(1){
		printf("Thread!\r\n");
	}
}
