# 1. Especificaciones de la Memoria ST24C04, Conexiones Físicas y Estructura

## 1.1 Especificaciones Técnicas del Circuito Integrado ST24C04
La **ST24C04** (STMicroelectronics) es una memoria **EEPROM serial de 4 Kbit con interfaz I²C**. Todos los datos de esta sección provienen del datasheet incluido en [`Docs/ST24C04.pdf`](Docs/ST24C04.pdf).

### Características generales

| Parámetro | Valor |
|---|---|
| Capacidad | 4 Kbit = **512 bytes**, organizados en **2 bloques de 256 bytes** |
| Interfaz | I²C de dos hilos (`SDA` bidireccional *open-drain* y `SCL`); el chip siempre actúa como **esclavo** |
| Alimentación | 3.0 V – 5.5 V (versión ST24C04) |
| Resistencia a ciclos | 1 000 000 de ciclos de escritura/borrado |
| Retención de datos | 40 años |
| Escritura | *Byte Write* (1 B), *Multibyte Write* (hasta 4 B) o *Page Write* (hasta 8 B), según el pin `MODE` |
| Lectura | *Current Address*, *Random Address* y *Sequential Read* |
| Ciclo de programación | Autotemporizado, con incremento automático de dirección |

### Byte de control y direccionamiento

Tras la condición `START`, el maestro envía el **código de selección de dispositivo** (*Device Select*) de 8 bits, MSB primero:

| Bit | b7 | b6 | b5 | b4 | b3 | b2 | b1 | b0 |
|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|
| Valor | 1 | 0 | 1 | 0 | `E2` | `E1` | `A8` | `R/W̄` |

* `1010` es el identificador fijo del tipo de dispositivo.
* `E2` y `E1` se comparan con los pines de habilitación del chip (permiten hasta 4 memorias de 4 Kbit en el mismo bus).
* `A8` es el bit más significativo de la dirección interna y **selecciona el bloque** de 256 bytes. La dirección dentro del bloque (`A7`–`A0`) se envía en el byte siguiente.
* `R/W̄` = `1` para lectura y `0` para escritura.

En este proyecto `E1 = E2 = 0` (conectados a GND), por lo que los bytes de control son:

| Bloque | Rango de direcciones | Escritura (`R/W̄ = 0`) | Lectura (`R/W̄ = 1`) |
|:---:|:---:|:---:|:---:|
| 0 | `0x00` – `0xFF` | `0xA0` | `0xA1` |
| 1 | `0x100` – `0x1FF` | `0xA2` | `0xA3` |

### Función de los pines

| Pin | Nombre | Función según el datasheet | Uso en este proyecto |
|:---:|---|---|---|
| 1 | `PRE` | *Protect Enable*: junto con el bit de protección guardado en la dirección `1FFh`, activa la protección contra escritura de un bloque de 8 bytes | A `GND`: protección desactivada |
| 2 | `E1` | *Chip Enable* (bit b2 del código de dispositivo) | A `GND` (`0`) |
| 3 | `E2` | *Chip Enable* (bit b3 del código de dispositivo) | A `GND` (`0`) |
| 4 | `VSS` | Tierra | `GND` |
| 5 | `SDA` | Datos seriales, entrada/salida *open-drain*; requiere resistencia *pull-up* a `VCC` | FPGA pin 23 |
| 6 | `SCL` | Reloj serial; puede llevar *pull-up* a `VCC` | FPGA pin 24 |
| 7 | `MODE` | Selecciona el modo de escritura: `VIH` = *Multibyte Write* (4 B), `VIL` = *Page Write* (8 B). Sin conexión se lee como `VIH` | Sin conexión (*Multibyte Write*) |
| 8 | `VCC` | Alimentación | 3.3 V |

### Tiempos máximos y límites de operación

| Símbolo | Parámetro | Valor | Implicación para el diseño |
|---|---|:---:|---|
| `f_SCL` | Frecuencia del reloj `SCL` | **100 kHz (máx.)** | El divisor de reloj del controlador I²C debe generar un `SCL` ≤ 100 kHz |
| `t_WR` | Tiempo de escritura (ciclo interno de programación) | **10 ms (máx.)** | Tras cada `STOP` de escritura la memoria no responde; el *driver* debe esperar o hacer *ACK polling*. Si un *Multibyte Write* cruza dos filas de 8 bytes, el máximo se duplica a **20 ms** |
| `t_CHCL` / `t_CLCH` | `SCL` en alto / en bajo (mín.) | 4 µs / 4.7 µs | Define el ciclo de trabajo mínimo de `SCL` |
| `t_CHDX` (`t_SU:STA`) | Preparación de `START` (mín.) | 4.7 µs | — |
| `t_DHDL` (`t_BUF`) | Bus libre entre `STOP` y `START` (mín.) | 4.7 µs | — |
| `t_DXCX` (`t_SU:DAT`) | Preparación del dato respecto a `SCL` (mín.) | 250 ns | — |

