#ifndef EEPROM_PERFIL_H
#define EEPROM_PERFIL_H

#include <stdint.h>
#include <stdbool.h>

#define MAX_NAME_LEN     12
#define MAX_PERFIL_SLOTS 3

typedef struct __attribute__((packed)) {
    char     nombre[MAX_NAME_LEN + 1]; // 12 caracteres + '\0' (13 bytes)
    uint32_t victorias;                // Contador de partidas ganadas (4 bytes)
} PerfilJugador;

// Inicializa las 3 ranuras si aún no tienen la firma 0xB8
bool perfil_init(void);

// Borra una ranura específica (0, 1 o 2) y deja ("---", 0 victorias)
bool perfil_reset(uint8_t slot);

// Carga el perfil de la ranura indicada (0, 1 o 2) hacia 'p'
bool perfil_cargar(uint8_t slot, PerfilJugador *p);

// Guarda un nuevo nombre en la ranura indicada
bool perfil_guardar_nombre(uint8_t slot, const char *nombre, bool reiniciar_victorias);

// Incrementa en +1 las victorias de la ranura indicada
bool perfil_sumar_victoria(uint8_t slot);

#endif
