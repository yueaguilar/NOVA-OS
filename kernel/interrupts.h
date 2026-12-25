#ifndef NOVA_INTERRUPTS_H
#define NOVA_INTERRUPTS_H

#include <stdint.h>

void interrupts_init(void);
uint32_t timer_get_ticks(void);
void keyboard_init(void);
char keyboard_read_char(void);

#endif
