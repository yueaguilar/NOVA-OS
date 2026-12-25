#include "compositor.h"
#include "framebuffer.h"

#define WINDOW_TITLE_SIZE 48

typedef struct {
    int x;
    int y;
    int width;
    int height;
    uint8_t active;
    char title[WINDOW_TITLE_SIZE];
} nova_window_t;

static nova_window_t windows[NOVA_MAX_WINDOWS];

static void copy_title(char* destination, const char* source)
{
    uint32_t i = 0;
    while (i + 1 < WINDOW_TITLE_SIZE && source[i]) {
        destination[i] = source[i];
        i++;
    }
    destination[i] = '\0';
}

void compositor_init(void)
{
    for (uint32_t i = 0; i < NOVA_MAX_WINDOWS; i++) {
        windows[i].active = 0;
        windows[i].title[0] = '\0';
    }
}

uint32_t compositor_create_window(int x, int y, int width, int height,
                                  const char* title)
{
    for (uint32_t i = 0; i < NOVA_MAX_WINDOWS; i++) {
        if (!windows[i].active) {
            windows[i].x = x;
            windows[i].y = y;
            windows[i].width = width;
            windows[i].height = height;
            windows[i].active = 1;
            copy_title(windows[i].title, title);
            return i + 1;
        }
    }

    return 0;
}

void compositor_destroy_window(uint32_t window_id)
{
    if (window_id == 0 || window_id > NOVA_MAX_WINDOWS) return;
    windows[window_id - 1].active = 0;
}

void compositor_move_window(uint32_t window_id, int x, int y)
{
    if (window_id == 0 || window_id > NOVA_MAX_WINDOWS) return;
    nova_window_t* window = &windows[window_id - 1];

    if (window->active) {
        window->x = x;
        window->y = y;
    }
}

void compositor_render(void)
{
    for (uint32_t i = 0; i < NOVA_MAX_WINDOWS; i++) {
        nova_window_t* window = &windows[i];
        if (!window->active) continue;

        framebuffer_fill_rect(window->x, window->y,
                              window->width, window->height,
                              0xFFCBD5E1);
        framebuffer_fill_rect(window->x + 2, window->y + 2,
                              window->width - 4, window->height - 4,
                              0xFFF1F3F8);
        framebuffer_fill_rect(window->x + 2, window->y + 2,
                              window->width - 4, 28,
                              0xE61A1B25);

        framebuffer_fill_rect(window->x + 12, window->y + 10, 8, 8, 0xFFFF5F57);
        framebuffer_fill_rect(window->x + 26, window->y + 10, 8, 8, 0xFFFFBD2E);
        framebuffer_fill_rect(window->x + 40, window->y + 10, 8, 8, 0xFF28C840);

        (void)window->title;
    }
}
