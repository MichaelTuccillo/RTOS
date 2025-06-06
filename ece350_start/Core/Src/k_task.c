/*
 * k_task.c
 *
 * Created on: May 27, 2025
 * Authors: Michael, Gavin, Ethan, Madhav
 * CITATION: Claude Sonnet wrote the function docstrings and provided the steps to implement coalescing in deallocate_stack.
 */

// ===========================================
// Global stuff
// ===========================================

#include "k_task.h"
#include "common.h"
#include <stdio.h>
#include "stm32f4xx.h"  // or the appropriate family for your chip
#include "core_cm4.h"   // For CMSIS core functions and definitions

// Unsure what this is for
uint32_t* ADDR_STACK;

// TCB management
TCB     tcb_array[MAX_TASKS];
U8      tcb_used[MAX_TASKS];
task_t  current_tid;

// Ready queue management
task_t  ready_queue[MAX_TASKS - 1];
int     ready_head, ready_tail;
static TCB task_shadow;

// Memory management
U8          pool_data[MAX_TASKS * STACK_SIZE];
FreeSpace   free_space[MAX_TASKS];
U8          free_node_valid[MAX_TASKS];
MemoryPool  mem_pool;

// Kernel management
int     initialized    = 0;
int     kernel_started = 0;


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

/**
 * @brief  Updates the TCB for a task
 * @argval tid         - Task ID of the task to update
 * @argval task_state  - New state of the task (READY, RUNNING, DORMANT)
 * @argval task_fn     - Function pointer to the task's entry point
 * @argval stack_size  - Size of the stack for the task
 * @argval stack_base  - Pointer to the base of the stack
 * @argval stack_ptr   - Pointer to the top of the stack
 */
void update_tcb(task_t tid,
                int task_state,
                void (*task_fn)(void* args),
                U16 stack_size,
                U32* stack_base,
                U32* stack_ptr) {
    printf("DIAG: update_tcb - tid=%d, state=%d, stack_base=0x%08X, stack_ptr=0x%08X\r\n", 
           tid, task_state, (U32)stack_base, (U32)stack_ptr);
           
    tcb_array[tid].tid        = tid;
    tcb_array[tid].state      = task_state;
    tcb_array[tid].ptask      = task_fn;
    tcb_array[tid].stack_size = stack_size;
    tcb_array[tid].stack_base = (U32)stack_base;
    tcb_array[tid].stack_ptr  = (U32)stack_ptr;
    tcb_array[tid].stack_high = (U32)stack_base + stack_size;  // Calculate stack high address
    tcb_used[tid]             = 1;
    
    printf("DIAG: update_tcb - TCB[%d] updated: stack_ptr=0x%08X, stack_base=0x%08X, stack_high=0x%08X\r\n", 
           tid, tcb_array[tid].stack_ptr, tcb_array[tid].stack_base, tcb_array[tid].stack_high);
}

/**
 * @brief  Assigns a task ID to a new task
 * @return task_t  - The assigned task ID, or 0 if no IDs are available
 */
task_t assign_tid() {
    for (int i = 1; i < MAX_TASKS; ++i) {  // Start from 1, not 0 (TID_NULL is 0)
        if (tcb_used[i] == 0) {
            return i;
        }
    }
    return 0;
}

/**
 * @brief  Initializes the stack for a task
 * @argval tid       - Task ID of the task to initialize
 * @argval task_fn   - Function pointer to the task's entry point
 * @argval stack_ptr - Pointer to the stack memory location
 */
void init_stack(task_t tid, void (*task_fn)(void*), U32* stack_ptr) {
    U32* sp = stack_ptr;
    
    printf("DIAG: init_stack ENTRY - tid=%d, task_fn=0x%08X, stack_ptr=0x%08X\r\n", 
           tid, (U32)task_fn, (U32)stack_ptr);

    // Ensure 8-byte stack alignment
    sp = (U32*)((U32)sp & ~0x7);
    printf("DIAG: init_stack - aligned sp=0x%08X\r\n", (U32)sp);

    *(--sp) = 1 << 24;          // xPSR (Thumb bit set)
    *(--sp) = (U32)task_fn;     // PC
    *(--sp) = (U32)osTaskExit;  // LR - Fixed: Use osTaskExit instead of magic number
    *(--sp) = 0x0A;             // R12
    *(--sp) = 0x0A;             // R3
    *(--sp) = 0x0A;             // R2
    *(--sp) = 0x0A;             // R1
    *(--sp) = (U32)NULL;        // R0 - task argument (NULL for now)

    printf("DIAG: init_stack - after context frame, sp=0x%08X\r\n", (U32)sp);

    // Manually popped/pushed in PendSV
    for (int i = 0; i < 8; ++i) {
        *(--sp) = 0x0A;         // R4–R11
    }

    printf("DIAG: init_stack - final sp=0x%08X\r\n", (U32)sp);
    tcb_array[tid].stack_ptr = (U32)sp;  // Set adjusted stack pointer
    printf("DIAG: init_stack EXIT - stored stack_ptr=0x%08X in TCB[%d]\r\n", 
           tcb_array[tid].stack_ptr, tid);
}

