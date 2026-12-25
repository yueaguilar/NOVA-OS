#ifndef NOVA_COMPOSITOR_H
#define NOVA_COMPOSITOR_H

#include <stdint.h>

#define NOVA_MAX_WINDOWS 16

void compositor_init(void);
uint32_t compositor_create_window(int x, int y, int width, int height,
                                  const char* title);
void compositor_destroy_window(uint32_t window_id);
void compositor_move_window(uint32_t window_id, int x, int y);
void compositor_render(void);

#endif
