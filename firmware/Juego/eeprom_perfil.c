#include "eeprom_perfil.h"
#include <string.h>

#ifndef EEPROM_I2C_BASE
#define EEPROM_I2C_BASE 0x80450000UL
#endif

#define I2C_ADDR   (*(volatile uint32_t *)(EEPROM_I2C_BASE + 0x00))
#define I2C_DATA   (*(volatile uint32_t *)(EEPROM_I2C_BASE + 0x04))
#define I2C_CTRL   (*(volatile uint32_t *)(EEPROM_I2C_BASE + 0x08))
#define I2C_STATUS (*(volatile uint32_t *)(EEPROM_I2C_BASE + 0x0C))

// Zona aislada del test antiguo (0x10..0x35 usa 0xA7)
#define EEPROM_BASE_ADDR   0x40
#define EEPROM_SLOT_STRIDE 0x20
#define EEPROM_MAGIC_VAL   0xB8

#define I2C_TIMEOUT_LOOPS 2000000UL

static uint8_t slot_magic_addr(uint8_t slot) {
    return (uint8_t)(EEPROM_BASE_ADDR + (slot * EEPROM_SLOT_STRIDE));
}

static uint8_t slot_data_addr(uint8_t slot) {
    return (uint8_t)(slot_magic_addr(slot) + 1);
}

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
    I2C_CTRL = 0x01;
    if (!esperar_listo()) return false;
    if (I2C_STATUS & 0x02) return false;
    return true;
}

static bool eeprom_read_byte(uint8_t addr, uint8_t *out_data) {
    if (!esperar_listo()) return false;
    I2C_ADDR = addr;
    I2C_CTRL = 0x02;
    if (!esperar_listo()) return false;
    if (I2C_STATUS & 0x02) return false;
    *out_data = (uint8_t)(I2C_DATA & 0xFF);
    return true;
}

static bool guardar_perfil_raw(uint8_t slot, const PerfilJugador *p) {
    if (slot >= MAX_PERFIL_SLOTS) return false;
    uint8_t data_addr = slot_data_addr(slot);
    const uint8_t *bytes = (const uint8_t *)p;
    for (uint8_t i = 0; i < sizeof(PerfilJugador); i++) {
        if (!eeprom_write_byte((uint8_t)(data_addr + i), bytes[i])) {
            return false;
        }
    }
    return eeprom_write_byte(slot_magic_addr(slot), EEPROM_MAGIC_VAL);
}

bool perfil_reset(uint8_t slot) {
    if (slot >= MAX_PERFIL_SLOTS) return false;
    PerfilJugador p;
    memset(p.nombre, 0, sizeof(p.nombre));
    strcpy(p.nombre, "---");
    p.victorias = 0;
    return guardar_perfil_raw(slot, &p);
}

static bool init_slot(uint8_t slot) {
    uint8_t magic = 0;
    if (!eeprom_read_byte(slot_magic_addr(slot), &magic)) {
        return false;
    }
    if (magic != EEPROM_MAGIC_VAL) {
        return perfil_reset(slot);
    }
    return true;
}

bool perfil_init(void) {
    for (uint8_t s = 0; s < MAX_PERFIL_SLOTS; s++) {
        if (!init_slot(s)) return false;
    }
    return true;
}

bool perfil_cargar(uint8_t slot, PerfilJugador *p) {
    if (slot >= MAX_PERFIL_SLOTS || p == NULL) return false;
    if (!init_slot(slot)) return false;
    uint8_t data_addr = slot_data_addr(slot);
    uint8_t *bytes = (uint8_t *)p;
    for (uint8_t i = 0; i < sizeof(PerfilJugador); i++) {
        if (!eeprom_read_byte((uint8_t)(data_addr + i), &bytes[i])) {
            return false;
        }
    }
    p->nombre[MAX_NAME_LEN] = '\0';
    return true;
}

bool perfil_guardar_nombre(uint8_t slot, const char *nombre, bool reiniciar_victorias) {
    if (slot >= MAX_PERFIL_SLOTS || nombre == NULL) return false;
    PerfilJugador p;
    if (!perfil_cargar(slot, &p)) {
        memset(&p, 0, sizeof(p));
    }
    memset(p.nombre, 0, sizeof(p.nombre));
    for (int k = 0; k < MAX_NAME_LEN && nombre[k] != '\0'; k++) {
        p.nombre[k] = nombre[k];
    }
    if (reiniciar_victorias) {
        p.victorias = 0;
    }
    return guardar_perfil_raw(slot, &p);
}

bool perfil_sumar_victoria(uint8_t slot) {
    if (slot >= MAX_PERFIL_SLOTS) return false;
    PerfilJugador p;
    if (!perfil_cargar(slot, &p)) return false;
    p.victorias++;
    return guardar_perfil_raw(slot, &p);
}