/*
 * @brief  Scheduler that uses a round robin algorithm to get next ready task
 * @return TID    of the next task to run, or TID_NULL if no tasks are ready
 */
task_t get_next_task() {
    printf("DIAG: get_next_task ENTRY - head=%d, tail=%d\r\n", ready_head, ready_tail);
    
    if (ready_tail == ready_head) {
        printf("DIAG: get_next_task - queue empty, returning TID_NULL\r\n");
        printf("DIAG: get_next_task - WARNING: No tasks in ready queue! Falling back to null task.\r\n");
        return TID_NULL;
    }

    // Get current task and dequeue it (don't re-add immediately!)
    task_t current = ready_queue[ready_head];
    printf("DIAG: get_next_task - dequeuing task %d from head=%d\r\n", current, ready_head);

    // Move head forward to dequeue the task
    ready_head = (ready_head + 1) % (MAX_TASKS - 1);
    
    printf("DIAG: get_next_task - new head=%d, tail=%d\r\n", ready_head, ready_tail);
    printf("DIAG: get_next_task - queue after dequeue: ");
    for (int i = ready_head; i != ready_tail; i = (i + 1) % (MAX_TASKS - 1)) {
        printf("%d ", ready_queue[i]);
    }
    printf("\r\n");

    // Check if this was the last task in the queue
    if (ready_head == ready_tail) {
        printf("DIAG: get_next_task - WARNING: Queue now empty after dequeuing task %d\r\n", current);
    }

    // Return the dequeued task (it will be re-added when it yields)
    printf("DIAG: get_next_task EXIT - returning task %d\r\n", current);
    return current;
}

/*
 * @brief  Allocates a stack for a task
 * @argval size   - Size of the stack
 * @argval ptr    - Pointer to the stack pointer
 * @argval base   - Pointer to the base of the stack
 * @return RTX_OK  on success, RTX_ERR on failure
 */
int allocate_stack(U16 size, U32** ptr, U32* base) {
    // Validate size to be byte-aligned (by removing LSBs)
    U16 aligned_size = (size + 7) & ~0x7;  // +7 to round up
    
    printf("DIAG: allocate_stack - requested size=%d, aligned_size=%d\r\n", size, aligned_size);

    int  curr = mem_pool.head;  // idx to current node in free-space linked list
    int  prev = -1;             // idx to previous node in free-space linked list

    printf("DIAG: allocate_stack - starting search, head=%d\r\n", curr);

    while (curr != -1) {
        printf("DIAG: allocate_stack - checking node %d: valid=%d, start=0x%08X, size=%d\r\n", 
               curr, free_node_valid[curr], free_space[curr].start, free_space[curr].size);
               
        if (free_node_valid[curr] && free_space[curr].size >= aligned_size) {
            // Update outputs
            *base = free_space[curr].start;
            *ptr  = (U32*)(free_space[curr].start + aligned_size);

            printf("DIAG: allocate_stack - ALLOCATED: base=0x%08X, top=0x%08X, size=%d\r\n", 
                   *base, (U32)*ptr, aligned_size);

            // Update memory management
            if (free_space[curr].size == aligned_size) {
                // If free space is exactly necessary size, update linked list
                printf("DIAG: allocate_stack - exact fit, removing node %d\r\n", curr);
                free_node_valid[curr] = 0;
                if (prev == -1) {
                    mem_pool.head = free_space[curr].next;
                } else {
                    free_space[prev].next = free_space[curr].next;
                }
            } else {
                // Else if more free space than necessary size, shrink space
                printf("DIAG: allocate_stack - partial fit, shrinking node %d\r\n", curr);
                free_space[curr].start += aligned_size;  // Move start pointer forward
                free_space[curr].size  -= aligned_size;  // Reduce size of this free space
                printf("DIAG: allocate_stack - node %d new: start=0x%08X, size=%d\r\n", 
                       curr, free_space[curr].start, free_space[curr].size);
            }

            return RTX_OK;  // Successfully allocated stack
        }

        prev = curr;                      // Update previous node
        curr = free_space[curr].next;     // Move to next node in linked list
    }

    printf("DIAG: allocate_stack - FAILED: no space found\r\n");
    return RTX_ERR;  // No space found
}

