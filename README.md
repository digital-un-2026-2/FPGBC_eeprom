Integrantes:
- Juliana Zúñiga Cruz
- Diego Carvajal
- Juan Fernando Muelas
- David Martinez

# Subsistema de Almacenamiento No Volátil — EEPROM ST24C04 (I²C)

Implementación del controlador maestro **I²C** integrado al SoC LiteX y de los drivers en C para la persistencia de datos sobre la memoria no volátil EEPROM **ST24C04** (512 bytes), soportando tanto el registro histórico de puntajes (Top 3) como la gestión de perfiles de jugador en **3 ranuras de guardado** para el juego Pong.

---

## 1. Índice de Documentación

La documentación técnica del subsistema está dividida de forma modular en los siguientes documentos:

* **[1. Especificaciones de la Memoria ST24C04 y Conexiones Físicas](https://www.google.com/search?q=01_especificaciones.md):** Documenta las características técnicas del chip ST24C04, la organización interna de memoria, las conexiones físicas con la FPGA (`GW2AR-LV18EQ144`) y el esquemático eléctrico.
* **[2. Hardware RTL en Verilog](https://www.google.com/search?q=02_hardware_rtl_verilog.md):** Describe el diseño interno del controlador maestro I²C (`rtl/perip_i2c.v`), el funcionamiento de su máquina de estados finitos (FSM), la generación de las señales `SCL`/`SDA` (*open-drain*) y el mapa de registros MMIO en la dirección base `0x80450000`.
* **[3. Integración en el SoC LiteX](https://www.google.com/search?q=03_integracion_soc_litex.md):** Detalla el wrapper en Migen/LiteX (`gateware/i2c_litex.py`), la asignación de pines físicos de la FPGA (`FPGBC_unal_platform.py`) y la instanciación del periférico dentro del bus Wishbone del procesador `FemtoRV32` (`FPGBC_unal_target.py`).
* **[4. Driver de Software y Aplicación en C](https://www.google.com/search?q=04_driver_y_aplicacion_c.md):** Explica la arquitectura de los drivers en C (`eeprom_scores` y `eeprom_perfil`), el uso de *Magic Bytes* (`0xA7` y `0xB8`), las primitivas de lectura/escritura por *polling* con control de *timeout*, la distribución aislada de memoria y la lógica de los menús interactivos.
* **[5. Compilación, Despliegue y Pruebas Experimentales](https://www.google.com/search?q=05_compilacion_despliegue_y_pruebas.md):** Documenta el proceso de compilación y enlazado (`Makefile` y `linker.ld`), los comandos paso a paso para generar y cargar el *bitstream* (JTAG) y el *firmware* (UART) en la FPGA, y las evidencias de validación en hardware real.

---

## 2. Arquitectura General

![Arquitectura EEPROM](Imagenes/Diagrama_eeprom.png)

*Figura 1. Arquitectura por capas del subsistema, desde la aplicación en C hasta la memoria física.*

---

## 3. Estructura del Proyecto

El trabajo está repartido en **dos repositorios** acoplados mediante un **submódulo de Git**: el SoC principal (plataforma FPGA, firmware y juego) y este repositorio (hardware del periférico I²C, drivers de referencia y documentación).

```mermaid
flowchart LR
    subgraph SOC["FPGBC_digital_UN (SoC principal)"]
        T["soc/FPGBC_unal_target.py"]
        DRV["firmware/lib_unal/eeprom_scores.*"]
        TEST1["firmware/test/eeprom/main.c"]
        TEST2["firmware/test/eeprom_perfil/"]
        GAME["firmware/FPGBC_juego/"]
    end

    subgraph SUB["FPGBC_eeprom (submódulo en soc/FPGBC_eeprom)"]
        GW["gateware/i2c_litex.py + rtl/perip_i2c.v"]
        REF["firmware/ + firmware/Juego/"]
        DOC["Documentación y guías (01 a 05 .md)"]
    end

    T -->|"Instancia periférico (0x80450000)"| GW
    GAME -->|"API 3 ranuras"| TEST2
    TEST2 -->|"MMIO Wishbone"| GW
    TEST1 -->|"API Top 3"| DRV
    DRV -->|"MMIO Wishbone"| GW

```

### 3.1 Este repositorio (`FPGBC_eeprom`)

```text
FPGBC_eeprom/
├── README.md                                   # Índice general, arquitectura y estado
├── 01_especificaciones.md                      # Chip ST24C04 y conexiones físicas
├── 02_hardware_rtl_verilog.md                  # Controlador I²C en Verilog
├── 03_integracion_soc_litex.md                 # Integración en el SoC LiteX
├── 04_driver_y_aplicacion_c.md                 # Drivers y aplicaciones en C
├── 05_compilacion_despliegue_y_pruebas.md      # Compilación, despliegue y validación
├── rtl/
│   └── perip_i2c.v                             # Controlador maestro I²C en Verilog (FSM)
├── gateware/
│   ├── __init__.py                             # Paquete Python del gateware
│   └── i2c_litex.py                            # Wrapper LiteX/Migen y bus Wishbone
├── firmware/                                   # Drivers de referencia y aplicaciones UART
│   ├── Juego/                                  # Driver definitivo para Pong (3 ranuras)
│   │   ├── eeprom_perfil.h                     # API de 3 ranuras (MAX_PERFIL_SLOTS = 3)
│   │   ├── eeprom_perfil.c                     # Implementación en 0x40..0x91 (Magic 0xB8)
│   │   └── main_perfiljuego.c                  # Menú interactivo de validación
│   ├── eeprom_scores.c                         # Driver inicial de puntajes (Magic 0xA7)
│   ├── eeprom_scores.h                         # Definición de HighScore y prototipos
│   ├── main.c                                  # Aplicación interactiva Top 3 puntajes
│   ├── Makefile                                # Compilación cruzada RISC-V
│   └── linker.ld                               # Script de enlazado en RAM del SoC
├── test/                                       # Pruebas físicas aisladas en placa (sin CPU)
│   ├── top_eeprom_test.v
│   ├── start_prueba.S
│   ├── test.cst
│   ├── linker.ld
│   └── Makefile_prueba_aislada
├── Docs/                                       # Hojas de datos y manuales de referencia
│   ├── ST24C04.pdf
│   ├── GowinFPGAProducts.pdf
│   └── PinoutUserGuide.pdf
└── Imagenes/                                   # Diagramas, esquemático y fotos del montaje
    ├── Diagrama_eeprom.png
    ├── EsquematicoEEPROM.png
    ├── Memoria eeprom_placa.jpeg
    └── Montaje físico.jpeg

```

### 3.2 Repositorio principal del SoC (`FPGBC_digital_UN`)

```text
FPGBC_digital_UN/
├── .gitmodules                   # Registro del submódulo soc/FPGBC_eeprom
├── soc/
│   ├── FPGBC_eeprom/             # Submódulo que apunta a este repositorio
│   └── FPGBC_unal_target.py      # Instanciación de I2CEEPROMController en 0x80450000
└── firmware/
    ├── lib_unal/                 # Librería compartida de alto nivel
    │   ├── eeprom_scores.h
    │   └── eeprom_scores.c
    └── test/
        ├── eeprom/               # Test interactivo de puntajes Top 3 (0x10, Magic 0xA7)
        └── eeprom_perfil/        # Driver y test de 3 ranuras (0x40..0x91, Magic 0xB8)
            ├── eeprom_perfil.h
            ├── eeprom_perfil.c
            ├── main_perfiljuego.c
            ├── Makefile
            └── linker.ld

```

---

## 4. Arquitectura de Capas y Mapa de Memoria

* **Capa de Hardware (`rtl/perip_i2c.v` y `gateware/i2c_litex.py`):** Expone 4 registros de 32 bits mapeados en memoria (MMIO) sin caché a partir de la dirección base `0x80450000` (`EEPROM_I2C_BASE`): `ADDR` (`+0x00`), `DATA` (`+0x04`), `CTRL` (`+0x08`) y `STATUS` (`+0x0C`).
* **Capa de Software (`firmware/Juego/eeprom_perfil.*`):** Encapsula las transacciones I²C byte a byte con protección contra bloqueos (*timeout*) y expone una API limpia (`perfil_init`, `perfil_cargar`, `perfil_guardar_nombre`, `perfil_sumar_victoria`, `perfil_reset`) para gestionar **3 ranuras de guardado independientes**.
* **Particionamiento de la EEPROM ST24C04 (512 bytes) sin colisiones:**

| Región de Memoria | Magic Byte | Módulo / Driver | Estructura Almacenada |
| --- | --- | --- | --- |
| `0x10` – `0x34` | `0xA7` | `eeprom_scores` (v1) | Tabla Top 3 de puntajes (nombre 7 chars + puntaje) |
| `0x40` – `0x51` | `0xB8` | `eeprom_perfil` — **Ranura 1** | `PerfilJugador`: nombre (12 chars + `\0`) + victorias (`uint32_t`) |
| `0x60` – `0x71` | `0xB8` | `eeprom_perfil` — **Ranura 2** | `PerfilJugador`: nombre (12 chars + `\0`) + victorias (`uint32_t`) |
| `0x80` – `0x91` | `0xB8` | `eeprom_perfil` — **Ranura 3** | `PerfilJugador`: nombre (12 chars + `\0`) + victorias (`uint32_t`) |

---

## 5. Documentos de Referencia

| Documento | Descripción | Enlace |
| --- | --- | --- |
| Datasheet ST24C04 | Pinout, organización de memoria (4 Kbit), protocolo I²C y temporizaciones ($t_{WR}$) | [PDF](https://www.google.com/search?q=Docs/ST24C04.pdf) |
| Gowin FPGA Products Programming and Configuration Guide | Programación y configuración (SRAM/Flash, bitstream, JTAG) | [PDF](https://www.google.com/search?q=Docs/GowinFPGAProducts.pdf) |
| GW2AR Package & Pinout User Guide | Pinout EQ144, bancos de I/O y alimentación | [PDF](https://www.google.com/search?q=Docs/PinoutUserGuide.pdf) |

---

## 6. Estado Final de Implementación

| Etapa | Descripción | Herramientas / Módulo | Estado |
| --- | --- | --- | --- |
| 1. Mapeo de pines | `SDA` (pin 23), `SCL` (pin 24), `UART` (pin 28) en `GW2AR-LV18EQ144` | `FPGBC_unal_platform.py` | Completado |
| 2. Controlador Maestro I²C | FSM Verilog (`START`, `ADDR`, `ACK`, `DATA`, `STOP`) y bus `SDA` tri-estado | `rtl/perip_i2c.v` | Completado |
| 3. Integración SoC LiteX | Periférico Wishbone mapeado en región I/O sin caché (`0x80450000`) | `gateware/i2c_litex.py`, `FPGBC_unal_target.py` | Completado |
| 4. Driver de High Scores | Librería C con *Magic Byte* `0xA7`, nombres de hasta 7 caracteres y Top 3 | `firmware/eeprom_scores.*` | Completado |
| 5. Driver de Perfiles (3 Ranuras) | Librería C aislada (`0x40..0x91`, *Magic Byte* `0xB8`) para perfiles y victorias del juego | `firmware/Juego/eeprom_perfil.*` | Completado |
| 6. Validación en Hardware | Consola UART interactiva y prueba de retención tras desconexión eléctrica | `firmware/test/eeprom_perfil/` + FPGA física | Completado |
