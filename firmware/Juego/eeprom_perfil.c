#include "eeprom_perfil.h"
#include <string.h>

#ifndef EEPROM_I2C_BASE
#define EEPROM_I2C_BASE 0x80450000UL
#endif

#define I2C_ADDR   (*(volatile uint32_t *)(EEPROM_I2C_BASE + 0x00))
#define I2C_DATA   (*(volatile uint32_t *)(EEPROM_I2C_BASE + 0x04))
#define I2C_CTRL   (*(volatile uint32_t *)(EEPROM_I2C_BASE + 0x08))
#define I2C_STATUS (*(volatile uint32_t *)(EEPROM_I2C_BASE + 0x0C))

#define EEPROM_MAGIC_ADDR 0x10
#define EEPROM_DATA_ADDR  0x11
#define EEPROM_MAGIC_VAL  0xA7

#define I2C_TIMEOUT_LOOPS 2000000UL // ~50 ms @ 40 MHz (margen sobrado frente a t_WR=10ms)

static bool esperar_listo(void) {
    uint32_t timeout = I2C_TIMEOUT_LOOPS;
    while (I2C_STATUS & 0x01) {
        if (--timeout == 0) return false;
    }
    return true;
}

static bool eeprom_write_byte(uint8_t addr, uint8_t data) {
    if (!esperar_listo()) return false;
    I2C_ADDR = addr;
    I2C_DATA = data;
    I2C_CTRL = 0x01; // Bit 0: start_write
    if (!esperar_listo()) return false;
    if (I2C_STATUS & 0x02) return false; // Bit 1: ack_error (NACK)
    return true;
}

static bool eeprom_read_byte(uint8_t addr, uint8_t *out_data) {
    if (!esperar_listo()) return false;
    I2C_ADDR = addr;
    I2C_CTRL = 0x02; // Bit 1: start_read
    if (!esperar_listo()) return false;
    if (I2C_STATUS & 0x02) return false; // Bit 1: ack_error (NACK)
    *out_data = (uint8_t)(I2C_DATA & 0xFF);
    return true;
}

static bool guardar_perfil_raw(const PerfilJugador *p) {
    const uint8_t *bytes = (const uint8_t *)p;
    for (uint8_t i = 0; i < sizeof(PerfilJugador); i++) {
        if (!eeprom_write_byte((uint8_t)(EEPROM_DATA_ADDR + i), bytes[i])) {
            return false;
        }
    }
    return eeprom_write_byte(EEPROM_MAGIC_ADDR, EEPROM_MAGIC_VAL);
}

bool perfil_reset(void) {
    PerfilJugador p;
    memset(p.nombre, 0, sizeof(p.nombre));
    strcpy(p.nombre, "---");
    p.victorias = 0;
    return guardar_perfil_raw(&p);
}

bool perfil_init(void) {
    uint8_t magic = 0;
    if (!eeprom_read_byte(EEPROM_MAGIC_ADDR, &magic)) {
        return false; // Error de comunicación I2C
    }
    if (magic != EEPROM_MAGIC_VAL) {
        return perfil_reset();
    }
    return true;
}

bool perfil_cargar(PerfilJugador *p) {
    if (!perfil_init()) return false;
    uint8_t *bytes = (uint8_t *)p;
    for (uint8_t i = 0; i < sizeof(PerfilJugador); i++) {
        if (!eeprom_read_byte((uint8_t)(EEPROM_DATA_ADDR + i), &bytes[i])) {
            return false;
        }
    }
    p->nombre[MAX_NAME_LEN] = '\0'; // Seguridad ante memoria corrupta
    return true;
}

bool perfil_guardar_nombre(const char *nombre, bool reiniciar_victorias) {
    PerfilJugador p;
    if (!perfil_cargar(&p)) {
        memset(&p, 0, sizeof(p));
    }
    memset(p.nombre, 0, sizeof(p.nombre));
    for (int k = 0; k < MAX_NAME_LEN && nombre[k] != '\0'; k++) {
        p.nombre[k] = nombre[k];
    }
    if (reiniciar_victorias) {
        p.victorias = 0;
    }
    return guardar_perfil_raw(&p);
}

bool perfil_sumar_victoria(void) {
    PerfilJugador p;
    if (!perfil_cargar(&p)) return false;
    p.victorias++;
    return guardar_perfil_raw(&p);
}