Notas adicionales del datasheet:

* Durante el ciclo interno de escritura la memoria **ignora el bus**. Un *ACK polling* (enviar `START` + *Device Select* con `R/W̄ = 0` hasta recibir `ACK`) permite reducir la espera, porque el tiempo típico es menor que `t_WR`.
* Los datos en `SDA` deben ser estables mientras `SCL` está en alto y solo pueden cambiar con `SCL` en bajo.
* En una escritura, las 3 direcciones menos significativas se incrementan internamente y hacen *roll-over* dentro de la fila de 8 bytes, por lo que conviene no sobrepasar el límite de página (4 u 8 bytes según `MODE`) para no sobrescribir datos.
* Hasta que `VCC` supera el umbral de *Power-On Reset* la memoria no responde a ningún comando.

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
El módulo se reparte entre dos repositorios: el **repositorio principal del proyecto** (SoC LiteX, firmware y pruebas) y este **repositorio de documentación**.

### Repositorio principal (código fuente del módulo)

```text
FPGBC_digital_UN_Jzc/
├── soc/
│   ├── i2c/                      # RTL Verilog del controlador maestro I²C
│   │   └── perip_i2c.v           #   FSM (START, ADDR, ACK, DATA, STOP) y bus SDA tri-estado
│   ├── i2c_litex.py              # Wrapper Migen/LiteX: expone los CSR/Wishbone del I²C
│   ├── FPGBC_unal_platform.py    # Definición de la plataforma y pines (SDA, SCL, UART)
│   └── FPGBC_unal_target.py      # SoC: instancia el I²C en 0x80450000 (región sin caché)
├── firmware/
│   ├── lib_unal/                 # Librerías propias del proyecto
│   │   ├── eeprom_scores.c       #   Driver: Magic Byte 0xA7, lectura/escritura, Top 3
│   │   └── eeprom_scores.h       #   API pública del driver
│   └── test/
│       └── eeprom/               # Aplicación de prueba (consola UART)
│           ├── main.c            #   Menú interactivo de puntajes
│           ├── Makefile          #   Compilación del firmware
│           └── linker.ld         #   Mapa de memoria del firmware
└── test/
    └── env/
        └── min_soc/              # Entorno mínimo para probar el I²C sin el SoC completo
```

| Ruta | Función |
|---|---|
| `soc/i2c/` | Controlador maestro I²C en Verilog (`perip_i2c.v`): genera `SCL`/`SDA`, ejecuta la FSM del protocolo y expone los registros CSR. |
| `soc/i2c_litex.py` | Envoltorio en Migen/LiteX que conecta el módulo Verilog al bus Wishbone del SoC. |
| `soc/FPGBC_unal_platform.py` y `soc/FPGBC_unal_target.py` | Asignación de pines físicos y construcción del SoC con el procesador `FemtoRV32`; mapean el periférico en `0x80450000`. |
| `firmware/lib_unal/` | Librería `eeprom_scores` que gestiona el guardado de puntajes (Magic Byte, nombres de hasta 7 caracteres, Top 3) sobre la EEPROM. |
| `firmware/test/eeprom/` | Aplicación de validación en hardware: menú por UART, `Makefile` y `linker.ld`, que genera `demo.bin`. |
| `test/env/min_soc/` | Entorno mínimo de prueba aislada del controlador I²C (bitstream y *testbench* independientes del SoC). |

### Repositorio de documentación (este repositorio)

```text
FPGBC_eeprom/
├── README.md                                   # Índice general y estado de implementación
├── 01_especificaciones_y_estructura.md         # Chip ST24C04, conexiones físicas y estructura
├── 02_hardware_rtl_verilog.md                  # Controlador I²C en Verilog
├── 03_integracion_soc_litex.md                 # Integración en el SoC LiteX
├── 04_driver_y_aplicacion_c.md                 # Driver y aplicación en C
├── 05_compilacion_despliegue_y_pruebas.md      # Compilación, despliegue y validación
├── Códigos/                                    # Copia de los archivos fuente documentados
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
├── Docs/                                       # Documentos de referencia
│   ├── ST24C04.pdf
│   ├── GowinFPGAProducts.pdf
│   └── PinoutUserGuide.pdf
└── Imagenes/                                   # Esquemático y fotos del montaje
    ├── EsquematicoEEPROM.png
    ├── Memoria eeprom_placa.jpeg
    └── Montaje físico.jpeg
```
