        .syntax unified
        .thumb

        /* These symbols must exist in k_task.c */
        .extern schedule_next
        .extern get_current_task_stack_ptr

        .global PendSV_Handler
        .type   PendSV_Handler, %function

PendSV_Handler:

        PUSH    {LR}
	    BL      get_current_task_stack_ptr
	    POP     {LR}

	    CBZ R0, skip_save

        MRS     R2, PSP
        STMDB   R2!, {R4-R11}

        STR		R2, [R0]

	skip_save:
		PUSH    {LR}
        BL      schedule_next
        POP     {LR}

		PUSH    {LR}
        BL      get_current_task_stack_ptr
        POP     {LR}

        LDR     R1, [R0]
        LDMIA   R1!, {R4-R11}
        MSR     PSP, R1

        LDR     LR, =0xFFFFFFFD

        BX      LR
