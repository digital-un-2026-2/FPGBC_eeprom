# Subsistema de Almacenamiento No Volátil — EEPROM ST24C04 (I²C)

Implementación del controlador maestro **I²C** integrado al SoC LiteX y del driver en C para la gestión del gurdado de puntajes de jugadores sobre la memoria no volátil EEPROM **ST24C04**.

---

## 1. Índice de Documentación

La documentación técnica del subsistema está dividida de forma modular en los siguientes documentos:

* **[1. Especificaciones de la Memoria ST24C04 y Conexiones Físicas](01_especificaciones.md):** Documenta las características técnicas del chip ST24C04, la organización interna de memoria, las conexiones físicas con la FPGA (`GW2AR-LV18EQ144`) y el esquemático eléctrico.
* **[2. Hardware RTL en Verilog](02_hardware_rtl_verilog.md):** Describe el diseño interno del controlador maestro I²C (`rtl/perip_i2c.v`), el funcionamiento de su máquina de estados finitos (FSM), la generación de las señales `SCL`/`SDA` y el mapa de registros MMIO en la dirección base `0x80450000`.
* **[3. Integración en el SoC LiteX](03_integracion_soc_litex.md):** Detalla el wrapper en Migen/LiteX (`gateware/i2c_litex.py`), la asignación de pines físicos de la FPGA (`FPGBC_unal_platform.py`) y la instanciación del periférico dentro del bus del procesador `FemtoRV32` (`FPGBC_unal_target.py`).
* **[4. Driver de Software y Aplicación en C](04_driver_y_aplicacion_c.md):** Explica la librería `eeprom_scores` (`.c` y `.h`), el flujo de inicialización mediante el *Magic Byte* (`0xA7`), las primitivas de lectura/escritura por *polling*, la distribución de datos en memoria (`0x10`–`0x34`), la referencia de la API pública y la lógica del menú interactivo en `main.c`.
* **[5. Compilación, Despliegue y Pruebas Experimentales](05_compilacion_despliegue_y_pruebas.md):** Documenta el proceso de compilación y enlazado (`Makefile` y `linker.ld`), los comandos paso a paso para generar y cargar el *bitstream* y el *firmware* en la FPGA, y las evidencias de validación en consola UART (registro de 7 caracteres, ordenamiento Top 3 y persistencia no volátil).

## 2. Arquitectura general
 
![Diagrama de arquitectura del subsistema EEPROM](Imagenes/Diagrama_eeprom.png)
 
*Figura 1. Arquitectura por capas del subsistema, desde la aplicación en C hasta la memoria física.*

## 4. Estructura del proyecto
 
El trabajo está repartido en **dos repositorios** acoplados mediante un **submódulo de Git**: el SoC principal (plataforma FPGA, firmware y juego) y este repositorio (hardware del periférico I²C y documentación).

 
```mermaid
flowchart LR
    subgraph SOC["FPGBC_digital_UN (SoC principal)"]
        T["soc/FPGBC_unal_target.py"]
        DRV["firmware/lib_unal/<br/>eeprom_scores.c y .h"]
        TEST["firmware/test/eeprom/<br/>main.c"]
        GAME["firmware/FPGBC_juego/"]
    end
 
    subgraph SUB["FPGBC_eeprom (submódulo en soc/FPGBC_eeprom)"]
        GW["gateware/<br/>i2c_litex.py + rtl/perip_i2c.v"]
        DOC["Documentación y guías<br/>(01 a 05 .md)"]
    end
 
    T -->|"Instancia el periférico<br/>(0x80450000)"| GW
    GAME -->|"Usa la API"| DRV
    TEST -->|"Usa la API"| DRV
    DRV -->|"MMIO Wishbone"| GW
```
 
### 4.1 Este repositorio (`FPGBC_eeprom`)
 
