# 3. Integración en el SoC LiteX

La integración del controlador para la EEPROM **ST24C04** dentro del sistema en chip (SoC) basado en el procesador de la placa RISC-V **FemtoRV32** se estructura en tres archivos ubicados en la carpeta `Códigos/02_litex_soc/`: un adaptador de bus en Migen/LiteX, la definición de restricciones físicas de la tarjeta y la instanciación dentro del mapa de memoria del procesador.

---

## 1. Wrapper en Migen/LiteX (`i2c_litex.py`)

El archivo i2c_litex_2.py es un adaptador de hardware (wrapper) escrito en Python usando los frameworks Migen y LiteX sirviendo de traductor entre el bus interno del procesador RISC-V (Wishbone) y el bloque en Verilog (peripheral_i2c), para que el código en C pueda leer y escribir en la EEPROM.

```python
import os
import glob
from migen import *
from litex.gen import *
from litex.soc.interconnect import wishbone
```

Se importan las librerias que permiten describir los circuitos digitales.

class I2CEEPROMController(LiteXModule):

El módulo `I2CEEPROMController` actúa como puente traductor entre el bus estándar **Wishbone** de 32 bits del SoC LiteX y la interfaz nativa del módulo Verilog `peripheral_i2c`, donde se crea el Wishbone y la estructura de los cables internos por:

```python
def __init__(self, platform, pads, clk_freq=40_000_000):
        self.bus = wishbone.Interface(data_width=32, adr_width=30)

        cs     = Signal()
        rd     = Signal()
        wr     = Signal()
        d_out  = Signal(32)
        active = Signal()
```
- **self.bus**: Este crea el puerto esclavo Wishbone estándar de LiteX. Tiene un ancho de datos de 32 bits (por el procesador FemtoRV32 de 32 bits) y un ancho de dirección de 30 bits.

- **Signal()**: Declara cables físicos internos de 1 bit (cs, rd, wr, active) y un bus de 32 bits.

Luego pasa a la traducción de direcciones con:
```python
byte_addr = Signal(5)
        self.comb += byte_addr.eq(Cat(Constant(0, 2), self.bus.adr[:3]))
```
Pasa entonces al protocolo Wishbone:
```python
# Protocolo Wishbone clásico
        self.comb += [
            active.eq(self.bus.cyc & self.bus.stb),
            cs.eq(active),
            wr.eq(active & self.bus.we & ~self.bus.ack),
            rd.eq(active & ~self.bus.we & ~self.bus.ack),
            self.bus.dat_r.eq(d_out),
        ]

        self.sync += [
            self.bus.ack.eq(active & ~self.bus.ack)
        ]
```
### Conexión de puertos entre Verilog (`peripheral_i2c`) y el SoC

La instanciación mediante `Instance("peripheral_i2c", ...)` conecta las señales de control, reloj, bus y pines físicos de la siguiente manera:

| Puerto en Verilog (`peripheral_i2c`) | Dirección | Señal conectada en Migen / LiteX | Función |
| :--- | :--- | :--- | :--- |
| `CLK_FREQ` | Parámetro | `int(clk_freq)` (`40_000_000`) | Configura los divisores internos de tiempo del bus I2C (40 MHz). |
| `clk` | Entrada (`i_`) | `ClockSignal("sys")` | Reloj principal del dominio del sistema. |
| `rst` | Entrada (`i_`) | `ResetSignal("sys")` | Señal de reinicio síncrono del sistema. |
| `d_in` | Entrada (`i_`) | `self.bus.dat_w` (32 bits) | Bus de datos de escritura proveniente de la CPU. |
| `cs` | Entrada (`i_`) | `active` (`bus.cyc & bus.stb`) | *Chip Select*: habilita el periférico durante una transacción Wishbone válida. |
| `addr` | Entrada (`i_`) | `byte_addr` (`{bus.adr[2:0], 2'b00}`) | Dirección alineada a palabra de 32 bits (offsets `0x00`, `0x04`, `0x08`, `0x0C`). |
| `rd` | Entrada (`i_`) | `active & ~bus.we & ~bus.ack` | Pulso de lectura de un ciclo (evita lecturas duplicadas antes del *acknowledge*). |
| `wr` | Entrada (`i_`) | `active & bus.we & ~bus.ack` | Pulso de escritura de un ciclo. |
| `d_out` | Salida (`o_`) | `self.bus.dat_r` (32 bits) | Bus de datos de lectura devuelto hacia la CPU. |
| `sda` / `scl` | Bidir. (`io_`) | `pads.sda` / `pads.scl` | Líneas físicas externas hacia el chip EEPROM ST24C04. |

El protocolo Wishbone se completa generando `self.bus.ack` de forma síncrona mediante `active & ~self.bus.ack`, estableciendo transacciones de un ciclo de latencia.

### Registros mapeados en memoria (Base `0x80450000`)

