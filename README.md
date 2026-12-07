# Subsistema de Almacenamiento No Volátil — EEPROM ST24C04 (I²C)

Implementación del controlador maestro **I²C** integrado al SoC LiteX y del driver en C para la gestión del gurdado de puntajes de jugadores sobre la memoria no volátil EEPROM **ST24C04**.

---

## 1. Índice de Documentación

La documentación técnica del subsistema está dividida de forma modular en los siguientes documentos:

* **[1. Especificaciones de la Memoria ST24C04, Conexiones Físicas y Estructura](01_especificaciones_y_estructura.md):** Documenta las características técnicas del chip ST24C04, las conexiones físicas con la FPGA (`GW2AR-LV18EQ144`), el esquemático eléctrico y el árbol de directorios del proyecto.
* **[2. Hardware RTL en Verilog](02_hardware_rtl_verilog.md):** Describe el diseño interno del controlador maestro I²C (`perip_i2c.v`), el funcionamiento de su máquina de estados finitos (FSM), la generación de las señales `SCL`/`SDA` y el mapa de registros CSR en la dirección base `0x80450000`.
* **[3. Integración en el SoC LiteX](03_integracion_soc_litex.md):** Detalla el wrapper en Migen/LiteX (`i2c_litex.py`), la asignación de pines físicos de la FPGA (`FPGBC_unal_platform.py`) y la instanciación del periférico dentro del bus del procesador `FemtoRV32` (`FPGBC_unal_target.py`).
* **[4. Driver de Software y Aplicación en C](04_driver_y_aplicacion_c.md):** Explica la librería `eeprom_scores` (`.c` y `.h`), el flujo de inicialización mediante el *Magic Byte* (`0xA7`), las primitivas de lectura/escritura por *polling*, la distribución de datos en memoria (`0x10`–`0x37`), la referencia de la API pública y la lógica del menú interactivo en `main.c`.
* **[5. Compilación, Despliegue y Pruebas Experimentales](05_compilacion_despliegue_y_pruebas.md):** Documenta el proceso de compilación y enlazado (`Makefile` y `linker.ld`), los comandos paso a paso para generar y cargar el *bitstream* y el *firmware* en la FPGA, y las evidencias de validación en consola UART (registro de 7 caracteres, ordenamiento Top 3 y persistencia no volátil).

## 2. Documentos de Referencia

| Documento | Descripción | Enlace |
|---|---|---|
| Datasheet ST24C04 | Pinout, organización de memoria (4 Kbit), protocolo I²C y temporizaciones ($t_{WR}$) | [PDF](Docs/ST24C04.pdf) |
| Gowin FPGA Products Programming and Configuration Guide | Programación y configuración (SRAM/Flash, bitstream, JTAG) | [PDF](Docs/GowinFPGAProducts.pdf) |
| GW2AR Package & Pinout User Guide | Pinout EQ144, bancos de I/O y alimentación | [PDF](Docs/PinoutUserGuide.pdf) |

---

## 3. Estado Final de Implementación

| Etapa | Descripción | Herramientas / Módulo | Estado |
|---|---|---|---|
| 1. Mapeo de pines | `SDA` (pin 23), `SCL` (pin 24), `UART` (pin 28) en `GW2AR-LV18EQ144` | `FPGBC_unal_platform.py` | Completado |
| 2. Controlador Maestro I²C | FSM Verilog (`START`, `ADDR`, `ACK`, `DATA`, `STOP`) y bus `SDA` tri-estado | `soc/i2c/*.v` | Completado |
| 3. Integración SoC LiteX | Periférico Wishbone mapeado en región I/O sin caché (`0x80450000`) | `soc/i2c_litex.py`, `FPGBC_unal_target.py` | Completado |
| 4. Driver de High Scores | Librería C con *Magic Byte* `0xA7`, nombres de hasta 7 caracteres y Top 3 | `firmware/lib_unal/eeprom_scores.*` | Completado |
| 5. Validación en Hardware | Consola UART interactiva y prueba de retención tras desconexión eléctrica | `firmware/test/eeprom/` + FPGA física | Completado |