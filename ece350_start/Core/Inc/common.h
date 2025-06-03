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
#define STACK_SIZE 0x200
#define DORMANT 0
#define READY 1
#define RUNNING 2

// Types
typedef unsigned int U32;
typedef unsigned short U16;
typedef char U8;
typedef unsigned int task_t;

// Task Control Block (TCB)
typedef struct task_control_block {
    void (*ptask)(void* args);
    U32 stack_high;
    task_t tid;
    U8 state;
    U16 stack_size;
    // Add fields like priority, next pointer for queues, etc.
    U32 stack_ptr;
} TCB;

// Free space
typedef struct free_space {
    U32* start;  // Start address of the free space
    U32 size;    // Size of the free space
} FreeSpace;

// Common return status codes
#define RTX_OK 0
#define RTX_ERR (-1)

#endif /* INC_COMMON_H_ */
