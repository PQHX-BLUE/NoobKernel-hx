#pragma once

#include <misc/stddef.h>
#include <sync/spinlock.h>
#include <fs/file.h>

#define PIPE_SIZE 4096

struct pipe {
	char buf[PIPE_SIZE];
	u32 rpos;
	u32 wpos;
	int nreaders;
	int nwriters;
	int nref;
	bool nonblock;
	spinlock_t lock;
	void *rchan;
	void *wchan;
};

struct pipe *pipe_alloc(int flags);
ssize_t pipe_read(struct file *file, void *buf, size_t count, loff_t *pos);
ssize_t pipe_write(struct file *file, const void *buf, size_t count,
		   loff_t *pos);
int pipe_release(struct inode *inode, struct file *file);
