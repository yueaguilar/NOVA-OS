#include "desktop.h"
#include "framebuffer.h"

#define NOVA_BLUE 0xFF6D5CE7
#define PANEL_COLOR 0xE61A1B25
#define WINDOW_COLOR 0xFFF1F3F8
#define WINDOW_BORDER 0xFFCBD5E1
#define TEXT_DARK 0xFF1E293B
#define ACCENT 0xFF7C3AED

static void draw_window(int x, int y, int width, int height,
                        const char* title)
{
    framebuffer_fill_rect(x, y, width, height, WINDOW_BORDER);
    framebuffer_fill_rect(x + 2, y + 2, width - 4, height - 4, WINDOW_COLOR);
    framebuffer_fill_rect(x + 2, y + 2, width - 4, 28, PANEL_COLOR);

    for (int i = 0; i < 3; i++) {
        framebuffer_fill_rect(x + 12 + i * 14, y + 10, 8, 8,
                              i == 0 ? 0xFFFF5F57 :
                              i == 1 ? 0xFFFFBD2E : 0xFF28C840);
    }

    (void)title;
}

static void draw_icon(int x, int y, uint32_t color)
{
    framebuffer_fill_rect(x, y, 48, 48, 0xFFCBD5E1);
    framebuffer_fill_rect(x + 3, y + 3, 42, 42, color);
    framebuffer_fill_rect(x + 12, y + 12, 24, 24, 0x33FFFFFF);
}

void desktop_draw(void)
{
    if (!framebuffer_available()) return;

    uint32_t width = framebuffer_width();
    uint32_t height = framebuffer_height();

    framebuffer_clear(NOVA_BLUE);

    /* Barra superior. */
    framebuffer_fill_rect(0, 0, (int)width, 32, PANEL_COLOR);
    framebuffer_fill_rect(0, 31, (int)width, 1, 0xFF303246);

    /* Ventana de bienvenida. */
    int window_width = (int)width > 760 ? 600 : (int)width - 40;
    if (window_width < 300) window_width = (int)width;
    int window_height = (int)height > 520 ? 360 : (int)height - 100;
    int window_x = ((int)width - window_width) / 2;
    int window_y = 72;
    draw_window(window_x, window_y, window_width, window_height, "NOVA Desktop");

    /* Dock inferior. */
    int dock_width = 320;
    int dock_x = ((int)width - dock_width) / 2;
    int dock_y = (int)height - 82;
    framebuffer_fill_rect(dock_x, dock_y, dock_width, 64, 0xB8212333);

    draw_icon(dock_x + 18, dock_y + 8, ACCENT);
    draw_icon(dock_x + 78, dock_y + 8, 0xFF14B8A6);
    draw_icon(dock_x + 138, dock_y + 8, 0xFF2563EB);
    draw_icon(dock_x + 198, dock_y + 8, 0xFFF97316);
    draw_icon(dock_x + 258, dock_y + 8, 0xFF64748B);

    (void)TEXT_DARK;
}
