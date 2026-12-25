#ifndef NOVA_FRAMEBUFFER_H
#define NOVA_FRAMEBUFFER_H

#include <stdint.h>

void framebuffer_init(uint32_t multiboot_info_address);
void framebuffer_clear(uint32_t color);
void framebuffer_fill_rect(int x, int y, int width, int height, uint32_t color);
void framebuffer_draw_pixel(int x, int y, uint32_t color);
uint32_t framebuffer_width(void);
uint32_t framebuffer_height(void);
int framebuffer_available(void);

#endif
