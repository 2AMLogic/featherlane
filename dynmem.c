#include <stdint.h>

#include "dynmem.h"

#ifdef STD_MALLOC
#include <stdlib.h>

void *malloc_c(uint32_t size) {
	return malloc(size);
}

void free_c(const void *ptr) {
	free(ptr);
}

void dynmem_reset(void) {}
void dynmem_mark(void) {}
void dynmem_clean(void) {}

#else

#endif
