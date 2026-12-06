#include "eeprom_scores.h"
#include <stddef.h>
#define I2C_ADDR   (*(volatile uint32_t *)0x00450000)
#define I2C_DATA   (*(volatile uint32_t *)0x00450004)
#define I2C_CTRL   (*(volatile uint32_t *)0x00450008)
#define I2C_STATUS (*(volatile uint32_t *)0x0045000C)

void *memcpy(void *dst, const void *src, size_t n) {
    uint8_t *d = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;
    while (n--) *d++ = *s++;
    return dst;
}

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
        eeprom_write_byte((uint8_t)(0x11 + i), p[i]);
    eeprom_write_byte(0x10, 0xA5);
}
void scores_reset(void) {
    HighScore v[MAX_SCORES];
    for (int i = 0; i < MAX_SCORES; i++) {
        v[i].nombre[0] = '-'; v[i].nombre[1] = '-';
        v[i].nombre[2] = '-'; v[i].nombre[3] = '\0';
        v[i].score = 0;
    }
    guardar_tabla(v);
}
void scores_init(void) {
    if (eeprom_read_byte(0x10) != 0xA5) scores_reset();
}
void scores_cargar_top(HighScore top[MAX_SCORES]) {
    scores_init();
    uint8_t *p = (uint8_t *)top;
    for (uint8_t i = 0; i < sizeof(HighScore) * MAX_SCORES; i++)
        p[i] = eeprom_read_byte((uint8_t)(0x11 + i));
    for (int j = 0; j < MAX_SCORES; j++) top[j].nombre[3] = '\0';
}
void scores_registrar(const char nombre[3], uint32_t nuevo_score) {
    HighScore top[MAX_SCORES];
    scores_cargar_top(top);
    for (int i = 0; i < MAX_SCORES; i++) {
        if (nuevo_score > top[i].score) {
            for (int j = MAX_SCORES - 1; j > i; j--) top[j] = top[j - 1];
            top[i].nombre[0] = nombre[0]; top[i].nombre[1] = nombre[1];
            top[i].nombre[2] = nombre[2]; top[i].nombre[3] = '\0';
            top[i].score = nuevo_score;
            guardar_tabla(top);
            break;
        }
    }
}
