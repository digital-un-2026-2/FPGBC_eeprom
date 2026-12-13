#include "eeprom_scores.h"
#include <string.h>

#define I2C_ADDR   (*(volatile uint32_t *)0x80450000)
#define I2C_DATA   (*(volatile uint32_t *)0x80450004)
#define I2C_CTRL   (*(volatile uint32_t *)0x80450008)
#define I2C_STATUS (*(volatile uint32_t *)0x8045000C)

#define EEPROM_MAGIC_ADDR 0x10
#define EEPROM_DATA_ADDR  0x11
#define EEPROM_MAGIC_VAL  0xA7

static void eeprom_write_byte(uint8_t addr, uint8_t data) {
    while (I2C_STATUS & 0x01);
    I2C_ADDR = addr; I2C_DATA = data; I2C_CTRL = 0x01;
    while (I2C_STATUS & 0x01);
}

static uint8_t eeprom_read_byte(uint8_t addr) {
    while (I2C_STATUS & 0x01);
    I2C_ADDR = addr; I2C_CTRL = 0x02;
    while (I2C_STATUS & 0x01);
    return (uint8_t)(I2C_DATA & 0xFF);
}

static void guardar_tabla(const HighScore top[MAX_SCORES]) {
    const uint8_t *p = (const uint8_t *)top;
    for (uint8_t i = 0; i < sizeof(HighScore) * MAX_SCORES; i++)
        eeprom_write_byte((uint8_t)(EEPROM_DATA_ADDR + i), p[i]);
    eeprom_write_byte(EEPROM_MAGIC_ADDR, EEPROM_MAGIC_VAL);
}

void scores_reset(void) {
    HighScore v[MAX_SCORES];
    for (int i = 0; i < MAX_SCORES; i++) {
        memset(v[i].nombre, 0, sizeof(v[i].nombre));
        strcpy(v[i].nombre, "---");
        v[i].score = 0;
    }
    guardar_tabla(v);
}

void scores_init(void) {
    if (eeprom_read_byte(EEPROM_MAGIC_ADDR) != EEPROM_MAGIC_VAL)
        scores_reset();
}

void scores_cargar_top(HighScore top[MAX_SCORES]) {
    scores_init();
    uint8_t *p = (uint8_t *)top;
    for (uint8_t i = 0; i < sizeof(HighScore) * MAX_SCORES; i++)
        p[i] = eeprom_read_byte((uint8_t)(EEPROM_DATA_ADDR + i));
    for (int j = 0; j < MAX_SCORES; j++)
        top[j].nombre[MAX_NAME_LEN] = '\0';
}

void scores_registrar(const char *nombre, uint32_t nuevo_score) {
    HighScore top[MAX_SCORES];
    scores_cargar_top(top);
    for (int i = 0; i < MAX_SCORES; i++) {
        if (nuevo_score > top[i].score) {
            for (int j = MAX_SCORES - 1; j > i; j--) top[j] = top[j - 1];
            memset(top[i].nombre, 0, sizeof(top[i].nombre));
            for (int k = 0; k < MAX_NAME_LEN && nombre[k] != '\0'; k++) {
                top[i].nombre[k] = nombre[k];
            }
            top[i].score = nuevo_score;
            guardar_tabla(top);
            break;
        }
    }
}
