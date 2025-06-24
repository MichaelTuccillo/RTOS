/*
 * k_mem.c
 *
 *  Created on: May 27, 2025
 *      Author:
 */

#include "k_mem.h"
#include "common.h"
#include <stdio.h>
#include "stm32f4xx.h"

// ===========================================
// Global stuff
// ===========================================

extern int initialized;
char mem_init = 0;

// Addresses for memory manaegment
const extern U32 _img_end;
const extern U32 _estack;
const extern U32 _Min_Stack_Size;
const extern U32 _Min_Heap_Size;
extern task_t current_tid;

// Memory structures
DLLMem free_blocks;
DLLMem used_blocks;

// ===========================================
// Helper functions
// ===========================================

/*
 * @brief Finds free memory block with First Fit and updates free_blocks.
 * @param size Size of memory to allocate in bytes.
 * @return Address of the start of the free block or NULL if not found. 
 */
void* first_fit(size_t size, size_t *actual_size) {
    DLLMemNode *current = free_blocks.head;

    // Traverse the free blocks list
    while (current != NULL) {
        // Found large enough free block
        if (current->data.is_free && current->data.size >= size) {
            U32 address = current->data.start_addr;

            // Split oversized block ONLY if remaining space can hold a DLLMemNode
            if (current->data.size > size && (current->data.size - size) >= sizeof(DLLMemNode)) {
                // Create new free block in remaining space
                MemMeta new_meta = {
                    .is_free = 1,
                    .size = current->data.size - size,
                    .start_addr = address + size,
                    .end_addr = current->data.end_addr,
                    .owner_tid = TID_NULL,
                    .code = 0xC1A0C0DE
                };

                DLLMemNode *new_node = (DLLMemNode*)(address + size);
                new_node->prev = current;
                new_node->data = new_meta;

                // Update free_blocks
                if (current->next) {
                    current->next->prev = new_node;
                    new_node->next = current->next;
                } else {                            // Last node
                    new_node->next = NULL; 
                    free_blocks.tail = new_node;
                }

                // Update current block's metadata
                current->data.size = size;
                current->data.end_addr = address + size - 1;
                current->next = new_node;
                *actual_size = size;
            } // end of oversized block split
            else {
            	*actual_size = current->data.size;
            }

            // Remove current block from free blocks
            if (current->prev) current->prev->next = current->next;
            else free_blocks.head = current->next;

            if (current->next) current->next->prev = current->prev;
            else free_blocks.tail = current->prev;

            return (void*)address;
        }
        current = current->next;  // Move to next node
    }

    return NULL;  // No suitable block found
}

// ===========================================
// OS API
// ===========================================

int k_mem_init_runner() {
	// Check that not initialised and kernel has started
	if (!(free_blocks.head == NULL && free_blocks.tail == NULL && initialized)) {
		return RTX_ERR;
	}

	// Setup first node's metadata
	U32 heap_size = ((U32)&_estack - (U32)&_Min_Stack_Size - (U32)&_img_end - 0x200);
	MemMeta head_meta = {
		.is_free = 1,
		.size = heap_size,
		.start_addr = (U32)((U32)&_img_end + 0x200),
		.end_addr = (U32)((U32)&_img_end + 0x200 + heap_size - 1),
		.owner_tid = TID_NULL,
		.code = 0xC1A0C0DE
	};

	// Overwrite start of heap
	DLLMemNode *free_node = (DLLMemNode*)((U32)&_img_end+0x200);
	free_node->next = NULL;
	free_node->prev = NULL;
	free_node->data = head_meta;

	// Update memory management structures
	free_blocks.head = free_node;
	free_blocks.tail = free_node;
	mem_init = 1;

	return RTX_OK;
}

/*
 * @brief Allocates heap and inits metadata for memory management.
 * @return RTX_OK or RTX_ERR if called multiple times/before kernel init.
 */
int k_mem_init() {
	int result;
	__asm volatile (
		"svc #10 \n"       // Trigger SVC
		"mov %0, r0 \n"   // Retrieve return value from r0
		: "=r" (result)   // output
		:
		: "r0", "memory"            // clobbered
	);
	return result;
}

