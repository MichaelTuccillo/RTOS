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

#define SHPR2 (*((volatile uint32_t*)0xE000ED1C))//SVC is bits 31-28
#define SHPR3 (*((volatile uint32_t*)0xE000ED20))//SysTick is bits 31-28, and PendSV is bits 23-20

/* Declarations --------------------------------------------------------------*/
void SVC_Handler_Main(unsigned int *svc_args);
void PendSV_Handler_Main(void);
void osKernelInit(void);
int osCreateTask(TCB* task);
int osKernelStart(void);
void osYield(void);
int osTaskInfo(task_t TID, TCB* task_copy);
task_t osGetTID(void);
int osTaskExit(void);
TCB* get_current_task(void);
void schedule_next(void);
U32* get_current_task_stack_ptr(void);
void osSleep(int timeInMs);
void osPeriodYield();
int osSetDeadline(int deadline, task_t TID);
int osCreateDeadlineTask(int deadline, TCB* task);

#endif /* INC_K_TASK_H_ */
