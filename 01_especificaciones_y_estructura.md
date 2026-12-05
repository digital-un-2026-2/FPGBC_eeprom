# 1. Especificaciones de la Memoria ST24C04, Conexiones Físicas y Estructura

## 1.1 Especificaciones Técnicas del Circuito Integrado ST24C04
<!-- TODO (Compañero C): Documentar aquí capacidad (4 Kbit / 512 bytes en 2 bloques de 256 bytes), byte de control (0xA0/0xA1 y 0xA2/0xA3), protección de escritura (PRE) y tiempos máximos según Docs/ST24C04.pdf -->

---

## 1.2 Conexiones Físicas (`GW2AR-LV18EQ144` ↔ `ST24C04`)

### Pines de la FPGA (`GW2AR-LV18EQ144`)

| Pin FPGA | Nombre | Función | Estándar I/O | Conectado a |
|:---:|---|---|---|---|
| 17 | `GND` | Tierra común | — | EEPROM pines 1, 2, 3 y 4 |
| 23 | `IOL32A` | I/O bidireccional (open-drain / tri-estado) | `LVCMOS33` | EEPROM pin 5 (`SDA`) |
| 24 | `IOL32B` | Salida de reloj maestro I²C | `LVCMOS33` | EEPROM pin 6 (`SCL`) |
| 31 | `VCCIO4` | Alimentación banco 4 (3.3 V) | — | EEPROM pin 8 (`VCC`) y resistencias pull-up |
| 28 | `IOR36A` | UART TX (consola del SoC) | `LVCMOS33` | FT232RL `RXD` |

### Pines de la Memoria EEPROM (`ST24C04`)

| Pin | Nombre | Conexión | Función |
|:---:|---|---|---|
| 1 | `PRE` | `GND` | Sin protección de escritura por hardware |
| 2 | `E1` | `GND` | Bit de dirección de dispositivo = `0` |
| 3 | `E2` | `GND` | Bit de dirección de dispositivo = `0` |
| 4 | `VSS` | `GND` | Tierra |
| 5 | `SDA` | FPGA pin 23 | Datos seriales I²C (open-drain + pull-up a 3.3 V) |
| 6 | `SCL` | FPGA pin 24 | Reloj serial I²C (+ pull-up a 3.3 V) |
| 7 | `MODE` | Sin conexión (`VIH` interno) | `VIH` = Multibyte Write (4 B), `VIL` = Page Write (8 B) |
| 8 | `VCC` | 3.3 V | Alimentación (rango 3.0 V – 5.5 V en ST24C04) |

![Esquemático EEPROM - FPGA](Imagenes/EsquematicoEEPROM.png)

*Figura 1. Conexión física entre la EEPROM ST24C04 y la FPGA GW2AR-18.*

---

## 1.3 Estructura de Directorios del Módulo
<!-- TODO (Compañero C): Agregar aquí el árbol de directorios con las rutas exactas de los archivos en el repositorio (soc/i2c/, soc/i2c_litex.py, firmware/lib_unal/, firmware/test/eeprom/ y test/env/min_soc/) y una descripción breve de cada uno -->