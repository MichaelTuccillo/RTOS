/*
 * k_task.h
 *
 *  Created on: Jan 5, 2024
 *      Author: nexususer
 *
 *      NOTE: any C functions you write must go into a corresponding c file that you create in the Core->Src folder
 */

#ifndef INC_K_TASK_H_
#define INC_K_TASK_H_

#include <stdint.h>
#include "common.h"

/* Declarations --------------------------------------------------------------*/
void SVC_Handler_Main(unsigned int *svc_args);
void PendSV_Handler_Main(void);
void thread_switch(void);
void thread_one(void);
void thread_two(void);
void infinite_print(void);
void osKernelInit(void);
int osCreateTask(TCB* task);
int osKernelStart(void);
void osYield(void);
int osTaskInfo(task_t TID, TCB* task_copy);
task_t osGetTID(void);


#endif /* INC_K_TASK_H_ */
