
  .syntax unified
  .cpu cortex-m4
  .fpu softvfp
  .thumb

  .global SVC_Handler

 .thumb_func
 SVC_Handler:
  TST lr, #4
  ITE EQ
  MRSEQ r0, MSP
  MRSNE r0, PSP
  B SVC_Handler_Main
