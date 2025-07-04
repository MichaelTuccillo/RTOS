/*
 * common.h
 *
 *  Created on: Jan 5, 2024
 *      Author: nexususer
 *
 *      NOTE: If you feel that there are common
 *      C functions corresponding to this
 *      header, then any C functions you write must go into a corresponding c file that you create in the Core->Src folder
 */

#ifndef INC_COMMON_H_
#define INC_COMMON_H_

/* Defines -------------------------------------------------------------------*/
#define TID_NULL 0
#define MAX_TASKS 16
#define STACK_SIZE 0x200  // Increased to 2048 bytes to accommodate local variables (TCBs, etc.)
#define DORMANT 0
#define READY 1
#define RUNNING 2
#define SLEEPING 3
#define DEAD_DFLT 5

// Types
typedef unsigned int U32;
typedef unsigned short U16;
typedef char U8;
typedef unsigned int task_t;

// Task Control Block (TCB) (for thread allocation and memory management)
typedef struct task_control_block {
    void (*ptask)(void* args);
    U32 stack_high;     // (derive from stack_base + stack_size)
    task_t tid;
    U8 state;
    U16 stack_size;
    // Add fields like priority, next pointer for qeues, etc.
    U32 stack_ptr;
    U32 stack_base;
    U16 time_remaining;			// 0 to time_slice
    U16 time_slice;				// configured task deadline
} TCB;

// Stack allocation (memry pool and free space)
typedef struct memory_pool {
    U32 start;              // Start address of total memory
    U32 size;               // Size of total memory
    int head;               // Head of free space linked list
} MemoryPool;

typedef struct free_space {
    U32 start;              // Start address of the free space
    U32 size;               // Size of the free space
    int next;               // Index of next free space (linked list like)
} FreeSpace;

// Common return status codes
#define RTX_OK 0
#define RTX_ERR (-1)

#endif /* INC_COMMON_H_ */
