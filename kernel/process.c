#include "process.h"

#define NOVA_TASK_STACK_SIZE 4096u

static nova_process_t processes[NOVA_MAX_PROCESSES];
static uint32_t next_pid = 1;
static int32_t current_process;
static uint8_t task_stacks[NOVA_MAX_PROCESSES - 1][NOVA_TASK_STACK_SIZE]
    __attribute__((aligned(16)));

static void task_return_trampoline(void) __attribute__((noreturn));

static void task_return_trampoline(void)
{
    processes[current_process].state = NOVA_PROCESS_TERMINATED;
    for (;;) __asm__ volatile ("hlt");
}

void process_init(void)
{
    for (uint32_t i = 0; i < NOVA_MAX_PROCESSES; i++) {
        processes[i].pid = 0;
        processes[i].state = NOVA_PROCESS_UNUSED;
        processes[i].priority = 0;
        processes[i].cpu_ticks = 0;
        processes[i].context = 0;
    }

    processes[0].state = NOVA_PROCESS_RUNNING;
    processes[0].priority = 255;
    current_process = 0;
    next_pid = 1;
}

uint32_t process_create(uint32_t entry_address, uint8_t priority)
{
    if (entry_address == 0) return 0;

    for (uint32_t i = 1; i < NOVA_MAX_PROCESSES; i++) {
        if (processes[i].state != NOVA_PROCESS_UNUSED &&
            processes[i].state != NOVA_PROCESS_TERMINATED) continue;

        uint32_t* stack_top = (uint32_t*)&task_stacks[i - 1][NOVA_TASK_STACK_SIZE];
        *--stack_top = (uint32_t)task_return_trampoline;
        uint32_t* frame = stack_top;
        frame -= sizeof(nova_cpu_context_t) / sizeof(uint32_t);
        for (uint32_t j = 0; j < sizeof(nova_cpu_context_t) / sizeof(uint32_t); j++) {
            frame[j] = 0;
        }

        nova_cpu_context_t* context = (nova_cpu_context_t*)frame;
        context->int_no = 32;
        context->eip = entry_address;
        context->cs = 0x08;
        context->eflags = 0x202;

        processes[i].pid = next_pid++;
        if (next_pid == 0) next_pid = 1;
        processes[i].state = NOVA_PROCESS_READY;
        processes[i].priority = priority;
        processes[i].cpu_ticks = 0;
        processes[i].context = context;
        return processes[i].pid;
    }

    return 0;
}

void process_exit(uint32_t pid)
{
    if (pid == 0) return;
    for (uint32_t i = 1; i < NOVA_MAX_PROCESSES; i++) {
        if (processes[i].pid == pid && processes[i].state != NOVA_PROCESS_UNUSED) {
            processes[i].state = NOVA_PROCESS_TERMINATED;
            return;
        }
    }
}

static int32_t find_next_process(void)
{
    for (uint32_t step = 1; step <= NOVA_MAX_PROCESSES; step++) {
        int32_t candidate = (current_process + (int32_t)step) % NOVA_MAX_PROCESSES;
        if (processes[candidate].state == NOVA_PROCESS_READY ||
            processes[candidate].state == NOVA_PROCESS_RUNNING) return candidate;
    }
    return current_process;
}

nova_cpu_context_t* scheduler_tick(nova_cpu_context_t* registers)
{
    if (!registers) return registers;

    processes[current_process].context = registers;
    processes[current_process].cpu_ticks++;

    int32_t next = find_next_process();
    if (next == current_process) return registers;

    if (processes[current_process].state == NOVA_PROCESS_RUNNING) {
        processes[current_process].state = NOVA_PROCESS_READY;
    }
    current_process = next;
    processes[current_process].state = NOVA_PROCESS_RUNNING;
    return processes[current_process].context;
}

uint32_t process_count(void)
{
    uint32_t count = 0;
    for (uint32_t i = 0; i < NOVA_MAX_PROCESSES; i++) {
        if (processes[i].state == NOVA_PROCESS_READY ||
            processes[i].state == NOVA_PROCESS_RUNNING ||
            processes[i].state == NOVA_PROCESS_BLOCKED) count++;
    }
    return count;
}

const nova_process_t* process_get(uint32_t pid)
{
    for (uint32_t i = 0; i < NOVA_MAX_PROCESSES; i++) {
        if (processes[i].state != NOVA_PROCESS_UNUSED && processes[i].pid == pid) {
            return &processes[i];
        }
    }
    return 0;
}
