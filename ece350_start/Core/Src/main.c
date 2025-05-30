/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file           : main.c
  * @brief          : Main program body
  ******************************************************************************
  * @attention
  *
  * Copyright (c) 2023 STMicroelectronics.
  * All rights reserved.
  *
  * This software is licensed under terms that can be found in the LICENSE file
  * in the root directory of this software component.
  * If no LICENSE file comes with this software, it is provided AS-IS.
  *
  ******************************************************************************
  */
/* USER CODE END Header */

/* Includes ------------------------------------------------------------------*/
#include "main.h"
#include <stdio.h> // Only printf is implemented. Anything else is up to you!
#include "common.h"
#include "k_task.h"

/* Main ----------------------------------------------------------------------*/


/**
  * @brief  The application entry point.
  * @retval int
  */
int main(void)
{

  /* MCU Configuration: Don't change this or the whole chip won't work!*/

  /* Reset of all peripherals, Initializes the Flash interface and the Systick. */
  HAL_Init();
  /* Configure the system clock */
  SystemClock_Config();

  /* Initialize all configured peripherals */
  MX_GPIO_Init();
  MX_USART2_UART_Init();

  /* MCU Configuration is now complete. Start writing your code below this line */

  osKernelInit();

  TCB mytaskone = (TCB){
	.ptask = &thread_one, //expect this to go into kernel's copy
	.stack_size = STACK_SIZE, //expect this to go into kernel's copy
	.tid = 0xff, //kernel to assign a TID between 1-15
	.stack_high = 0, //expect kernel's copy to get an allocated stack address
  };

  if (osCreateTask(&mytaskone) != 0) { //if successful this should have updated the user's copy with the TID assigned
	printf("FAIL: osCreateTask failed\r\n");
	return 0;
  }

  TCB mytasktwo = (TCB){
  	.ptask = &thread_two, //expect this to go into kernel's copy
  	.stack_size = STACK_SIZE, //expect this to go into kernel's copy
  	.tid = 0xff, //kernel to assign a TID between 1-15
  	.stack_high = 0, //expect kernel's copy to get an allocated stack address
  };

  if (osCreateTask(&mytasktwo) != 0) { //if successful this should have updated the user's copy with the TID assigned
  	printf("FAIL: osCreateTask failed\r\n");
  	return 0;
  }

  TCB infiniteTask = (TCB){
	.ptask = &infinite_print, //expect this to go into kernel's copy
	.stack_size = STACK_SIZE, //expect this to go into kernel's copy
	.tid = 0xff, //kernel to assign a TID between 1-15
	.stack_high = 0, //expect kernel's copy to get an allocated stack address
  };

//  if (osCreateTask(&infiniteTask) != 0) { //if successful this should have updated the user's copy with the TID assigned
//	printf("FAIL: osCreateTask failed\r\n");
//	return 0;
//  }

  osKernelStart();

  /* Infinite loop */
  /* USER CODE BEGIN WHILE */
  while (1) {
    /* USER CODE END WHILE */
    /* USER CODE BEGIN 3 */
  }
  /* USER CODE END 3 */
}