/*
 * @brief    Deallocates a stack and handles coalescing
 * @argval   base  - Base address of the allocated stack
 * @argval   size  - Size of the stack in bytes
 * @return   RTX_OK on success, RTX_ERR on failure
 * @CITATION I got the steps to implement coalescing from Anthropic's Claude
 */
int deallocate_stack(U32 base, U16 size) {
    U16 aligned_size = (size + 7) & ~7;

    // 1. Update free-space book-keeping
    // Find node that will take up deallocated space
    int new_node = -1;
    for (int i = 0; i < MAX_TASKS; ++i) {
        if (!free_node_valid[i]) {
            new_node = i;
            break;
        }
    }
    if (new_node == -1) {
        return RTX_ERR;  // No free-space node available (something v. wrong)
    }

    // Update new node with deallocated space
    free_node_valid[new_node]      = 1;
    free_space[new_node].start     = base;
    free_space[new_node].size      = aligned_size;
    free_space[new_node].next      = -1;  // need to fix next

    // 2. Insert new node into the free-space linked list
    int curr = mem_pool.head;
    int prev = -1;

    while (curr != -1 && free_space[curr].start < base) {
        prev = curr;
        curr = free_space[curr].next;
    }

    // Add new node to the linked list (either to the head or in the middle)
    if (prev == -1) {
        free_space[new_node].next = mem_pool.head;
        mem_pool.head             = new_node;
    } else {
        free_space[new_node].next     = curr;
        free_space[prev].next         = new_node;
    }

    // 3. Coalesce adjacent free spaces (next then previous)

    // Coalesce with next node
    if (free_space[new_node].next != -1) {
        int next_node   = free_space[new_node].next;
        int next_start  = free_space[next_node].start;
        int next_center = base + aligned_size;

        // I'm unconfident about byte alignment so doing a ± check here
        if (next_start <= (next_center + 1) && next_start >= (next_center - 1)) {
            // Coalesce with next node
            free_node_valid[next_node]              = 0;
            free_space[new_node].size              += free_space[next_node].size;
            free_space[new_node].next               = free_space[next_node].next;
        }
    }

    // Coalesce with previous node
    if (prev != -1) {
        int prev_end  = free_space[prev].start + free_space[prev].size;
        int new_start = free_space[new_node].start;

        // Again, doing a ± check here
        if (prev_end <= (new_start + 1) && prev_end >= (new_start - 1)) {
            // Coalesce with previous node
            free_node_valid[new_node]              = 0;
            free_space[prev].size                 += free_space[new_node].size;
            free_space[prev].next                  = free_space[new_node].next;
        }
    }

    return RTX_OK;  // Successfully deallocated stack
}


// ===========================================
// Interrupt Handlers
// ===========================================

/**
 * @brief  Maps a system call number to a function to run
 * @argval svc_args - Pointer to stack with register values
 */
