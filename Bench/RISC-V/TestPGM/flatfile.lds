ENTRY(_start)

__DYNAMIC = 0;

MEMORY {
	ROM (rw) : ORIGIN = 0x0000, LENGTH = 0x3000
	RAM (rw) : ORIGIN = 0x3000, LENGTH = 0x1000
	STACK (rx) : ORIGIN = 0x4000, LENGTH = 0x1000
}
SECTIONS {
	.text : {
		. = ALIGN(4);
		_stext = .;
		*(.text*)
		. = ALIGN(4);
		*(.rodata*)
		*(.srodata*)
		_etext = .;
		_sidata = _etext;
	} >ROM
	
	.bss : {
		_sbss = .;
		*(.bss)
		*(.bss.*)
		_ebss = .;
	} >RAM
	
	.stack : {
		_sstack = .;
		. = . + LENGTH(STACK);
		_estack = .;
	} >STACK
	
	/DISCARD/ :
	{
		*(.interp)
		*(.dynsym)
		*(.dynstr)
		*(.header)
	} : phdr
}
