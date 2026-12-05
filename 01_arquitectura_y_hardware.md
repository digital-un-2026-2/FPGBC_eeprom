# 1. Arquitectura, Hardware RTL e Integración SoC

## 1.1 Diagrama de Bloques General del Sistema

<!-- Aquí irá el diagrama Mermaid: CPU FemtoRV32 <-> Bus Wishbone (0x80450000) <-> Wrapper LiteX <-> Controlador I2C <-> ST24C04 -->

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

