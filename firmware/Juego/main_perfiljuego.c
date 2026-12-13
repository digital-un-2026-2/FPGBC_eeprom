#include <stdio.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include <irq.h>
#include <libbase/uart.h>
#include <libbase/console.h>
#include <generated/csr.h>
#include "eeprom_perfil.h"

static void leer_linea(char *buf, int max_len) {
    int i = 0;
    while (i < max_len - 1) {
        int c = getchar();
        if (c == '\r' || c == '\n') {
            if (i == 0) continue;
            break;
        }
        if (c == '\b' || c == 127) {
            if (i > 0) {
                i--;
                printf("\b \b");
            }
            continue;
        }
        if (c >= 32 && c <= 126) {
            buf[i++] = (char)c;
            putchar(c);
        }
    }
    buf[i] = '\0';
    printf("\r\n");
}

static void mostrar_todas_las_ranuras(void) {
    printf("\r\n=== RANURAS DE GUARDADO (EEPROM ST24C04) ===\r\n");
    for (uint8_t s = 0; s < MAX_PERFIL_SLOTS; s++) {
        PerfilJugador p;
        if (!perfil_cargar(s, &p)) {
            printf("  [Ranura %u] [ERROR I2C]\r\n", s + 1);
        } else {
            printf("  [Ranura %u] Usuario: %-12s | Victorias: %lu\r\n",
                   s + 1, p.nombre, (unsigned long)p.victorias);
        }
    }
    printf("============================================\r\n");
}

static int pedir_ranura(void) {
    printf("Seleccione ranura (1, 2 o 3): ");
    int c = getchar();
    printf("%c\r\n", c);
    if (c >= '1' && c <= '3') {
        return c - '1'; // Retorna 0, 1 o 2
    }
    printf("Ranura invalida.\r\n");
    return -1;
}

int main(void) {
#ifdef CONFIG_CPU_HAS_INTERRUPT
    irq_setmask(0);
    irq_setie(1);
#endif
    uart_init();

    char nombre_input[MAX_NAME_LEN + 1];
    uint8_t slot_activo = 0;

    printf("\r\n==================================================\r\n");
    printf("   TEST 3 RANURAS DE PERFIL - EEPROM ST24C04\r\n");
    printf("==================================================\r\n");

    if (!perfil_init()) {
        printf("[ERROR] No se pudo inicializar la EEPROM.\r\n");
    } else {
        printf("[INIT] 3 Ranuras listas en 0x40..0x91 (Magic 0xB8).\r\n");
        mostrar_todas_las_ranuras();
    }

    while (1) {
        printf("\r\n[Ranura activa: %u] Menu:\r\n", slot_activo + 1);
        printf("  1. Ver las 3 ranuras guardadas\r\n");
        printf("  2. Cambiar ranura activa (1-3)\r\n");
        printf("  3. Registrar nuevo usuario en ranura activa\r\n");
        printf("  4. Sumar +1 victoria en ranura activa\r\n");
        printf("  5. Resetear ranura activa\r\n");
        printf("> ");

        int op = getchar();
        printf("%c\r\n", op);

        switch (op) {
            case '1':
                mostrar_todas_las_ranuras();
                break;
            case '2': {
                int s = pedir_ranura();
                if (s >= 0) {
                    slot_activo = (uint8_t)s;
                    printf("[OK] Ranura activa cambiada a %u.\r\n", slot_activo + 1);
                }
                break;
            }
            case '3':
                printf("Nombre para Ranura %u (max %d chars): ", slot_activo + 1, MAX_NAME_LEN);
                leer_linea(nombre_input, sizeof(nombre_input));
                if (perfil_guardar_nombre(slot_activo, nombre_input, true)) {
                    printf("[OK] Guardado en Ranura %u.\r\n", slot_activo + 1);
                    mostrar_todas_las_ranuras();
                } else {
                    printf("[ERROR] Falla al escribir.\r\n");
                }
                break;
            case '4':
                if (perfil_sumar_victoria(slot_activo)) {
                    printf("[OK] +1 victoria en Ranura %u.\r\n", slot_activo + 1);
                    mostrar_todas_las_ranuras();
                } else {
                    printf("[ERROR] Falla al actualizar.\r\n");
                }
                break;
            case '5':
                if (perfil_reset(slot_activo)) {
                    printf("[OK] Ranura %u restablecida.\r\n", slot_activo + 1);
                    mostrar_todas_las_ranuras();
                } else {
                    printf("[ERROR] Falla al resetear.\r\n");
                }
                break;
            default:
                printf("Opcion no valida.\r\n");
                break;
        }
    }
    return 0;
}
