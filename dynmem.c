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

void dynmem_stat(void) {
	LOG_WARNING("Can’t print dynamic memory statistics as FeatherLane is using an external memory allocator.");
}

#else

#include "logger.h"
#include "stdbridge.h"

#define HEAP_SIZE 128*1024*1024
#define HEAP_MAGIC_VAL 0xFEEB0A0A

uint8_t heapmem[HEAP_SIZE];

//Ensure length of this struct is divisible by 4
typedef struct DHeader {
	struct DHeader* next;
	uint32_t magic;
	uint32_t size: 29,
	version: 2,
	free: 1;
} DHeader;

static uint8_t version = 0;
static uint32_t total_alloc = 0;
static uint32_t peak_alloc = 0;

void dynmem_reset(void) {
	DHeader* temp = (DHeader*)heapmem;
	temp->next = NULL;
	temp->size = HEAP_SIZE - sizeof(DHeader);
	temp->free = 1;
	temp->version = 0;
	version = 0;
	temp->magic = HEAP_MAGIC_VAL;
}

void *malloc_c(uint32_t size) {
	if((size & 3) != 0) {
		//Always word-align, just to be safe.
		size += 4 - (size & 3);
	}
	DHeader* iter = (DHeader*)heapmem;
	while(iter) {
		if(iter->magic != HEAP_MAGIC_VAL) {
			LOG_ERROR("Corrupt heap canary encountered");
			b_exit(1);
			return NULL;
		}
		if(iter->next == iter) {
			LOG_ERROR("Cyclical reference on heap encountered");
			b_exit(1);
			return NULL;
		}
		if(iter->free && iter->size >= size) {
			uint32_t remaining = iter->size - size;
			if(remaining <= sizeof(DHeader)) {
				//Not enough space for another segment, so take up all the bytes
				size += remaining;
				remaining = 0;
			}
			if(remaining != 0) {
				DHeader* next = (DHeader*)((uint8_t*)iter + sizeof(DHeader) + size);
				next->magic = HEAP_MAGIC_VAL;
				next->free = 1;
				next->size = remaining - sizeof(DHeader);
				next->next = iter->next;
				iter->next = next;
			}
			iter->free = 0;
			iter->size = size;
			iter->version = version;
			total_alloc += size;
			if(total_alloc > peak_alloc) peak_alloc = total_alloc;
			return (uint8_t*)iter + sizeof(DHeader);
		}
		iter = iter->next;
	}
	LOG_ERROR("Heap out of memory");
	b_exit(1);
	return NULL;
}

void free_c(const void *ptr) {
	DHeader* hdr = (DHeader*)((uint8_t*)ptr - sizeof(DHeader));
	if(hdr->magic != HEAP_MAGIC_VAL) {
		LOG_ERROR("Invalid pointer for free");
		b_exit(1);
	}
	if(hdr->free) {
		LOG_ERROR("Double-free detected");
		b_exit(1);
	}
	hdr->free = 1;
	total_alloc -= hdr->size;
	DHeader* prev = NULL;
	DHeader* iter = (DHeader*)heapmem;
	while(iter) {
		if(iter->magic != HEAP_MAGIC_VAL) {
			LOG_ERROR("Corrupt heap canary encountered");
			b_exit(1);
			return NULL;
		}
		if(iter == hdr) {
			if(prev && prev->free) {
				prev->size += hdr->size + sizeof(DHeader);
				prev->next = hdr->next;
				hdr = prev;
			}
			if(hdr->next && hdr->next->free) {
				hdr->size += hdr->next->size + sizeof(DHeader);
				hdr->next = hdr->next->next;
			}
			
			/*printf("~~~~~~~~~~~~~~~~~~~ %lx\r\n", heapmem);
			DHeader* iter = (DHeader*)heapmem;
			while(iter) {
				if(iter->magic != HEAP_MAGIC_VAL) {
					LOG_ERROR("Corrupt heap canary encountered");
					b_exit(1);
				}
				if(iter->next == iter) {
					LOG_ERROR("Cyclical reference on heap encountered");
					b_exit(1);
				}
				printf("%lx - %u %c\r\n", (uint64_t)iter, iter->size, iter->free ? 'f' : 'a');
				iter = iter->next;
			}*/
			return;
		}
		prev = iter;
		iter = iter->next;
	}
	LOG_ERROR("free pointer not found in heap");
	b_exit(1);
}

void dynmem_mark(void) {
	version++;
}

void dynmem_clean(void) {
	DHeader* prev = (DHeader*)heapmem;
	DHeader* iter = (DHeader*)heapmem;
	while(iter) {
		if(!iter->free && iter->version < version) {
			free_c((uint8_t*)iter + sizeof(DHeader));
			iter = prev;
			continue;
		}
		prev = iter;
		iter = iter->next;
	}
}

void dynmem_stat(void) {
	LOG_INFO("Current dynamic allocations: %u", total_alloc);
	LOG_INFO("Peak dynamic allocations: %u", peak_alloc);
}

#endif
