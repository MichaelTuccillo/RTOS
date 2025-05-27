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


/* Defines -------------------------------------------------------------------*/
#define MAIN_STACK_SIZE 0x400
#define THREAD_STACK_SIZE 0x400


/* Declarations --------------------------------------------------------------*/
void thread_switch(void);
void print_continuously(void);


/* Main ----------------------------------------------------------------------*/

//?A
// WARNING - hardcoded: assumes no prior threads and writes to thread 1
uint32_t* MSP_INIT_VAL;
uint32_t* ADDR_STACK_1;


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

  //?B
  MSP_INIT_VAL = *(uint32_t**)0x0;
  ADDR_STACK_1 = (uint32_t*)( (int)MSP_INIT_VAL - MAIN_STACK_SIZE );

  // Set the Program Status Register (PSR) and Program Counter (PC)
  *(--ADDR_STACK_1) = 1<<24; 						// Set PSR to Thumb mode
  *(--ADDR_STACK_1) = (uint32_t)print_continuously; // Set PC to continue execution at thread function

  // Fill the rest of the registers with dummy data
  for (int i = 0; i < 14; i++) {
	*(--ADDR_STACK_1) = 0xA;
  }

  __asm("SVC #1");

  /* Infinite loop */
  /* USER CODE BEGIN WHILE */
  while (1) {
    /* USER CODE END WHILE */
    /* USER CODE BEGIN 3 */
  }
  /* USER CODE END 3 */
}


/* Helpers -------------------------------------------------------------------*/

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
    	thread_switch();
    	break;
    default: /* unknown SVC */
    	printf("SVC number %i\r\n", svc_number);
      break;
  }
}

/**
 * @brief  Switches from main thread to another thread
 */
void thread_switch(void) {
	// Set stack pointer - note: uses ADDR_STACK_1 initialised in //?A
	__asm("MOV SP, %0"				// %0 is arbitrary placeholder
		:							// No outputs
		: "r" (ADDR_STACK_1)		// Input placeholder of register (r) type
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
