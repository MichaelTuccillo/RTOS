
  .syntax unified
  .cpu cortex-m4
  .fpu softvfp
  .thumb

  .global PendSV_Handler

 .thumb_func
 PendSV_Handler:
  TST lr, #4
  ITE EQ
  MRSEQ r0, MSP
  MRSNE r0, PSP
  B PendSV_Handler_Main
