#ifndef NOVA_PROCESS_H
#define NOVA_PROCESS_H

#include <stdint.h>

#define NOVA_MAX_PROCESSES 16

typedef enum {
    NOVA_PROCESS_UNUSED = 0,
    NOVA_PROCESS_READY,
    NOVA_PROCESS_RUNNING,
    NOVA_PROCESS_BLOCKED,
    NOVA_PROCESS_TERMINATED
} nova_process_state_t;

typedef struct __attribute__((packed)) nova_cpu_context {
    uint32_t edi;
    uint32_t esi;
    uint32_t ebp;
    uint32_t esp;
    uint32_t ebx;
    uint32_t edx;
    uint32_t ecx;
    uint32_t eax;
    uint32_t int_no;
    uint32_t err_code;
    uint32_t eip;
    uint32_t cs;
    uint32_t eflags;
} nova_cpu_context_t;

typedef struct {
    uint32_t pid;
    nova_process_state_t state;
    uint8_t priority;
    uint32_t cpu_ticks;
    nova_cpu_context_t* context;
} nova_process_t;

void process_init(void);
uint32_t process_create(uint32_t entry_address, uint8_t priority);
void process_exit(uint32_t pid);
nova_cpu_context_t* scheduler_tick(nova_cpu_context_t* registers);
uint32_t process_count(void);
const nova_process_t* process_get(uint32_t pid);

#endif
