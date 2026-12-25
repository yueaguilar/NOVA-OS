#ifndef NOVA_SYSCALLS_H
#define NOVA_SYSCALLS_H

#include <stdint.h>

#define NOVA_SYSCALL_WRITE 1
#define NOVA_SYSCALL_EXIT 2
#define NOVA_SYSCALL_GETPID 3
#define NOVA_SYSCALL_MALLOC 4
#define NOVA_SYSCALL_FREE 5

void syscalls_init(void);

#endif
