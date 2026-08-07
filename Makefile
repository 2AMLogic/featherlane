CC = gcc
LD = gcc

CCFLAGS += -O3 -g -Wall -DVISUALIZE -DVERILOG_DUMPS -DSTD_MALLOC
LDFLAGS += -lm -lpng

all: fl

OBJS=main.o stdbridge.o logger.o parser.o utils.o dynmem.o number_parser.o hash_map.o node.o logic.o logic_generator.o xorshift.o adder.o techmap.o placer.o router.o pdn.o streamout.o

%.o: %.c
	 $(CC) $(CCFLAGS) -c -o $@ $<

fl:	$(OBJS)
	$(LD) -o fl $^ $(LDFLAGS)

clean:
	 rm -rf *.o fl

.PHONY: all echo clean