```text
FPGBC_eeprom/
├── README.md                                   # Índice general, estructura y estado
├── 01_especificaciones_y_estructura.md         # Chip ST24C04, conexiones físicas y estructura
├── 02_hardware_rtl_verilog.md                  # Controlador I²C en Verilog
├── 03_integracion_soc_litex.md                 # Integración en el SoC LiteX
├── 04_driver_y_aplicacion_c.md                 # Driver y aplicación en C
├── 05_compilacion_despliegue_y_pruebas.md      # Compilación, despliegue y validación
├── gateware/                                   # Hardware sintetizable y wrapper LiteX (lo usa el SoC)
│   ├── __init__.py                             # Inicialización del paquete Python
│   ├── i2c_litex.py                            # Wrapper LiteX/Migen (I2CEEPROMController) y bus Wishbone
│   └── rtl/
│       └── perip_i2c.v                         # Controlador maestro I²C en Verilog (FSM)
├── Códigos/                                    # Copia de referencia de los archivos documentados
│   ├── 01_rtl_verilog/
│   │   └── perip_i2c.v
│   ├── 02_litex_soc/
│   │   ├── FPGBC_unal_platform.py
│   │   ├── FPGBC_unal_target.py
│   │   └── i2c_litex.py
│   ├── 03_firmware_c/
│   │   ├── eeprom_scores.c
│   │   ├── eeprom_scores.h
│   │   ├── main.c
│   │   ├── Makefile
│   │   └── linker.ld
│   └── 04_testbench_standalone/
│       ├── top_eeprom_test.v
│       ├── start_prueba.S
│       ├── test.cst
│       ├── linker.ld
│       └── Makefile_prueba_aislada
├── Docs/                                       # Hojas de datos y manuales de referencia
│   ├── ST24C04.pdf
│   ├── GowinFPGAProducts.pdf
│   └── PinoutUserGuide.pdf
└── Imagenes/                                   # Diagramas, esquemático y fotos del montaje
    ├── Diagrama_eeprom.png
    ├── EsquematicoEEPROM.png
    ├── Memoria_eeprom_placa.jpeg
    └── Montaje_fisico.jpeg
```
 
### 4.2 Repositorio principal del SoC (`FPGBC_digital_UN`)
 
```text
FPGBC_digital_UN/
├── .gitmodules               # Registro del submódulo soc/FPGBC_eeprom
├── soc/
│   ├── FPGBC_eeprom/         # Submódulo que apunta a este repositorio
│   └── FPGBC_unal_target.py  # Instanciación de I2CEEPROMController en 0x80450000
└── firmware/
    ├── lib_unal/             # Librería compartida de alto nivel para el firmware
    │   ├── eeprom_scores.h   # Definición de HighScore y prototipos
    │   └── eeprom_scores.c   # Driver en C que usa EEPROM_I2C_BASE (<generated/mem.h>)
    └── test/
        └── eeprom/           # Aplicación independiente para validar por consola UART
            ├── Makefile      # Enlaza contra ../../../build/FPGBC_unal_platform y lib_unal.a
            ├── linker.ld     # Script de enlazado en la memoria del SoC
            └── main.c        # Menú interactivo para leer, escribir y borrar puntajes
```
 
### 4.3 Las dos capas principales del código
 
- **Capa de hardware (`soc/FPGBC_eeprom/gateware/`).** Expone los registros mapeados en memoria a partir de la dirección base `0x80450000` (`EEPROM_I2C_BASE`): `ADDR` en `+0x00`, `DATA` en `+0x04`, `CTRL` en `+0x08` y `STATUS` en `+0x0C`.
- **Capa de software (`firmware/lib_unal/eeprom_scores.*`).** Encapsula las transacciones I²C de bajo nivel y ofrece cuatro funciones (`scores_init`, `scores_cargar_top`, `scores_registrar`, `scores_reset`). Así, el juego (`firmware/FPGBC_juego/`) o cualquier aplicación de prueba pueden guardar y leer puntajes sin tocar registros de hardware.
 
 ## 5. Documentos de Referencia

| Documento | Descripción | Enlace |
|---|---|---|
| Datasheet ST24C04 | Pinout, organización de memoria (4 Kbit), protocolo I²C y temporizaciones ($t_{WR}$) | [PDF](Docs/ST24C04.pdf) |
| Gowin FPGA Products Programming and Configuration Guide | Programación y configuración (SRAM/Flash, bitstream, JTAG) | [PDF](Docs/GowinFPGAProducts.pdf) |
| GW2AR Package & Pinout User Guide | Pinout EQ144, bancos de I/O y alimentación | [PDF](Docs/PinoutUserGuide.pdf) |

---

## 36 Estado Final de Implementación

| Etapa | Descripción | Herramientas / Módulo | Estado |
|---|---|---|---|
| 1. Mapeo de pines | `SDA` (pin 23), `SCL` (pin 24), `UART` (pin 28) en `GW2AR-LV18EQ144` | `FPGBC_unal_platform.py` | Completado |
| 2. Controlador Maestro I²C | FSM Verilog (`START`, `ADDR`, `ACK`, `DATA`, `STOP`) y bus `SDA` tri-estado | `soc/i2c/*.v` | Completado |
| 3. Integración SoC LiteX | Periférico Wishbone mapeado en región I/O sin caché (`0x80450000`) | `soc/i2c_litex.py`, `FPGBC_unal_target.py` | Completado |
| 4. Driver de High Scores | Librería C con *Magic Byte* `0xA7`, nombres de hasta 7 caracteres y Top 3 | `firmware/lib_unal/eeprom_scores.*` | Completado |
| 5. Validación en Hardware | Consola UART interactiva y prueba de retención tras desconexión eléctrica | `firmware/test/eeprom/` + FPGA física | Completado |