/**
 *
 *  Copyright (C) 2025-2026 Roman Pauer
 *
 *  Permission is hereby granted, free of charge, to any person obtaining a copy of
 *  this software and associated documentation files (the "Software"), to deal in
 *  the Software without restriction, including without limitation the rights to
 *  use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies
 *  of the Software, and to permit persons to whom the Software is furnished to do
 *  so, subject to the following conditions:
 *
 *  The above copyright notice and this permission notice shall be included in all
 *  copies or substantial portions of the Software.
 *
 *  THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 *  IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 *  FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 *  AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 *  LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 *  OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
 *  SOFTWARE.
 *
 */

#if !defined(_GAME_MEMORY_H_INCLUDED_)
#define _GAME_MEMORY_H_INCLUDED_

#ifdef __cplusplus

#include <cstdint>

int x86_init_malloc(void);
void x86_deinit_malloc(void);

void *x86_malloc(unsigned int size);
void x86_free(void *ptr);
void *x86_calloc(unsigned int nmemb, unsigned int size);
void *x86_realloc(void *ptr, unsigned int size);

void *map_memory_32bit(unsigned int size, int only_address_space);
void unmap_memory_32bit(void *mem, unsigned int size);

// Maya: save states. The game's heap is a list of blocks of low memory; a state keeps
// their addresses, their allocator bookkeeping and their contents.
typedef struct {
    uint32_t address;
    int32_t size, offset_first_free, offset_largest_free, offset_largest_free_prev;
} x86_heap_block_info;
void x86_heap_lock(void);
void x86_heap_unlock(void);
// The blocks, oldest first; returns how many there are (at most `max` are written)
int x86_heap_blocks(x86_heap_block_info *out, int max);
// Calls `cb` for the free space of a block (past each free block's 8-byte header)
void x86_heap_free_ranges(uint32_t address, void (*cb)(void *user, uint32_t start, uint32_t length), void *user);
// Makes the heap exactly these blocks (oldest first), mapping missing ones at their
// addresses and unmapping the others. Contents are left as they are. 0 = done; on an
// error (an address that cannot be mapped) nothing is changed.
int x86_heap_set_blocks(const x86_heap_block_info *blocks, int count);

#ifdef PTROFS_64BIT

int initialize_pointer_offset(void);

#endif

#else

#include <stdlib.h>

#define x86_malloc malloc
#define x86_free free
#define x86_calloc calloc
#define x86_realloc realloc

#endif

#endif /* _GAME_MEMORY_H_INCLUDED_ */

