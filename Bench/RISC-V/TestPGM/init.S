.section .text
.global _start
.type _start, @function
.option norelax

.lcomm temp1, 4

_start:
	nop
	#Setup stack pointer
	la sp, _estack
	
	la a0, _sbss
	la a1, _ebss
	bge a0, a1, end_init_bss
loop_init_bss:
	sw zero, 0(a0)
	addi a0, a0, 4
	blt a0, a1, loop_init_bss
end_init_bss:
	
	#don’t touch: x0, x1, x2, x3, x4
	
	li x20, 200
	li x21, 388
	add x22, x20, x21
	sub x22, x22, x20
	li x7, 0x2938
	slli x7, x7, 8
	ori x7, x7, 0xAB
	slli x7, x7, 10
	li x21, 3
	sra x7, x7, x21
	
	la x8, temp1
	sw x7, 0(x8)
	lb x7, 3(x8)
	lbu x7, 3(x8)
	lw x20, 0(x8)
	li x20, 0xABCD
	sb x20, 0(x8)
	sb x20, 1(x8)
	lhu x20, 0(x8)
	
	li x8, 0xDEDEC0FE
	lw x20, 0(x8)
	sw zero, 0(x8)
	
	li x11, 0x37AC49
	li x12, 0x4748AABB
	mul x10, x11, x12
	mulh x10, x11, x12
	div x10, x12, x11
	rem x10, x12, x11

halt:
	nop
	j halt

.section .rodata
hellorld: .asciz "Hellorld!\r\n"
