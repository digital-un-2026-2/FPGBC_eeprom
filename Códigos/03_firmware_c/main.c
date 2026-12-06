#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <irq.h>
#include <libbase/uart.h>
#include <libbase/console.h>
#include <generated/csr.h>
#include <lib_unal/eeprom_scores.h>

static void registrar_manual(void) {
    char nom[MAX_NAME_LEN + 1];
    uint32_t pts = 0;
    int idx = 0;

    memset(nom, 0, sizeof(nom));
    printf("\nNombre del jugador (max 7 letras) y Enter: ");
    while (idx < MAX_NAME_LEN) {
        char c = getchar();
        if (c == '\r' || c == '\n') {
            if (idx > 0) break;
            continue;
        }
        if ((c == '\b' || c == 127) && idx > 0) {
            idx--;
            nom[idx] = '\0';
            printf("\b \b");
            continue;
        }
        if (c >= 32 && c <= 126) {
            if (c >= 'a' && c <= 'z') c = (char)(c - 32);
            nom[idx++] = c;
            putchar(c);
        }
    }

    printf("\nPuntaje obtenido y Enter: ");
    while (1) {
        char c = getchar();
        if (c == '\r' || c == '\n') break;
        if (c >= '0' && c <= '9') {
            putchar(c);
            pts = pts * 10u + (uint32_t)(c - '0');
        }
    }
    putchar('\n');
    scores_registrar(nom, pts);
}

static void mostrar_tabla(void) {
    HighScore top[MAX_SCORES];
    scores_cargar_top(top);

    printf("\n=== TOP 3 MEJORES PUNTAJES ===\n");
    for (int i = 0; i < MAX_SCORES; i++) {
        printf("%d. %s - %lu pts\n", i + 1, top[i].nombre, (unsigned long)top[i].score);
    }
    printf("Opciones: [n] Nuevo puntaje  [x] Resetear  [r] Leer EEPROM: ");
}

int main(void) {
#ifdef CONFIG_CPU_HAS_INTERRUPT
    irq_setmask(0);
    irq_setie(1);
#endif
    uart_init();
    scores_init();

    mostrar_tabla();
    while (1) {
        char t = getchar();
        putchar(t);
        if (t == 'r' || t == 'R') {
            mostrar_tabla();
        } else if (t == 'n' || t == 'N') {
            registrar_manual();
            mostrar_tabla();
        } else if (t == 'x' || t == 'X') {
            scores_reset();
            mostrar_tabla();
        }
    }
    return 0;
}