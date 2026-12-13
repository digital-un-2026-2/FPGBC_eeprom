#ifndef EEPROM_PERFIL_H
#define EEPROM_PERFIL_H

#include <stdint.h>
#include <stdbool.h>

#define MAX_NAME_LEN 12

typedef struct __attribute__((packed)) {
    char     nombre[MAX_NAME_LEN + 1]; // 12 caracteres + '\0' (13 bytes)
    uint32_t victorias;                // Contador de partidas ganadas (4 bytes)
} PerfilJugador;

// Inicializa la memoria si es la primera vez que se usa (Magic Byte 0xA7)
bool perfil_init(void);

// Borra el perfil actual y deja el usuario por defecto ("---", 0 victorias)
bool perfil_reset(void);

// Carga el perfil guardado en la EEPROM hacia la estructura 'p'
bool perfil_cargar(PerfilJugador *p);

// Guarda un nuevo nombre de usuario (usado desde el teclado virtual)
bool perfil_guardar_nombre(const char *nombre, bool reiniciar_victorias);

// Incrementa en +1 las victorias del usuario actual y guarda en EEPROM
bool perfil_sumar_victoria(void);

#endif