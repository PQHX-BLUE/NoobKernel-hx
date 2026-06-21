#pragma once

#include <misc/stddef.h>

int buddy_init();
void *buddy_alloc(size_t size);
void buddy_free(void *ptr);

/* page-level buddy ops: embed free-list metadata in the page itself (Linux 5.1) */
void *buddy_alloc_page(void);
void buddy_free_page(void *addr);

void buddy_test();