void* k_mem_alloc_runner(size_t size) {
	// Validation
	U32 heap_size = ((U32)&_estack - (U32)&_Min_Stack_Size - (U32)&_img_end - 0x200);
	size = (size + sizeof(DLLMemNode) + 3) & ~0x3;      // Align to 4 bytes

	if (!mem_init || size == 0 || size > heap_size) {
		return NULL;
	}

	// Outsource DLL block search and free_blocks update
	size_t actual_size = 0;
	U32 address = (U32)first_fit(size, &actual_size);
	if (!address) return NULL;

	// Copy metadata into allocated block
	MemMeta meta = {
		.is_free = 0,
		.size = actual_size,
		.start_addr = (U32)(address),
		.end_addr = (U32)(address + actual_size - 1),
		.owner_tid = current_tid,
		.code = 0xC1A0C0DE
	};

	// Update used_blocks control structure
	DLLMemNode *used_node = (DLLMemNode*)(address);
	used_node->next = NULL;
	used_node->prev = used_blocks.tail;
	used_node->data = meta;

	if (used_blocks.tail) used_blocks.tail->next = used_node;
	else used_blocks.head = used_node;                  // First node
	used_blocks.tail = used_node;

	// Usable memory after metadata
	return (void*)(address + sizeof(DLLMemNode));
}

/*
 * @brief Allocates size bytes using First Fit.
 * @param size Size of memory to allocate in bytes.
 * @return start of usable memory (after metadata) or NULL on failure.
 */
void* k_mem_alloc(size_t size) {
	void* result;
	__asm volatile (
		"mov r0, %1 \n"   // Pass task pointer as arg in r0 (becomes args[0])
		"svc #8 \n"       // Trigger SVC
		"mov %0, r0 \n"   // Retrieve return value from r0
		: "=r" (result)   // output
		: "r" (size)      // input
		: "r0", "memory"            // clobbered
	);
	return (void*)result;
}


int k_mem_dealloc_runner(void* ptr) {
	// Validation
	if (ptr == NULL) return RTX_OK;
	if (!mem_init) return RTX_ERR;

	DLLMemNode *node = (DLLMemNode*)((U32)ptr - sizeof(DLLMemNode));
	MemMeta *meta = &(node->data);
	if (meta->code != 0xC1A0C0DE || meta->owner_tid != current_tid || meta->is_free) {
		return RTX_ERR;  // Invalid metadata
	}

	// Remove node from used_blocks
	if (node->prev) node->prev->next = node->next;
	else used_blocks.head = node->next;                 // First node
	if (node->next) node->next->prev = node->prev;
	else used_blocks.tail = node->prev;                 // Last node

	node->data.is_free = 1;
	node->data.owner_tid = TID_NULL;
	node->data.code = 0xC1A0C0DE;

	// Add node to free_blocks, coalesce if possible (with next then previous)
	DLLMemNode *current = free_blocks.head;
	DLLMemNode *prev = NULL;
	while (current != NULL && current->data.start_addr < meta->start_addr) {
		prev = current;
		current = current->next;
	}

	// Insert node in free_blocks
	node->next = current;
	node->prev = prev;

	if (prev) prev->next = node;
	else free_blocks.head = node;                       // First node

	if (current) current->prev = node;
	else free_blocks.tail = node;                       // Last node

	// Coalesce with next node if possible
	if (node->next && node->next->data.start_addr == meta->end_addr + 1) {
		node->data.size += node->next->data.size;
		node->data.end_addr = node->next->data.end_addr;
		node->next = node->next->next;
		if (node->next) node->next->prev = node;
		else free_blocks.tail = node;                   // Last node
	}

	// Coalesce with previous node if possible
	if (prev && prev->data.end_addr + 1 == meta->start_addr) {
		prev->data.size += node->data.size;
		prev->data.end_addr = node->data.end_addr;
		prev->next = node->next;
		if (node->next) node->next->prev = prev;
		else free_blocks.tail = prev;                   // Last node
	}

	return RTX_OK;
}

/*
 * @brief Frees memory if current task owns it. Coalescees if possible.
 * @param ptr Pointer to start of usable memory (after metadata).
 * @return RTX_OK on success, RTX_ERR on failure.
 */
int k_mem_dealloc(void* ptr) {
	int result;
	__asm volatile (
		"mov r0, %1 \n"   // Pass task pointer as arg in r0 (becomes args[0])
		"svc #9 \n"       // Trigger SVC
		"mov %0, r0 \n"   // Retrieve return value from r0
		: "=r" (result)   // output
		: "r" (ptr)      // input
		: "r0", "memory"            // clobbered
	);
	return result;
}


/*
 * @brief Counts number of free blocks of size < size.
 * @param size Size of memory to check for fragmentation in bytes.
 * @return Number of free blocks smaller than size.
 */
int k_mem_count_extfrag(size_t size) {
    if (!mem_init || size == 0) return 0;
    int count = 0;

    DLLMemNode *current = free_blocks.head;
    while (current != NULL) {
        if (current->data.is_free && current->data.size < size) count++;
        current = current->next;
    }

    return count;
}
