#pragma once

#define SIGINT   2
#define SIGILL   4
#define SIGTRAP  5
#define SIGKILL  9
#define SIGUSR1 10
#define SIGSEGV 11
#define SIGTERM 15
#define SIGCHLD 17
#define SIGURG   23
#define SIGWINCH 28

#define NSIG 32

#define SIG_DFL ((void *)0)
#define SIG_IGN ((void *)1)
#define SIG_ERR ((void *)-1)
