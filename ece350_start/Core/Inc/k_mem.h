/*
 * k_mem.h
 *
 *  Created on: Jan 5, 2024
 *      Author: nexususer
 *
 *      NOTE: any C functions you write must go into a corresponding c file that you create in the Core->Src folder
 */

#ifndef INC_K_MEM_H_
#define INC_K_MEM_H_
#define _img_start 0x20000000

#include <stddef.h>               // For size_t
#include "common.h"

// Data structures
typedef struct mem_metadata {
    char is_free;                 // Flag indicating if the block is free
    unsigned int size;            // Size of the memory block
    unsigned int start_addr;      // Start address of the memory block
    unsigned int end_addr;        // End address of the memory block
    int owner_tid;                // TID of task that owns this memory block
                                  // If TID_NULL, then owned by kernel
    unsigned int code;            // Code for the memory block (for debugging
                                  // memory alignment issues)
} MemMeta;

typedef struct DLLMem {
    struct DLLMemNode* head;  // Pointer to the head of the doubly linked list
    struct DLLMemNode* tail;  // Pointer to the tail of the doubly linked list
} DLLMem;

typedef struct DLLMemNode {
    struct mem_metadata data;   // Pointer to the data
    struct DLLMemNode* next;    // Pointer to the next node in the list
    struct DLLMemNode* prev;    // Pointer to the previous node in the list
} DLLMemNode;

// Memory management functions
int k_mem_init();
int k_mem_init_runner();
void* k_mem_alloc(size_t size);
void* k_mem_alloc_runner(size_t size);
int k_mem_dealloc(void* ptr);
int k_mem_dealloc_runner(void* ptr);
int k_mem_count_extfrag(size_t size);


#endif /* INC_K_MEM_H_ */
