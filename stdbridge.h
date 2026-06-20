#ifndef STDBRIDGE_H_
#define STDBRIDGE_H_

#include <stdio.h>

#define FILE_DIR_READ 0
#define FILE_DIR_WRITE 1
#define FOPEN_BAD_RES 0

typedef FILE* ftype;

void b_flush();
uint64_t b_time();

ftype b_fopen(const char* fname, uint8_t dir);
void b_fclose(ftype* fil);
uint32_t b_fwrite(const uint8_t* buff, uint32_t count, ftype* fil);
uint32_t b_fread(uint8_t* buff, uint32_t count, ftype* fil);
void b_seek(uint64_t position, ftype* fil);
void b_exit(uint8_t code);

#endif