void SVC_Handler_Main(unsigned int* svc_args) {
    unsigned int svc_number;
    U32*         stack_ptr;
    U32          stack_base;
    int          allocated;

    /*
     * Stack contains:
     *   r0, r1, r2, r3, r12, r14, the return address and xPSR
     * First argument (r0) is svc_args[0]
     * PC (return address) is svc_args[6]
     */
    unsigned char* instruction_address = (unsigned char*)svc_args[6];
    svc_number = instruction_address[-2]; // Extract SVC number from instruction
    switch (svc_number) {
        case 0:  /* EnablePrivilegedMode */
            __set_CONTROL(__get_CONTROL() & ~CONTROL_nPRIV_Msk);
            break;

        case 1:  /* Kernel Init */
            // Initialize memory management
            mem_pool.start = (U32)pool_data;
            mem_pool.size  = sizeof(pool_data);
            mem_pool.head  = 0;

            for (int j = 0; j < sizeof(pool_data); ++j) {
                pool_data[j] = 0;
            }

            free_space[0]      = (FreeSpace){
                .start = (U32)mem_pool.start,
                .size  = mem_pool.size,
                .next  = -1  // -1 marks end of linked list
            };
            free_node_valid[0] = 1;

            // Other free spaces are empty
            for (int i = 1; i < MAX_TASKS; ++i) {
                free_node_valid[i] = 0;
                free_space[i]      = (FreeSpace){
                    .start = (U32)NULL,
                    .size  = 0,
                    .next  = -1
                };
            }

            // Initialise thread control
            for (int i = 0; i < MAX_TASKS; ++i) {
                tcb_used[i] = 0;
            }

            // Create a null task that will run when no other tasks are ready
            allocated = allocate_stack(STACK_SIZE, &stack_ptr, &stack_base);
            if (allocated != RTX_OK) {
                svc_args[0] = RTX_ERR;
                break;
            }

            update_tcb(TID_NULL, READY, null_task, STACK_SIZE, (U32*)stack_base, stack_ptr);
            init_stack(TID_NULL, null_task, stack_ptr);

            // Ready queue is empty
            ready_head = 0;
            ready_tail = 0;

            // Flag for kernel being initialized
            initialized = 1;
            break;

        case 2:  /* Create task */
            // Gets task argument
            TCB* task = (TCB*)svc_args[0];

            // DIAGNOSTIC: Print SVC entry
            printf("DIAG: SVC #2 ENTRY - task=0x%08X\r\n", (U32)task);

            // Validate task pointer
            if (task == NULL) {
                printf("DIAG: SVC #2 - task pointer is NULL\r\n");
                svc_args[0] = RTX_ERR;
                break;
            }

            // Ensure that stack size is reasonable (at least 256 bytes)
            if (task->stack_size < 256) {
                printf("DIAG: SVC #2 - stack size too small: %d < 256\r\n", task->stack_size);
                svc_args[0] = RTX_ERR;
                break;
            }

            // Helper to get a t_id
            task_t tid = assign_tid();
            printf("DIAG: SVC #2 - assigned TID=%d\r\n", tid);

            // Already at max number of tasks
            if (tid == 0) {  // Changed from tid < 1 to tid == 0 for clarity
                printf("DIAG: SVC #2 - no available TID\r\n");
                svc_args[0] = RTX_ERR;
                break;
            }

            // Store the original task function before we modify the TCB
            void (*original_task_fn)(void*) = task->ptask;
            U16 original_stack_size = task->stack_size;
            
            // Automatically provide more stack space than requested to accommodate local variables
            U16 actual_stack_size = (original_stack_size < 2048) ? 2048 : original_stack_size;
            printf("DIAG: SVC #2 - requested=%d bytes, providing=%d bytes\r\n", original_stack_size, actual_stack_size);

            // Set the TID in the caller's TCB
            task->tid = tid;

            // Helpers to set up task
            allocated = allocate_stack(actual_stack_size, &stack_ptr, &stack_base);
            printf("DIAG: SVC #2 - stack allocation result=%d, base=0x%08X, ptr=0x%08X\r\n", 
                   allocated, stack_base, (U32)stack_ptr);
            
            if (allocated != RTX_OK) {
                printf("DIAG: SVC #2 - stack allocation failed\r\n");
                svc_args[0] = RTX_ERR;
                break;
            }

            update_tcb(tid,
                       READY,
                       original_task_fn,
                       actual_stack_size,  // Use actual allocated size
                       (U32*)stack_base,
                       stack_ptr);
            init_stack(tid, original_task_fn, stack_ptr);

            // Add task to ready queue
            printf("DIAG: SVC #2 - adding TID=%d to ready queue at tail=%d\r\n", tid, ready_tail);
            
            // DIAGNOSTIC: Print ready queue state before adding new task
            printf("DIAG: SVC2 READY QUEUE BEFORE ADD - head=%d, tail=%d\r\n", ready_head, ready_tail);
            printf("DIAG: SVC2 QUEUE CONTENTS BEFORE: ");
            for (int i = ready_head; i != ready_tail; i = (i + 1) % (MAX_TASKS - 1)) {
                printf("%d ", ready_queue[i]);
            }
            printf("\r\n");
            
            ready_queue[ready_tail] = tid;
            ready_tail              = (ready_tail + 1) % (MAX_TASKS - 1);
            printf("DIAG: SVC #2 - ready queue updated, new tail=%d\r\n", ready_tail);

            // Print ready queue contents with detailed validation
            printf("DIAG: SVC2 READY QUEUE AFTER ADD - head=%d, tail=%d\r\n", ready_head, ready_tail);
            printf("DIAG: Ready queue contents: ");
            int count = 0;
            for (int i = ready_head; i != ready_tail; i = (i + 1) % (MAX_TASKS - 1)) {
                printf("%d ", ready_queue[i]);
                count++;
                if (count > MAX_TASKS) {  // Prevent infinite loop
                    printf("[INFINITE LOOP DETECTED] ");
                    break;
                }
            }
            printf("(head=%d, tail=%d, count=%d)\r\n", ready_head, ready_tail, count);

            // Return success code
            printf("DIAG: SVC #2 EXIT - success\r\n");
            printf("DIAG: SVC #2 - about to return to caller\r\n");
            svc_args[0] = RTX_OK;
            printf("DIAG: SVC #2 - return value set, exiting SVC handler\r\n");
            break;

        case 3:  /* Start Kernel */
            // Can't start if not initialized yet
            if (initialized != 1) {
                break;
            }

            // So above condition will fail if SVC 3 called again
            initialized++;

            // Trigger PendSV interrupt to context switch
            // (preferred to SVC since PendSV is lowest priority/won't interrupt kernel)
            SCB->ICSR |= SCB_ICSR_PENDSVSET_Msk;
            break;

        case 4:  /* OS Yield */
            // Trigger PendSV interrupt to context switch
            SCB->ICSR |= SCB_ICSR_PENDSVSET_Msk;
            break;

        case 5:  /* OS Task Exit */
            // Validation
            if (kernel_started == 0 || current_tid >= MAX_TASKS || tcb_used[current_tid] == 0) {
                break;
            }

            // Update memory management
            deallocate_stack(tcb_array[current_tid].stack_base, tcb_array[current_tid].stack_size);

            // Mark TCB as unused
            tcb_used[current_tid] = 0;
            update_tcb(current_tid, DORMANT, null_task, 0, NULL, NULL);

            // If task exit was successful, trigger PendSV to switch tasks
            SCB->ICSR |= SCB_ICSR_PENDSVSET_Msk;
            break;

        default: /* unknown SVC */
            printf("SVC number %i\r\n", svc_number);
            break;
    }
}

