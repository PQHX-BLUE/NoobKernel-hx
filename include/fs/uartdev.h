#pragma once

#include <fs/file.h>

/* Allocate a file descriptor backed by UART for stdin/stdout/stderr.
 * flags: O_RDONLY for stdin, O_WRONLY for stdout/stderr.
 * The returned file has f_inode = NULL (character device without backing inode). */
struct file *uartdev_alloc_file(int flags);
