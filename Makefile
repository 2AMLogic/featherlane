CC = gcc
LD = gcc
AR = ar

CCFLAGS += -O3 -g -Wall -DVISUALIZE -DVERILOG_DUMPS -DSTD_MALLOC
LDFLAGS += -lm -lpng

all: fl

OBJS=main.o stdbridge.o logger.o parser.o utils.o dynmem.o number_parser.o hash_map.o node.o logic.o logic_generator.o xorshift.o adder.o techmap.o placer.o router.o pdn.o streamout.o
LIB_OBJS=$(filter-out main.o,$(OBJS))
TEST_SRCS=$(sort $(wildcard tests/test_*.c))
TEST_BINS=$(TEST_SRCS:.c=)

%.o: %.c
	 $(CC) $(CCFLAGS) -c -o $@ $<

fl:	$(OBJS)
	$(LD) -o fl $^ $(LDFLAGS)

libfl.a: $(LIB_OBJS)
	rm -f $@ && $(AR) rcs $@ $^

tests/test_%: tests/test_%.c libfl.a
	$(CC) $(CCFLAGS) -I. -o $@ $< libfl.a $(LDFLAGS)

test: $(TEST_BINS)
	@set -e; for t in $(TEST_BINS); do \
		echo "Running $$t"; \
		./"$$t"; \
	done

clean:
	 rm -rf *.o fl libfl.a $(TEST_BINS)

.PHONY: all echo clean test