/**
 * @brief  PendSV handler for context switching
 * This function is called when a PendSV interrupt occurs.
 * It saves the current task's context and switches to the next task.
 */
void PendSV_Handler_Main(void) {
    printf("DIAG: PendSV_Handler ENTRY - kernel_started=%d, current_tid=%d\r\n", 
           kernel_started, current_tid);

    if (kernel_started == 1) {
        // Only save the context if the task is not exiting.
        if (tcb_array[current_tid].state != DORMANT) {
            printf("DIAG: PendSV - saving context for task %d\r\n", current_tid);
            
            // SUPER SIMPLE: Just get the PSP after hardware has saved R0-R3,R12,LR,PC,xPSR
            // Then manually save R4-R11, and manually update the saved PSP value
            U32 current_psp_before, current_psp_after;
            
            // Get current PSP (points to where hardware saved context)
            __asm volatile("MRS %0, PSP" : "=r"(current_psp_before) : : "memory");
            printf("DIAG: PendSV - PSP before saving R4-R11: 0x%08X\r\n", current_psp_before);
            
            // Save R4-R11 by manually pushing them and updating PSP
            __asm volatile(
                "MRS r0, PSP        \n\t"  // Get PSP
                "STMDB r0!, {r4-r11}\n\t"  // Save R4-R11, decrement r0
                "MSR PSP, r0        \n\t"  // Update PSP
                : : : "r0", "memory"
            );
            
            // Get the updated PSP value
            __asm volatile("MRS %0, PSP" : "=r"(current_psp_after) : : "memory");
            printf("DIAG: PendSV - PSP after saving R4-R11: 0x%08X\r\n", current_psp_after);
            
            tcb_array[current_tid].stack_ptr = current_psp_after;
            tcb_array[current_tid].state     = READY;

            // Add the yielded task to the back of the ready queue.
            printf("DIAG: PendSV - adding task %d to ready queue at tail=%d\r\n", current_tid, ready_tail);
            ready_queue[ready_tail] = current_tid;
            ready_tail              = (ready_tail + 1) % (MAX_TASKS - 1);
            
            printf("DIAG: PendSV - added task %d to ready queue\r\n", current_tid);
        } else {
            printf("DIAG: PendSV - task %d is DORMANT, not saving context\r\n", current_tid);
        }
    }

    // Dequeue the next task to run.
    current_tid = get_next_task();
    printf("DIAG: PendSV - switching to task %d\r\n", current_tid);
    
    // Get stack pointer from TCB
    U32 next_psp = tcb_array[current_tid].stack_ptr;
    printf("DIAG: PendSV - restoring from TCB stack_ptr=0x%08X for task %d\r\n", next_psp, current_tid);
    
    tcb_array[current_tid].state = RUNNING;

    // SUPER SIMPLE: Restore R4-R11 and set PSP
    printf("DIAG: PendSV - about to restore context from 0x%08X\r\n", next_psp);
    
    // Restore registers and PSP manually
    __asm volatile(
        "MSR PSP, %0        \n\t"  // Set PSP first
        "MRS r0, PSP        \n\t"  // Get PSP into r0
        "LDMIA r0!, {r4-r11}\n\t"  // Load R4-R11, increment r0
        "MSR PSP, r0        \n\t"  // Update PSP to point past R4-R11
        : : "r"(next_psp) : "r0", "r4", "r5", "r6", "r8", "r9", "r10", "r11", "memory"
    );
    
    // Verify PSP was set correctly
    U32 actual_psp;
    __asm volatile("MRS %0, PSP" : "=r"(actual_psp) : : "memory");
    printf("DIAG: PendSV - final PSP set to 0x%08X for task %d\r\n", actual_psp, current_tid);

    if (!kernel_started) {
        kernel_started = 1;
        printf("DIAG: PendSV - kernel started\r\n");
    }

    printf("DIAG: PendSV_Handler EXIT - returning to task %d\r\n", current_tid);
    __asm volatile("BX %0" : : "r"(0xFFFFFFFD) : "memory");
}


