#ifndef EEPROM_SCORES_H
#define EEPROM_SCORES_H
#include <stdint.h>
#define MAX_SCORES 3
typedef struct __attribute__((packed)) {
    char nombre[4];
    uint32_t score;
} HighScore;
void scores_init(void);
void scores_reset(void);
void scores_cargar_top(HighScore top[MAX_SCORES]);
void scores_registrar(const char nombre[3], uint32_t nuevo_score);
#endif
