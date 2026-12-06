#include <stdint.h>
#include "eeprom_scores.h"
#define UART_DATA     (*(volatile uint32_t *)0x00400008)
#define UART_CTRL     (*(volatile uint32_t *)0x00400010)
#define UART_RX_AVAIL (1u << 8)
#define UART_TX_BUSY  (1u << 9)
#define LED_BIT       (1u << 2)
static uint32_t led = 0;

static void putc_uart(char c) {
    while (UART_CTRL & UART_TX_BUSY);
    UART_DATA = (uint8_t)c; UART_CTRL = led | 0x01;
    for (volatile int i = 0; i < 20; i++);
    UART_CTRL = led;
    while (UART_CTRL & UART_TX_BUSY);
}
static void puts_uart(const char *s) {
    while (*s) { if (*s == '\n') putc_uart('\r'); putc_uart(*s++); }
}
static void putdec_uart(uint32_t val) {
    char buf[12]; int i = 0;
    if (val == 0) { putc_uart('0'); return; }
    while (val > 0 && i < 11) { buf[i++] = (char)('0' + (val % 10)); val /= 10; }
    while (i > 0) putc_uart(buf[--i]);
}
static char getc_uart(void) {
    while (!(UART_CTRL & UART_RX_AVAIL));
    char c = (char)(UART_DATA & 0xFF);
    UART_CTRL = led | 0x02;
    for (volatile int i = 0; i < 20; i++);
    UART_CTRL = led;
    return c;
}
static void registrar_manual(void) {
    char nom[3];
    uint32_t pts = 0;
    puts_uart("\nEscribe 3 letras (ej. JZC): ");
    for (int i = 0; i < 3; i++) {
        char c = getc_uart();
        if (c >= 'a' && c <= 'z') c = (char)(c - 32);
        nom[i] = c;
        putc_uart(c);
    }
    puts_uart("\nEscribe el puntaje y presiona Enter: ");
    while (1) {
        char c = getc_uart();
        if (c == '\r' || c == '\n') break;
        if (c >= '0' && c <= '9') {
            putc_uart(c);
            pts = pts * 10u + (uint32_t)(c - '0');
        }
    }
    scores_registrar(nom, pts);
}
static void mostrar_tabla(void) {
    HighScore top[MAX_SCORES];
    scores_cargar_top(top);
    puts_uart("\n=== TOP 3 HIGH SCORES (EEPROM) ===\n");
    for (int i = 0; i < MAX_SCORES; i++) {
        putc_uart((char)('1' + i)); puts_uart(". ");
        puts_uart(top[i].nombre); puts_uart(" - ");
        putdec_uart(top[i].score); puts_uart(" pts\n");
    }
    puts_uart("[1] JZC(150) [2] ANA(320) [3] CPU(80) [n] Manual [x] Reset [r] Leer: ");
}
int main(void) {
    for (volatile uint32_t d = 0; d < 400000; d++);
    mostrar_tabla();
    while (1) {
        char t = getc_uart();
        led ^= LED_BIT; UART_CTRL = led;
        if (t == 'r' || t == 'R') mostrar_tabla();
        else if (t == '1') { scores_registrar("JZC", 150); mostrar_tabla(); }
        else if (t == '2') { scores_registrar("ANA", 320); mostrar_tabla(); }
        else if (t == '3') { scores_registrar("CPU", 80);  mostrar_tabla(); }
        else if (t == 'n' || t == 'N') { registrar_manual(); mostrar_tabla(); }
        else if (t == 'x' || t == 'X') { scores_reset(); mostrar_tabla(); }
    }
}
