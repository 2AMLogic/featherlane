.section .text
.global _start
.type _start, @function
.option norelax

.lcomm temp1, 4

_start:
	nop
	#Setup stack pointer
	la sp, _estack
	
#	la a0, _sbss
#	la a1, _ebss
#	bge a0, a1, end_init_bss
#loop_init_bss:
#	sw zero, 0(a0)
#	addi a0, a0, 4
#	blt a0, a1, loop_init_bss
#end_init_bss:
#	
#	#don’t touch: x0, x1, x2, x3, x4
#	
#	li x20, 200
#	li x21, 388
#	add x22, x20, x21
#	sub x22, x22, x20
#	li x7, 0x2938
#	slli x7, x7, 8
#	ori x7, x7, 0xAB
#	slli x7, x7, 10
#	li x21, 3
#	sra x7, x7, x21
#	
#	la x8, temp1
#	sw x7, 0(x8)
#	lb x7, 3(x8)
#	lbu x7, 3(x8)
#	lw x20, 0(x8)
#	li x20, 0xABCD
#	sb x20, 0(x8)
#	sb x20, 1(x8)
#	lhu x20, 0(x8)
#	
#	li x8, 0xDEDEC0FE
#	lw x20, 0(x8)
#	sw zero, 0(x8)
#	
#	li x11, 0x37AC49
#	li x12, 0x4748AABB
#	mul x10, x11, x12
#	mulh x10, x11, x12
#	div x10, x12, x11
#	rem x10, x12, x11
	
	sb x0, 0(x0)
	li x20, 0xC8
	li x21, 0x184
	add x22, x20, x21
	sb x22, 0(x0)
	sb x0, 0(x0)
	sh x22, 2(x0)
	sb x0, 0(x0)
	
	la x8, temp1
	li x9, 0xAA552799
	sw x9, 0(x8)
	li x9, 0
	lw x10, 0(x8)
	call disp_reg
	li x9, 0x33
	sb x9, 0(x8)
	li x9, 0xC0
	sb x9, 3(x8)
	li x10, 0
	lw x10, 0(x8)
	call disp_reg
	li x10, 10
	li x11, 11
	blt x10, x11, skip
	sb x10, 0(x0)
skip:
	blt x11, x10, noskip
	sb x11, 0(x0)
noskip:
	li x20, -1
	sub x10, x10, x11
	bne x10, x20, noskip2
	call disp_reg
noskip2:

halt:
	nop
	j halt

disp_reg:
	sh x10, 0(x0)
	sh x10, 2(x0)
	srli x10, x10, 16
	sh x10, 0(x0)
	sh x10, 2(x0)
	sb x0, 0(x0)
	ret

.section .rodata
hellorld: .asciz "Hellorld!\r\n"
