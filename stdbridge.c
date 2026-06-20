#include <stdint.h>
#include <stdio.h>
#include <time.h>
#include <stdlib.h>

#include "stdbridge.h"

void b_exit(uint8_t code) {
	exit(code);
}

void b_flush() {
	fflush(stdout);
}

uint64_t b_time() {
	return time(NULL);
}

ftype b_fopen(const char* fname, uint8_t dir) {
	return fopen(fname, dir ? "wb" : "rb");
}

void b_fclose(ftype* fil) {
	fclose(*fil);
}

uint32_t b_fwrite(const uint8_t* buff, uint32_t count, ftype* fil) {
	return fwrite(buff, 1, count, *fil);
}

uint32_t b_fread(uint8_t* buff, uint32_t count, ftype* fil) {
	return fread(buff, 1, count, *fil);
}

void b_seek(uint64_t position, ftype* fil) {
	fseek(*fil, position, SEEK_SET);
}