// ===========================================
// Public API functions
// ===========================================

/*
 * @brief  Initializes the kernel data structures
 * @return None
 */
void osKernelInit(void) {
    __asm("SVC #1");
}

/*
 * @brief  Starts a null task on the kernel
 * @return RTX_ERR if kernel already started, else RTX_OK
 */
int osKernelStart(void) {
    __asm("SVC #3");
    return RTX_ERR;
}

/*
 * @brief  Creates a task and adds it to the ready queue
 * @argval task  - Pointer to a TCB structure with task info
 * @return RTX_OK on success, RTX_ERR on failure
 */
int osCreateTask(TCB* task) {
    // DIAGNOSTIC: Print function entry and stack pointer
    U32 current_sp;
    __asm volatile("MRS %0, PSP" : "=r"(current_sp));
    printf("DIAG: osCreateTask ENTRY - current_tid=%d, PSP=0x%08X\r\n", current_tid, current_sp);
    
    task_shadow = *task; // Make a copy to prevent corruption during context switch

    // DIAGNOSTIC: Print TCB contents before SVC
    printf("DIAG: TCB before SVC - ptask=0x%08X, stack_size=%d, tid=%d, state=%d\r\n", 
           (U32)task_shadow.ptask, task_shadow.stack_size, task_shadow.tid, task_shadow.state);

    int result;
    __asm volatile(
        "mov r0, %1   \n"  // Pass task pointer as arg in r0 (becomes args[0])
        "svc #2       \n"  // Trigger SVC
        "mov %0, r0   \n"  // Retrieve return value from r0
        : "=r"(result)     // output
        : "r"(&task_shadow) // input
        : "r0", "memory"    // clobbered
    );

    // DIAGNOSTIC: Print function exit and result
    __asm volatile("MRS %0, PSP" : "=r"(current_sp));
    printf("DIAG: osCreateTask EXIT - result=%d, PSP=0x%08X\r\n", result, current_sp);

    return result;
}

/*
 * @brief  Voluntarily stops the current task and allows the scheduler to run
 * @return None
 */
void osYield(void) {
    __asm("SVC #4");
}

/*
 * @brief  Gets TCB for a task
 * @argval TID        - Task ID of the task to get info for
 * @argval task_copy  - Pointer to a TCB structure to copy the task info into
 * @return RTX_OK on success, RTX_ERR on failure
 */
int osTaskInfo(task_t TID, TCB* task_copy) {
    // Check TID validity
    if (TID >= MAX_TASKS || tcb_used[TID] == 0) {
        return RTX_ERR;
    }

    // Copy kernel-managed TCB to user-provided pointer
    *task_copy = tcb_array[TID];
    return RTX_OK;
}

/*
 * @brief  Gets the current task ID
 * @return TID of the current task, or TID_NULL if kernel not started
 */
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
