#include "framebuffer.h"

#define MULTIBOOT_INFO_FLAG_FRAMEBUFFER (1u << 12)

typedef struct {
    uint32_t flags;
    uint32_t reserved_before_framebuffer[21];
    uint64_t framebuffer_addr;
    uint32_t framebuffer_pitch;
    uint32_t framebuffer_width;
    uint32_t framebuffer_height;
    uint8_t framebuffer_bpp;
    uint8_t framebuffer_type;
} __attribute__((packed)) multiboot_framebuffer_info_t;

static volatile uint32_t* framebuffer;
static uint32_t screen_width;
static uint32_t screen_height;
static uint32_t pitch_bytes;
static uint8_t bits_per_pixel;

void framebuffer_init(uint32_t multiboot_info_address)
{
    multiboot_framebuffer_info_t* info =
        (multiboot_framebuffer_info_t*)multiboot_info_address;

    if ((info->flags & MULTIBOOT_INFO_FLAG_FRAMEBUFFER) == 0) {
        framebuffer = 0;
        screen_width = 0;
        screen_height = 0;
        return;
    }

    framebuffer = (volatile uint32_t*)(uint32_t)info->framebuffer_addr;
    screen_width = info->framebuffer_width;
    screen_height = info->framebuffer_height;
    pitch_bytes = info->framebuffer_pitch;
    bits_per_pixel = info->framebuffer_bpp;
}

void framebuffer_clear(uint32_t color)
{
    if (!framebuffer || screen_width == 0) return;

    if (bits_per_pixel == 32) {
        uint32_t pixels_per_row = pitch_bytes / 4u;
        for (uint32_t y = 0; y < screen_height; y++) {
            for (uint32_t x = 0; x < screen_width; x++) {
                framebuffer[y * pixels_per_row + x] = color;
            }
        }
    }
}

void framebuffer_draw_pixel(int x, int y, uint32_t color)
{
    if (!framebuffer || x < 0 || y < 0) return;

    uint32_t ux = (uint32_t)x;
    uint32_t uy = (uint32_t)y;
    if (ux >= screen_width || uy >= screen_height) return;

    if (bits_per_pixel == 32) {
        uint32_t pixels_per_row = pitch_bytes / 4u;
        framebuffer[uy * pixels_per_row + ux] = color;
    }
}

void framebuffer_fill_rect(int x, int y, int width, int height, uint32_t color)
{
    for (int py = y; py < y + height; py++) {
        for (int px = x; px < x + width; px++) {
            framebuffer_draw_pixel(px, py, color);
        }
    }
}

uint32_t framebuffer_width(void)
{
    return screen_width;
}

uint32_t framebuffer_height(void)
{
    return screen_height;
}

int framebuffer_available(void)
{
    return framebuffer != 0;
}
