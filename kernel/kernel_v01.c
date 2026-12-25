#include <stdint.h>

#define VGA ((volatile uint16_t*)0xB8000)
#define WIDTH 80
#define HEIGHT 25

static void clear_screen(void)
{
    for (int i = 0; i < WIDTH * HEIGHT; i++)
        VGA[i] = 0x0F20;
}

static void print(const char* text, int row)
{
    int col = 0;

    while (*text && col < WIDTH) {
        VGA[row * WIDTH + col] =
            0x0F00 | (uint8_t)*text;
        text++;
        col++;
    }
}

void kernel_main(void)
{
    clear_screen();

    print("NOVA OS", 3);
    print("Sistema operativo iniciado correctamente.", 5);
    print("Kernel propio - Version 0.1", 7);
    print("Arquitectura: x86 de 32 bits", 9);
    print("Bienvenido a NOVA OS.", 13);

    while (1)
        __asm__ volatile ("hlt");
}