En lugar de utilizar registros CSR generados automáticamente, este adaptador de hardware expone directamente los registros internos del bloque `peripheral_i2c` como un esclavo Wishbone mapeado en memoria a partir de la dirección base **`0x80450000`**.

La lógica combinacional `byte_addr.eq(Cat(Constant(0, 2), self.bus.adr[:3]))` desplaza 2 bits a la izquierda la dirección de palabra del bus (`adr[2:0]`) para alinearla a múltiplos de 4 bytes, exponiendo los **4 registros de 32 bits** utilizados por el firmware en C (`eeprom_scores.c`):

* **`0x80450000` (Offset `0x00`):** Registro 0 — Control / Estado y parámetros de transacción (dirección interna de la EEPROM y comandos de inicio).
* **`0x80450004` (Offset `0x04`):** Registro 1 — Dato de escritura hacia la EEPROM (*TX Data*).
* **`0x80450008` (Offset `0x08`):** Registro 2 — Dato leído desde la EEPROM (*RX Data*).
* **`0x8045000C` (Offset `0x0C`):** Registro 3 — Estado del bus / banderas de operación (*Busy* / *ACK* / *Done*).

---

## 2. Definición de pines en la plataforma (`FPGBC_unal_platform.py`)

El archivo `FPGBC_unal_platform_2.py` es representar el mapa físico de la placa FPGBC para LiteX, la lista `_io` declara el recurso `"eeprom_i2c"` asociando las líneas del bus I2C a los pines físicos correspondientes de la consola FPGBC y además define las restricciones:

```python
# EEPROM I2C
("eeprom_i2c", 0,
    Subsignal("scl", Pins("24")),
    Subsignal("sda", Pins("23")),
    IOStandard("LVCMOS33")
),
```

- **Pin 24 (scl)**: Línea de reloj del bus I2C (Serial Clock).

- **Pin 23 (sda)**: Línea bidireccional de datos del bus I2C (Serial Data).

- **Estándar eléctrico (LVCMOS33)**: Configura ambos pines para operar bajo voltaje a 3.3 V, que es el voltaje de alimentación del chip ST24C04 en la placa.
- El botón central de la rueda de volumen (pin 120) se asignó temporalmente como global_rst_n para reiniciar el SoC durante pruebas.

Además de definir el modelo exacto de la FPGA con:

```python
class Platform(GowinPlatform):
    default_clk_name   = "clk40"
    default_clk_period = 1e9/40e6 # 25ns

    def __init__(self, toolchain="apicula"):
        GowinPlatform.__init__(self, "GW2AR-LV18EQ144PC8/I7", _io, toolchain=toolchain, devicename="GW2AR-18C")
```

## 3. Instanciación en el SoC (`FPGBC_unal_target.py`)

La integración en el sistema principal ocurre dentro del constructor `__init__` de la clase **`BaseSoC(SoCCore)`** en `FPGBC_unal_target.py`, donde el procesador configurado por defecto es **`femtorv`** operando a una frecuencia de sistema `sys_clk_freq = 40e6` (40 MHz) generada por el PLL (`_CRG`).

Después de inicializar el núcleo base (`SoCCore.__init__`), se ejecuta el bloque condicional controlado por el parámetro `with_eeprom_i2c` habilitado por defecto:

```python
# EEPROM I2C (ST24C04) ---------------------------------------------------------------------
if with_eeprom_i2c:
    eeprom_pads = platform.request("eeprom_i2c")
    self.eeprom_i2c = I2CEEPROMController(
        platform = platform,
        pads     = eeprom_pads,
        clk_freq = int(sys_clk_freq)
    )
    self.bus.add_slave(
        name   = "eeprom_i2c",
        slave  = self.eeprom_i2c.bus,
        region = SoCRegion(origin=0x80450000, size=0x00001000, mode="rw", cached=False)
    )
```

La conexión al bus del procesador se realiza en tres pasos:

- **Solicitud de pines (`platform.request("eeprom_i2c")`):** Extrae los pines físicos `23` (`sda`) y `24` (`scl`) definidos en la plataforma y los entrega como objeto `eeprom_pads`.
- **Instanciación del controlador (`self.eeprom_i2c`):** Crea el módulo `I2CEEPROMController` conectándolo al dominio de reloj de 40 MHz y añadiendo los archivos Verilog de la carpeta `i2c/` al flujo de síntesis.
- **Mapeo en el bus del sistema (`self.bus.add_slave`):** Conecta la interfaz Wishbone (`self.eeprom_i2c.bus`) al árbitro principal del bus del FemtoRV32 asignándole una región dedicada en el mapa de memoria:
  - **Dirección base (`origin`):** `0x80450000`.
  - **Tamaño de región (`size`):** `0x00001000` (4 KiB reservados).
  - **Permisos y caché (`mode="rw", cached=False`):** Habilita lectura y escritura directa (*Memory-Mapped I/O*) sin caché, asegurando que cada acceso desde el firmware en C interactúe directamente con los registros del controlador I2C.
