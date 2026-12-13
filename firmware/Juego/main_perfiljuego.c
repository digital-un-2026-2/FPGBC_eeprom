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

static void mostrar_perfil(void) {
    PerfilJugador p;
    if (!perfil_cargar(&p)) {
        printf("[ERROR] Falla de comunicacion I2C (NACK o Timeout).\r\n");
        return;
    }
    printf("\r\n--- PERFIL ACTUAL EN EEPROM ---\r\n");
    printf("  Usuario   : %s\r\n", p.nombre);
    printf("  Victorias : %lu\r\n", (unsigned long)p.victorias);
    printf("-------------------------------\r\n");
}

int main(void) {
#ifdef CONFIG_CPU_HAS_INTERRUPT
    irq_setmask(0);
    irq_setie(1);
#endif
    uart_init();

    char nombre_input[MAX_NAME_LEN + 1];
    printf("\r\n==================================================\r\n");
    printf("   TEST DE PERFIL DE JUGADOR - EEPROM ST24C04\r\n");
    printf("==================================================\r\n");

    if (!perfil_init()) {
        printf("[ERROR] No se pudo inicializar la EEPROM.\r\n");
    } else {
        printf("[INIT] Memoria EEPROM lista (Magic Byte 0xA7 OK).\r\n");
        mostrar_perfil();
    }

    while (1) {
        printf("\r\nMenu:\r\n");
        printf("  1. Ver perfil guardado\r\n");
        printf("  2. Registrar nuevo usuario (reinicia victorias a 0)\r\n");
        printf("  3. Sumar +1 victoria\r\n");
        printf("  4. Resetear perfil de fabrica\r\n");
        printf("> ");

        int op = getchar();
        printf("%c\r\n", op);

        switch (op) {
            case '1':
                mostrar_perfil();
                break;
            case '2':
                printf("Ingrese nombre de usuario (max %d chars): ", MAX_NAME_LEN);
                leer_linea(nombre_input, sizeof(nombre_input));
                if (perfil_guardar_nombre(nombre_input, true)) {
                    printf("[OK] Usuario guardado.\r\n");
                    mostrar_perfil();
                } else {
                    printf("[ERROR] No se pudo escribir.\r\n");
                }
                break;
            case '3':
                if (perfil_sumar_victoria()) {
                    printf("[OK] Victoria registrada.\r\n");
                    mostrar_perfil();
                } else {
                    printf("[ERROR] Falla al actualizar.\r\n");
                }
                break;
            case '4':
                if (perfil_reset()) {
                    printf("[OK] Perfil restablecido.\r\n");
                    mostrar_perfil();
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
