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
