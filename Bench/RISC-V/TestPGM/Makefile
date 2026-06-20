PROJECT:=init
OBJECTS:=$(PROJECT).o
TARGETS:=$(OBJECTS) $(PROJECT).elf $(PROJECT).debug.txt $(PROJECT).bin

all : $(TARGETS)

ARCHFLAGS:=-march=rv32im -mabi=ilp32

PREFIX:=/usr/bin/riscv64-unknown-elf-

CFLAGS:=-fno-stack-protector -fno-pic -g -O2 $(ARCHFLAGS) -static -ffreestanding
LDFLAGS:=-T ./flatfile.lds -nostdlib -Wl,--gc-sections

init.o: init.S
	$(PREFIX)as $(ARCHFLAGS) -mno-relax -o $@ $<

basic.o: basic.S
	$(PREFIX)as $(ARCHFLAGS) -mno-relax -o $@ $<

$(PROJECT).elf : $(OBJECTS)
	$(PREFIX)gcc -o $@ $(OBJECTS) $(CFLAGS) $(LDFLAGS)

$(PROJECT).debug.txt : $(PROJECT).elf
	$(PREFIX)objdump -t $^ > $@
	$(PREFIX)objdump -S $^ >> $@

$(PROJECT).bin : $(PROJECT).elf
	$(PREFIX)objcopy $(PROJECT).elf -O binary --only-section=.text $(PROJECT).bin
	java ToVerilogHex.java $(PROJECT).bin $(PROJECT).txt 768

clean :
	rm -rf $(TARGETS)
	rm -rf $(OBJECTS)
