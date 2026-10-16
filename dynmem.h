#ifndef DYNMEM_H_
#define DYNMEM_H_

void *malloc_c(uint32_t size);
void free_c(const void *ptr);
void dynmem_reset(void);
void dynmem_mark(void);
void dynmem_clean(void);
void dynmem_stat(void);

#endif
