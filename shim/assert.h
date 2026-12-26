#pragma once
#include <stddef.h>
#ifndef assert
#define assert(x) ((void)0)
#endif
extern "C" { void* memcpy(void*,const void*,size_t); void* memset(void*,int,size_t); int memcmp(const void*,const void*,size_t); size_t strlen(const char*); int rand(void); void* malloc(size_t); void free(void*); void* realloc(void*,size_t); int abs(int); }
#define RAND_MAX 0x7fff
