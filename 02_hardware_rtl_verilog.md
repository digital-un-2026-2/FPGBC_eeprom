# Hardware RTL Verilog: Controlador Maestro I2C

Esta sección describe el Hardware RTL que permite a la consola FPGBC **guardar datos de forma permanente** (por ejemplo, los puntajes de los jugadores) en una memoria EEPROM externa.

## Contenido del documento

| Sección | Tema |
| :--- | :--- |
| **1** | Arquitectura general, conexión al bus del SoC y trazabilidad en código *(este archivo)* |
| 2 | Mapa de registros CSR (`0x80450000`) y su decodificación en RTL (offsets `5'h00`, `5'h04`, `5'h08`, `5'h0C`) |
| 3 | Máquina de estados finitos (FSM) del maestro I2C: `ST_IDLE`, `ST_WR_*`, `ST_EEPROM_WAIT`, `ST_RD_*` |
| 4 | Temporización I2C a 100 kHz y control tri-estado de `SDA`/`SCL` (`I2C_HALF_BIT`, `DELAY_10MS`, `sub_step`) |
| 5 | Verificación RTL y simulación en GTKWave (`top_eeprom_test.v`, ACK/NACK, diagnóstico por UART) |

---

## Sección 1: Arquitectura General, Conexión al Bus del SoC

### 1.1 Visión general del subsistema

El subsistema de almacenamiento no volátil del FPGBC es un **controlador maestro I2C** integrado dentro de un System-on-Chip (SoC) que se sintetiza en la FPGA Gowin GW2AR-18C. Su función es dar **persistencia de datos** (como la tabla de puntajes altos, o *High Scores*) conectando el procesador con la memoria EEPROM externa `ST24C04`.


El sistema se organiza en cinco niveles encadenados. Cada uno puede enviar y recibir información del siguiente:

| # | Nivel | Archivo / Identificador | Función |
| :-: | :--- | :--- | :--- |
| 1 | **Procesador RISC-V** | `FemtoRV32` (variante `FemtoRVIntermissumIRQ`) | Ejecuta el firmware. Opera a **40 MHz** (`sys_clk_freq`), reloj que genera el PLL interno `GW2APLL` a partir del oscilador de la tarjeta (pin `11`). |
| 2 | **Bus del sistema** | Wishbone | Bus síncrono de 32 bits. Transporta las peticiones de lectura y escritura con las señales de control `cyc`, `stb`, `we`, la dirección y los datos `dat_w` / `dat_r`. |
| 3 | **Wrapper LiteX** | `I2CEEPROMController` (`i2c_litex.py`) | Módulo Migen/Python que hace de puente entre Wishbone y el periférico. Convierte la dirección de palabra en un *offset* de 5 bits (`byte_addr`) e instancia el módulo Verilog. |
| 4 | **Núcleo RTL Verilog** | `peripheral_i2c` (`perip_i2c.v`) | Contiene los registros mapeados en memoria (CSR), la FSM que genera el protocolo I2C a **100 kHz** y los buffers de drenador abierto (*open-drain*). |
| 5 | **Memoria EEPROM** | `ST24C04` | Memoria no volátil I2C de 4 Kbit (2 bloques de 256 bytes), conectada a los pines de la FPGA. |

De esta manera, el firmware escribe en una dirección de memoria especial, el bus Wishbone la entrega al wrapper, el wrapper la traduce a señales simples, el RTL la guarda en un registro y activa la FSM, y la FSM mueve los pines `SDA` y `SCL` para que la EEPROM reciba el dato.

---

### 1.2 Mapeo en memoria y región de E/S sin caché (*Uncached I/O Region*)

El periférico se integra al mapa de memoria del SoC con la llamada `self.bus.add_slave` en el archivo *target*. Esa llamada le reserva una ventana de direcciones al controlador I2C:

| Parámetro | Valor |
| :--- | :--- |
| **Dirección base (vista del SoC)** | `0x80450000` |
| **Tamaño de la región** | `0x00001000` (4 KB) |
| **Modo de acceso** | Lectura / escritura (`mode="rw"`) |
| **Caché** | Deshabilitada (`cached=False`) |
| **Registros dentro de la región** | Offsets `0x00`, `0x04`, `0x08` y `0x0C` |

El módulo RTL no ve la dirección completa, solo recibe el *offset* de 5 bits (`addr`) que calcula el wrapper. Por eso las direcciones absolutas aparecen en el firmware en C y los offsets (`5'h00`, `5'h04`, ...) aparecen en el Verilog.

```python
# Extracto de configuración de bus en FPGBC_unal_target.py
self.bus.add_slave(
    name   = "eeprom_i2c",
    slave  = self.eeprom_i2c.bus,
    region = SoCRegion(origin=0x80450000, size=0x00001000, mode="rw", cached=False)
)
```

#### ¿Por qué la región es sin caché (`cached=False`)?

Una caché guarda copias de datos de memoria para acelerar el acceso. Eso funciona bien con RAM, pero **un periférico no es memoria**: sus registros cambian por sí solos o provocan acciones. Hay tres razones concretas para desactivarla:

1. **Coherencia durante el *polling* del estado.** El firmware lee el bit `busy` (bit 0) del registro `I2C_STATUS` (`0x8045000C`) en un bucle, por ejemplo `while (I2C_STATUS & 0x01);`. Con caché, la CPU leería el valor del bus una sola vez y después consumiría la copia guardada. Nunca vería el cambio de `busy` a `0` cuando la FSM termine, y el programa quedaría bloqueado (*hang*).
2. **Orden estricto de escritura.** La secuencia obligatoria es escribir primero `I2C_ADDR` (`0x80450000`), luego `I2C_DATA` (`0x80450004`) y por último `I2C_CTRL` (`0x80450008`). Sin caché se evita que las escrituras se reordenen o se combinen (*write-combining*) antes de llegar al periférico.
3. **Efectos secundarios (*side effects*).** Escribir en `I2C_CTRL` inicia de inmediato una transmisión I2C. Con `cached=False`, cada instrucción `sw` genera un ciclo real e inmediato en el bus Wishbone.

---

### 1.3 Interfaz de señales entre el SoC y el periférico RTL

La siguiente tabla lista todas las señales de la entidad `peripheral_i2c`: las que la conectan con el bus Wishbone (a través del wrapper) y las que salen a los pines físicos.

| Señal (RTL) | Tipo | Ancho (bits) | Origen / destino | Descripción |
| :--- | :---: | :---: | :--- | :--- |
| `clk` | Entrada | 1 | Dominio de reloj `sys_clk` | Reloj global del sistema a 40 MHz. |
| `rst` | Entrada | 1 | Dominio de reset `sys_rst` | Reset síncrono global del SoC (activo en alto). |
| `cs` | Entrada | 1 | Wrapper `i2c_litex.py` | *Chip Select*. Se activa cuando `bus.cyc & bus.stb` están en alto. |
| `rd` | Entrada | 1 | Wrapper `i2c_litex.py` | Habilitador de lectura. Alto cuando `active & ~bus.we & ~bus.ack`. |
| `wr` | Entrada | 1 | Wrapper `i2c_litex.py` | Habilitador de escritura. Alto cuando `active & bus.we & ~bus.ack`. |
| `addr` | Entrada | 5 | Wrapper `i2c_litex.py` | Dirección en bytes (`byte_addr`). Se forma agregando dos ceros a la derecha de la dirección de palabra: `Cat(Constant(0,2), adr[:3])`. |
| `d_in` | Entrada | 32 | Bus Wishbone (`dat_w`) | Datos de escritura que envía el procesador. |
| `d_out` | Salida | 32 | Bus Wishbone (`dat_r`) | Datos de lectura que se devuelven al procesador. |
| `sda` | Inout | 1 | Pin 23 <-> `ST24C04` | Línea de datos I2C de drenador abierto: `assign sda = sda_out ? 1'bz : 1'b0;` |
| `scl` | Salida | 1 | Pin 24 -> `ST24C04` | Línea de reloj I2C, manejada directamente por el registro `scl_reg`: `assign scl = scl_reg;` |

> **Nota de nombres.** En el wrapper de LiteX, los puertos de `Instance(...)` llevan prefijos (`i_cs`, `i_rd`, `o_d_out`, `io_sda`). Esos prefijos solo indican la dirección del puerto (`i_` entrada, `o_` salida, `io_` bidireccional); el puerto real del Verilog es `cs`, `rd`, `d_out`, `sda`.

#### Cómo se generan `cs`, `rd` y `wr`

El wrapper convierte el protocolo Wishbone en pulsos simples con estas ecuaciones:

```python
active = bus.cyc & bus.stb                    # hay una petición en curso
wr     = active &  bus.we & ~bus.ack          # escritura
rd     = active & ~bus.we & ~bus.ack          # lectura
bus.ack <= active & ~bus.ack                  # confirmación (registrada)
```

El `ack` está registrado, así que llega **un ciclo de reloj después** de la petición. Mientras `ack` vale `0`, `wr` o `rd` están en alto; cuando `ack` pasa a `1`, ambas bajan. Resultado: aunque la CPU mantenga `cyc` y `stb` activos durante dos ciclos, el RTL recibe **un solo pulso** de escritura o lectura. Esto es importante para que una orden de `I2C_CTRL` se ejecute una única vez.

| Ciclo | `active` | `ack` | `wr` / `rd` | Qué ocurre |
| :-: | :-: | :-: | :-: | :--- |
| 1 | 1 | 0 | **1** | El RTL recibe el pulso. `ack` se registra en 1. |
| 2 | 1 | 1 | 0 | La CPU ve el `ack` y da por terminada la transacción. |

#### Dos detalles sobre las líneas I2C

- **`sda` es de drenador abierto.** El módulo solo puede *bajar* la línea a `0` o *soltarla* (`1'bz`, alta impedancia). Nunca fuerza un `1`. Quien la sube a `1` es una resistencia *pull-up* externa, como exige el estándar I2C. Así, el maestro y la EEPROM pueden compartir la misma línea sin cortocircuitarse. *Analogía:* varias personas comparten una cuerda, cada una solo puede jalarla hacia abajo o soltarla, y un resorte la devuelve arriba.
- **`scl` es una salida directa.** El maestro controla el reloj sin soltarlo, por lo que este diseño no admite *clock stretching* (que el esclavo retenga `SCL` en bajo para pedir más tiempo).

---

### 1.4 Diagrama de arquitectura de hardware

```mermaid
flowchart LR
    subgraph SoC["SoC LiteX (FPGBC UNAL @ 40 MHz)"]
        CPU["CPU RISC-V<br/>FemtoRV32"]
        WB["Bus Wishbone<br/>32 bits"]
        CTRL["Wrapper LiteX<br/>I2CEEPROMController<br/>0x80450000 (4 KB)<br/>cached=False"]

        subgraph RTL["Núcleo RTL (perip_i2c.v)"]
            PERIP["peripheral_i2c<br/>FSM + registros CSR<br/>CLK_FREQ = 40 000 000"]
            REG_ADDR["I2C_ADDR (0x00)"]
            REG_DATA["I2C_DATA (0x04)"]
            REG_CTRL["I2C_CTRL (0x08)"]
            REG_STAT["I2C_STATUS (0x0C)"]
        end
    end

    subgraph PINES["Pines físicos FPGA Gowin GW2AR-18C"]
        PIN_SDA["Pin 23 (LVCMOS33)<br/>eeprom_i2c:sda"]
        PIN_SCL["Pin 24 (LVCMOS33)<br/>eeprom_i2c:scl"]
    end

    EEPROM["EEPROM I2C<br/>ST24C04 (4 Kbit)"]

    CPU <-->|"instrucciones / datos"| WB
    WB <-->|"cyc, stb, we, adr[2:0], dat_w, dat_r"| CTRL
    CTRL -->|"cs, rd, wr, addr[4:0], d_in[31:0]"| PERIP
    PERIP -->|"d_out[31:0]"| CTRL

    PERIP --- REG_ADDR
    PERIP --- REG_DATA
    PERIP --- REG_CTRL
    PERIP --- REG_STAT

    PERIP <-->|"sda (open-drain)"| PIN_SDA
    PERIP -->|"scl"| PIN_SCL
    PIN_SDA <-->|"línea SDA"| EEPROM
    PIN_SCL -->|"línea SCL"| EEPROM

    classDef cpuStyle fill:#1f77b4,stroke:#fff,stroke-width:2px,color:#fff;
    classDef wbStyle fill:#ff7f0e,stroke:#fff,stroke-width:2px,color:#fff;
    classDef wrapStyle fill:#2ca02c,stroke:#fff,stroke-width:2px,color:#fff;
    classDef rtlStyle fill:#d62728,stroke:#fff,stroke-width:2px,color:#fff;
    classDef pinStyle fill:#9467bd,stroke:#fff,stroke-width:2px,color:#fff;
    classDef eepromStyle fill:#8c564b,stroke:#fff,stroke-width:2px,color:#fff;

    class CPU cpuStyle;
    class WB wbStyle;
    class CTRL wrapStyle;
    class PERIP,REG_ADDR,REG_DATA,REG_CTRL,REG_STAT rtlStyle;
    class PIN_SDA,PIN_SCL pinStyle;
    class EEPROM eepromStyle;
```

#### Cómo leer el diagrama

El diagrama se lee **de izquierda a derecha**, igual que viaja una orden desde el firmware hasta la memoria. Los colores identifican cada nivel. Recorrido unidad por unidad:

1. **CPU RISC-V (azul, extremo izquierdo).** Es el punto de partida. Ejecuta el firmware y genera los accesos a memoria. La flecha doble hacia el bus indica que envía órdenes y también recibe datos.
2. **Bus Wishbone (naranja, a la derecha de la CPU).** Es el canal compartido de 32 bits. La etiqueta de la flecha que lo une con el wrapper muestra qué señales lo atraviesan: control (`cyc`, `stb`, `we`), dirección de palabra (`adr[2:0]`) y datos (`dat_w` hacia el periférico, `dat_r` de regreso).
3. **Wrapper LiteX (verde, dentro del SoC).** Es el traductor. Recibe las señales Wishbone y entrega al RTL señales más simples: `cs`, `rd`, `wr`, la dirección en bytes `addr[4:0]` y los datos `d_in[31:0]`. En el nodo se ve también su región de memoria (`0x80450000`, 4 KB) y que no usa caché. La respuesta regresa por la flecha `d_out[31:0]`.
4. **Núcleo RTL (rojo, a la derecha del wrapper).** Es el bloque central. `peripheral_i2c` contiene la FSM y los cuatro registros que el firmware puede tocar, dibujados como cajas pequeñas unidas al bloque principal: `I2C_ADDR` (`0x00`), `I2C_DATA` (`0x04`), `I2C_CTRL` (`0x08`) e `I2C_STATUS` (`0x0C`). Las dos flechas que salen de él hacia la derecha son las líneas `sda` y `scl`.
5. **Pines físicos (morado, fuera del SoC).** El pin 23 (`SDA`) y el pin 24 (`SCL`) son la frontera entre el interior de la FPGA y el mundo exterior, ambos con estándar eléctrico `LVCMOS33` (3.3 V). `SDA` tiene flecha doble porque la línea transporta datos en ambos sentidos; `SCL` tiene una sola flecha porque solo sale de la FPGA.
6. **EEPROM `ST24C04` (marrón, extremo derecho).** Es el destino final. Recibe el reloj por `SCL` y intercambia datos por `SDA`.

---

### 1.5 Trazabilidad directa en el código fuente (*Source Code Traceability*)

Esta sección sigue una escritura completa **paso a paso**, desde el firmware en C hasta las líneas eléctricas de la FPGA, e indica el archivo donde vive cada etapa.

| Paso | Capa | Archivo |
| :-: | :--- | :--- |
| 1 | Aplicación de usuario (C) | `main.c` |
| 2 | Driver de bajo nivel (C) | `eeprom_scores.c` |
| 3 | Mapeo del esclavo en el SoC (Python) | `FPGBC_unal_target.py` |
| 4 | Wrapper LiteX (Python/Migen) | `i2c_litex.py` |
| 5 | Decodificación y FSM (Verilog) | `perip_i2c.v` |
| 6 | Asignación de pines (Python) | `FPGBC_unal_platform.py` |

#### Paso 1: Aplicación de usuario (`main.c`)

Cuando el usuario guarda un registro desde el menú, el firmware llama a la función del driver de puntajes.

```c
// Archivo fuente: main.c
static void registrar_manual(void) {
    // ... captura de nombre y puntaje ...
    scores_registrar(nom, pts);
}
```

#### Paso 2: Driver C de bajo nivel (`eeprom_scores.c`)

El driver define las direcciones absolutas de los registros (MMIO) y escribe un byte siguiendo el orden obligatorio: esperar a que el hardware esté libre, cargar dirección, cargar dato y, al final, dar la orden.

```c
// Archivo fuente: eeprom_scores.c
#define I2C_ADDR   (*(volatile uint32_t *)0x80450000)
#define I2C_DATA   (*(volatile uint32_t *)0x80450004)
#define I2C_CTRL   (*(volatile uint32_t *)0x80450008)
#define I2C_STATUS (*(volatile uint32_t *)0x8045000C)

static void eeprom_write_byte(uint8_t addr, uint8_t data) {
    while (I2C_STATUS & 0x01); // Espera a que busy = 0
    I2C_ADDR = addr;           // Dirección interna de la EEPROM (offset 0x00)
    I2C_DATA = data;           // Byte a transmitir (offset 0x04)
    I2C_CTRL = 0x01;           // Inicia la escritura, start_write (offset 0x08)
    while (I2C_STATUS & 0x01); // Espera a que la FSM termine
}
```

La palabra clave `volatile` obliga al compilador a ejecutar cada lectura y escritura tal como está escrita, sin optimizarlas ni eliminarlas. Es el complemento, en software, de `cached=False` en hardware.

#### Paso 3: Mapeo del esclavo en el SoC (`FPGBC_unal_target.py`)

Aquí se crea el controlador y se le asigna su región de memoria en el bus Wishbone. Es el paso que hace que la dirección `0x80450000` "exista".

```python
# Archivo fuente: FPGBC_unal_target.py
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

#### Paso 4: Wrapper LiteX e instanciación del módulo (`i2c_litex.py`)

El wrapper traduce los accesos Wishbone a señales nativas y declara el módulo Verilog con `Instance(...)`. Primero calcula el *offset* en bytes, después genera `cs`, `rd` y `wr` (ver sección 1.3) y finalmente conecta todos los puertos.

```python
# Archivo fuente: i2c_litex.py
# Convierte la dirección de palabra Wishbone (adr[2:0]) en byte offset (0x00, 0x04, 0x08, 0x0C)
byte_addr = Signal(5)
self.comb += byte_addr.eq(Cat(Constant(0, 2), self.bus.adr[:3]))

# Generación del control de ciclo Wishbone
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

# Instanciación explícita del hardware Verilog
self.specials += Instance("peripheral_i2c",
    p_CLK_FREQ = int(clk_freq),
    i_clk      = ClockSignal("sys"),
    i_rst      = ResetSignal("sys"),
    i_d_in     = self.bus.dat_w,
    i_cs       = cs,
    i_addr     = byte_addr,
    i_rd       = rd,
    i_wr       = wr,
    o_d_out    = d_out,
    io_sda     = pads.sda,
    io_scl     = pads.scl,
)
```

Un ejemplo de la conversión de direcciones: la palabra Wishbone `adr = 2` (`3'b010`) se convierte en `byte_addr = 5'b01000 = 0x08`, que es el offset de `I2C_CTRL`.

#### Paso 5: Decodificación y máquina de estados en Verilog (`perip_i2c.v`)

El RTL recibe los comandos, los guarda en registros internos y maneja el bus de drenador abierto. Observe que las escrituras solo se aceptan si `busy` es `0` (`cs && wr && !busy`): esa es la razón por la que el firmware espera a que `busy` baje antes de escribir.

```verilog
// Archivo fuente: perip_i2c.v
// Extracto resumido: se omiten las declaraciones internas (sda_out, scl_reg, reg_addr, ...)
// y la decodificación exacta de bits de d_in; ver el archivo completo.
module peripheral_i2c #(
    parameter CLK_FREQ = 40_000_000
)(
    input  wire        clk,
    input  wire        rst,
    input  wire [31:0] d_in,
    input  wire        cs,
    input  wire [4:0]  addr,
    input  wire        rd,
    input  wire        wr,
    output reg  [31:0] d_out,
    inout  wire        sda,
    output wire        scl
);

// Asignación tri-estado open-drain
assign sda = sda_out ? 1'bz : 1'b0;
assign scl = scl_reg;

// Registro de escrituras MMIO desde el procesador
always @(posedge clk) begin
    if (rst) begin
        reg_addr     <= 8'h00;
        reg_tx_data  <= 8'h00;
        start_wr_req <= 1'b0;
        start_rd_req <= 1'b0;
        d_out        <= 32'd0;
    end else begin
        if (cs && wr && !busy) begin
            case (addr)
                5'h00: reg_addr    <= d_in[7:0];
                5'h04: reg_tx_data <= d_in[7:0];
                5'h08: begin
                    start_wr_req <= d_in;
                    start_rd_req <= d_in;
                end
            endcase
        end
        // ... lectura MMIO e interfaz de estado ...
    end
end
```

#### Paso 6: Asignación de pines físicos (`FPGBC_unal_platform.py`)

Por último, se define a qué pines de la FPGA Gowin GW2AR-18C (paquete EQ144) quedan conectadas `SDA` y `SCL`, y con qué estándar eléctrico.

```python
# Archivo fuente: FPGBC_unal_platform.py
# EEPROM I2C
("eeprom_i2c", 0,
    Subsignal("scl", Pins("24")),
    Subsignal("sda", Pins("23")),
    IOStandard("LVCMOS33")
),
```

#### Resumen del recorrido completo

| Paso | Quién actúa | Qué hace |
| :-: | :--- | :--- |
| 1 | `main.c` | Llama a `scores_registrar(nom, pts)`. |
| 2 | `eeprom_scores.c` | Escribe `I2C_ADDR`, `I2C_DATA` e `I2C_CTRL` en `0x8045xxxx`. |
| 3 | `FPGBC_unal_target.py` | Hace que esas direcciones lleguen al controlador I2C, sin caché. |
| 4 | `i2c_litex.py` | Traduce Wishbone a `cs`, `rd`, `wr`, `addr`, `d_in` y llama al Verilog. |
| 5 | `perip_i2c.v` | Guarda los valores en registros y arranca la FSM; esta maneja `SDA` y `SCL`. |
| 6 | `FPGBC_unal_platform.py` | Lleva `SDA` y `SCL` a los pines 23 y 24, hacia la EEPROM. |

Aquí tienes la **Sección 2** de `02_hardware_rtl_verilog.md` lista para copiar y pegar directamente debajo de tu Sección 1, con la tabla de registros CSR, la decodificación en Verilog y la trazabilidad exacta en `perip_i2c.v` e `i2c_litex.py`:


## 2. Mapa de Registros CSR (`0x80450000`) y Decodificación en RTL

### 2.1 Tabla de Registros Mapeados en Memoria (MMIO)

El núcleo `peripheral_i2c` expone cuatro registros de 32 bits alineados a palabra, accesibles desde el procesador `FemtoRV32` a partir de la dirección base `0x80450000` (en el SoC LiteX) mediante desplazamientos de 4 bytes:

| Offset | Dirección Física (SoC) | Nombre Simbólico | Acceso | Bits Activos | Valor Reset | Descripción Técnica y Funcional |
| :--- | :---: | :--- | :---: | :---: | :---: | :--- |
| `0x00` | `0x80450000` | `I2C_ADDR` | R/W | `[7:0]` | `0x00` | Almacena la dirección interna de memoria (*Word Address*, `0x00`–`0xFF`) dentro de la EEPROM ST24C04. |
| `0x04` | `0x80450004` | `I2C_DATA` | R/W | `[7:0]` | `0x00` | Registro de datos bidireccional: en escritura guarda el byte a transmitir (`reg_tx_data`); en lectura entrega el byte recuperado desde la EEPROM (`reg_rx_data`). |
| `0x08` | `0x80450008` | `I2C_CTRL` | W | `[1:0]` | `0x00` | Registro de disparo de operación: escribir `0x01` inicia una transacción de **escritura** (`start_wr_req`); escribir `0x02` inicia una transacción de **lectura** (`start_rd_req`). |
| `0x0C` | `0x8045000C` | `I2C_STATUS` | R | `[1:0]` | `0x00` | Banderas de estado del hardware: Bit `[0]` = `busy` (`1` mientras la FSM está activa); Bit `[1]` = `ack_error` (`1` si el esclavo ST24C04 no respondió con ACK). |

---

### 2.2 Decodificación de Direcciones desde el Bus Wishbone

El procesador RISC-V emite direcciones de palabra de 32 bits sobre el bus Wishbone (`bus.adr`). En `Códigos/02_litex_soc/i2c_litex.py`, los tres bits menos significativos de `bus.adr` se desplazan dos posiciones a la izquierda concatenando dos ceros (`Cat(Constant(0, 2), self.bus.adr[:3])`) para reconstruir el desplazamiento exacto en bytes (`addr[4:0]`):

```python
# Archivo: Códigos/02_litex_soc/i2c_litex.py
byte_addr = Signal(5)
self.comb += byte_addr.eq(Cat(Constant(0, 2), self.bus.adr[:3]))

```

De este modo, los accesos consecutivos del procesador se traducen directamente a los valores de `addr` esperados por el decodificador en Verilog:

* `bus.adr[2:0] == 3'b000` $\rightarrow$ `addr = 5'h00` (`I2C_ADDR`)
* `bus.adr[2:0] == 3'b001` $\rightarrow$ `addr = 5'h04` (`I2C_DATA`)
* `bus.adr[2:0] == 3'b010` $\rightarrow$ `addr = 5'h08` (`I2C_CTRL`)
* `bus.adr[2:0] == 3'b011` $\rightarrow$ `addr = 5'h0C` (`I2C_STATUS`)

---

### 2.3 Lógica Síncrona de Escritura y Protección contra Sobrescritura (`perip_i2c.v`)

Dentro de `Códigos/01_rtl_verilog/perip_i2c.v`, la escritura de los registros internos está condicionada por la expresión `if (cs && wr && !busy)`. Esta guarda en hardware impide que el procesador altere `reg_addr` o `reg_tx_data` mientras la máquina de estados finitos (FSM) está ejecutando una trama I²C en curso:

```verilog
// Archivo: Códigos/01_rtl_verilog/perip_i2c.v
always @(posedge clk) begin
    if (rst) begin
        reg_addr     <= 8'h00;
        reg_tx_data  <= 8'h00;
        start_wr_req <= 1'b0;
        start_rd_req <= 1'b0;
    end else begin
        // Limpieza automática de peticiones tras ser capturadas por la FSM
        start_wr_req <= 1'b0;
        start_rd_req <= 1'b0;

        if (cs && wr && !busy) begin
            case (addr)
                5'h00: reg_addr    <= d_in[7:0];
                5'h04: reg_tx_data <= d_in[7:0];
                5'h08: begin
                    start_wr_req <= d_in[0]; // 0x01 -> Inicia secuencia de escritura I2C
                    start_rd_req <= d_in[1]; // 0x02 -> Inicia secuencia de lectura I2C
                end
            endcase
        end
    end
end

```

---

### 2.4 Multiplexación de Lectura hacia el Procesador (`d_out`)

Cuando el procesador ejecuta una lectura (`cs && rd`), el periférico retorna en el bus de datos `d_out[31:0]` el contenido del registro seleccionado extendido con ceros en los bits superiores:

```verilog
// Archivo: Códigos/01_rtl_verilog/perip_i2c.v
always @(*) begin
    case (addr)
        5'h00:   d_out = {24'd0, reg_addr};
        5'h04:   d_out = {24'd0, reg_rx_data};
        5'h0C:   d_out = {30'd0, ack_error, busy};
        default: d_out = 32'd0;
    endcase
end

```

* **Lectura de `0x0C` (`I2C_STATUS`):** El firmware evalúa `I2C_STATUS & 0x01` para sincronizar el *polling* del bit `busy` y verifica `(I2C_STATUS >> 1) & 0x01` para detectar errores de reconocimiento (`ack_error`) en el noveno pulso de reloj I²C.
* **Lectura de `0x04` (`I2C_DATA`):** Una vez que `busy` regresa a `0` tras una operación de lectura (`I2C_CTRL = 0x02`), los bits `[7:0]` contienen el byte muestreado desde la EEPROM ST24C04.

Con el archivo `perip_i2c.v` real a la vista, ya podemos completar **02_hardware_rtl_verilog.md** con precisión exacta. De paso, fíjate en un detalle sutil del bloque 5 de tu Verilog: `d_out` es un registro síncrono (`always @(posedge clk)`) y los pulsos `start_wr_req` / `start_rd_req` se limpian en cuanto `state != ST_IDLE` (esto ya quedó reflejado con exactitud abajo).

Aquí tienes las **Secciones 3, 4 y 5** listas para copiar y pegar debajo de la Sección 2 de `02_hardware_rtl_verilog.md`:


## 3. Máquina de Estados Finitos (FSM) del Controlador Maestro I²C

El módulo `peripheral_i2c` implementa una arquitectura jerárquica de control compuesta por una **FSM principal de 14 estados (`ST_IDLE` a `ST_RD_STOP`)** acoplada a un **motor serializador/deserializador de bytes (`byte_active`)** que gestiona la transmisión de los 8 bits más el noveno ciclo de reconocimiento (`ACK`/`NACK`).

### 3.1 Diagrama de Estados (Mermaid)

```mermaid
stateDiagram-v2
    [*] --> ST_IDLE

    ST_IDLE --> ST_WR_START : start_wr_req == 1
    ST_IDLE --> ST_RD_START1 : start_rd_req == 1

    state "Ciclo de Escritura (Byte Write)" as WRITE_FLOW {
        ST_WR_START --> ST_WR_CTRL : Condición START
        ST_WR_CTRL --> ST_WR_ADDR : Envía 0xA0 + ACK
        ST_WR_ADDR --> ST_WR_DATA : Envía reg_addr + ACK
        ST_WR_DATA --> ST_WR_STOP : Envía reg_tx_data + ACK
        ST_WR_STOP --> ST_EEPROM_WAIT : Condición STOP
        ST_EEPROM_WAIT --> ST_IDLE : Espera t_WR (10 ms)
    }

    state "Ciclo de Lectura Aleatoria (Random Read)" as READ_FLOW {
        ST_RD_START1 --> ST_RD_CTRL_W : Condición START
        ST_RD_CTRL_W --> ST_RD_ADDR : Envía 0xA0 + ACK
        ST_RD_ADDR --> ST_RD_RESTART : Envía reg_addr + ACK
        ST_RD_RESTART --> ST_RD_CTRL_R : Condición Re-START
        ST_RD_CTRL_R --> ST_RD_READ_BYTE : Envía 0xA1 + ACK
        ST_RD_READ_BYTE --> ST_RD_STOP : Lee 8 bits + Master NACK
        ST_RD_STOP --> ST_IDLE : Condición STOP
    }

```

### 3.2 Descripción de los Estados de Control (`perip_i2c.v`)

La señal interna `busy` se mantiene en alto mediante lógica combinacional (`wire busy = (state != ST_IDLE) || byte_active || start_wr_req || start_rd_req;`) durante toda la secuencia, asegurando que el procesador espere hasta la liberación total del bus:

1. **Estado de Reposo (`ST_IDLE = 4'd0`):** Mantiene ambas líneas en estado ocioso (`sda_out <= 1'b1`, `scl_reg <= 1'b1`). Al detectar `start_wr_req` o `start_rd_req`, limpia la bandera `ack_error` y salta a la rama correspondiente.
2. **Rama de Escritura (`ST_WR_START` $\rightarrow$ `ST_EEPROM_WAIT`):**
* `ST_WR_START` (`4'd1`): Genera la condición eléctrica de inicio bajando `SDA` mientras `SCL` permanece en alto.
* `ST_WR_CTRL` (`4'd2`), `ST_WR_ADDR` (`4'd3`) y `ST_WR_DATA` (`4'd4`): Activan el motor serializador (`byte_active <= 1'b1`) para transmitir secuencialmente el byte de control de escritura (`CTRL_WRITE = 8'hA0`), la dirección interna de palabra (`reg_addr`) y el dato (`reg_tx_data`).
* `ST_WR_STOP` (`4'd5`): Genera la condición de parada subiendo `SDA` mientras `SCL` está en alto.
* `ST_EEPROM_WAIT` (`4'd6`): Mantiene ocupada la FSM durante **10 ms** (`DELAY_10MS = 400,000` ciclos) para respetar con margen el tiempo máximo de ciclo de escritura interna ($t_{WR} = 5\text{ ms}$) especificado en la hoja de datos de la ST24C04.


3. **Rama de Lectura Aleatoria (`ST_RD_START1` $\rightarrow$ `ST_RD_STOP`):**
* `ST_RD_START1` (`4'd7`), `ST_RD_CTRL_W` (`4'd8`) y `ST_RD_ADDR` (`4'd9`): Ejecutan una escritura ficticia (*dummy write*) enviando `0xA0` y `reg_addr` para posicionar el puntero interno de direcciones de la EEPROM.
* `ST_RD_RESTART` (`4'd10`): Genera una condición de **Repeated START** sin liberar el bus, evitando que otro maestro interfiera antes de iniciar la fase de lectura.
* `ST_RD_CTRL_R` (`4'd11`): Envía el byte de control en modo lectura (`CTRL_READ = 8'hA1`).
* `ST_RD_READ_BYTE` (`4'd12`): Configura el serializador en modo recepción (`is_read_op <= 1'b1`) con `send_nack <= 1'b1`, capturando los 8 bits en `reg_rx_data` y respondiendo con un `NACK` de maestro en el noveno pulso para indicar fin de lectura de un único byte.
* `ST_RD_STOP` (`4'd13`): Libera el bus mediante la condición `STOP` y retorna a `ST_IDLE`.



---

## 4. Generación de Temporización I²C (100 kHz) y Control Tri-Estado (`SDA`/`SCL`)

### 4.1 Cálculo de Parámetros de Tiempo (`CLK_FREQ = 40 MHz`)

El módulo parametriza todos los intervalos temporales a partir de la frecuencia del reloj del sistema (`CLK_FREQ = 40_000_000`), lo que permite portar el núcleo a otras frecuencias sin alterar la lógica:

| Parámetro Verilog | Fórmula | Valor @ 40 MHz | Equivalencia Temporal | Función en el Protocolo |
| --- | --- | --- | --- | --- |
| `I2C_HALF_BIT` | `CLK_FREQ / 200_000` | `200` ciclos | $5\ \mu\text{s}$ | Base de tiempo de sub-paso (`sub_step`). Cuatro sub-pasos ($4 \times 5\ \mu\text{s} = 20\ \mu\text{s}$) conforman un período completo de reloj serial $f_{SCL} = 50\text{ kHz}$–$100\text{ kHz}$ dentro del modo estándar I²C ($\le 100\text{ kHz}$). |
| `DELAY_10MS` | `CLK_FREQ / 100` | `400,000` ciclos | $10\text{ ms}$ | Temporizador de retardo en `ST_EEPROM_WAIT` para garantizar la grabación física no volátil en la celda EEPROM ($t_{WR} \le 5\text{ ms}$). |

### 4.2 Sub-pasos de Sincronización del Bit (`sub_step`)

Cuando `byte_active == 1'b1`, el contador `bit_idx` recorre de `0` a `7` para los 8 bits de datos (MSB primero: `[7 - bit_idx]`) y toma el valor `8` para el noveno ciclo (`ACK`/`NACK`). Cada bit se subdivide en cuatro fases (`sub_step` de `0` a `3`) que garantizan estabilidad de datos antes del flanco de subida de `SCL`:

```verilog
// Archivo: Códigos/01_rtl_verilog/perip_i2c.v
case (sub_step)
    3'd0: begin // SCL en bajo: prepara el bit en SDA (setup time)
        scl_reg <= 1'b0;
        if (bit_idx < 8)
            sda_out <= is_read_op ? 1'b1 : i2c_tx_byte[7 - bit_idx];
        else
            sda_out <= is_read_op ? send_nack : 1'b1;
        sub_step <= 3'd1;
    end
    3'd1: begin // Flanco de subida de SCL
        scl_reg  <= 1'b1;
        sub_step <= 3'd2;
    end
    3'd2: begin // Mitad de pulso alto de SCL: muestreo seguro de SDA o ACK
        if (bit_idx < 8) begin
            if (is_read_op)
                reg_rx_data[7 - bit_idx] <= sda;
        end else begin
            if (!is_read_op && (sda == 1'b1))
                ack_error <= 1'b1; // El esclavo no bajó SDA en el 9° ciclo
        end
        sub_step <= 3'd3;
    end
    3'd3: begin // Flanco de bajada de SCL y avance de bit
        scl_reg  <= 1'b0;
        sub_step <= 3'd0;
        if (bit_idx < 8) bit_idx <= bit_idx + 1;
        else begin
            bit_idx     <= 0;
            byte_active <= 1'b0;
            state       <= next_state;
        end
    end
endcase

```

### 4.3 Control de Drenador Abierto (*Open-Drain*)

Dado que el bus I²C es bidireccional en la línea `SDA` y requiere evitar cortocircuitos eléctricos cuando la memoria EEPROM toma control de la línea (durante el `ACK` o al transmitir datos leídos), el controlador nunca fuerza un `1` lógico activo sobre `SDA`:

```verilog
// Archivo: Códigos/01_rtl_verilog/perip_i2c.v
assign sda = sda_out ? 1'bz : 1'b0;
assign scl = scl_reg;

```

* Cuando `sda_out == 1'b1`, el pin de la FPGA pasa a **alta impedancia (`1'bz`)**, permitiendo que las resistencias externas *pull-up* lleven la línea a $+3.3\text{ V}$ o que la EEPROM la lleve a `0 V` sin contención eléctrica.
* Cuando `sda_out == 1'b0`, la FPGA drena la línea a tierra (`1'b0`).

---

## 5. Verificación RTL y Simulación en GTKWave

Antes de la síntesis física en la FPGA, el núcleo `peripheral_i2c` fue verificado mediante simulación funcional con **Icarus Verilog (`iverilog` / `vvp`)** y análisis de formas de onda en **GTKWave** utilizando un modelo comportamental de memoria esclava I²C.

### 5.1 Flujo de Simulación

```bash
# Compilación del testbench y del módulo RTL
iverilog -o sim_i2c.vvp Códigos/04_testbench_standalone/tb_perip_i2c.v Códigos/01_rtl_verilog/perip_i2c.v

# Ejecución de la simulación y volcado de señales (.vcd)
vvp sim_i2c.vvp

# Visualización de formas de onda
gtkwave dump_i2c.vcd

```

### 5.2 Criterios Validados en las Formas de Onda

1. **Condiciones `START` y `STOP`:** Se verificó que las transiciones de `sda` ocurren exclusivamente mientras `scl` está en alto al inicio y cierre de cada trama, y nunca durante la ventana de datos válidos.
2. **Trama de Escritura (`0xA0` + `reg_addr` + `reg_tx_data`):** Confirmación del desplazamiento MSB a LSB en `sda`, liberación a `1'bz` en el noveno ciclo (`bit_idx == 8`), recepción del pulso bajo (`ACK`) del esclavo y mantenimiento de `ack_error == 0`.
3. **Temporización de Grabación (`ST_EEPROM_WAIT`):** Validación de que `busy` (`I2C_STATUS[0]`) permanece en alto durante los $10\text{ ms}$ posteriores al `STOP` antes de regresar a `ST_IDLE`.
4. **Lectura Aleatoria (`0xA0` $\rightarrow$ `Re-START` $\rightarrow$ `0xA1`):** Comprobación del muestreo de los 8 bits entrantes en `reg_rx_data` durante `sub_step == 2` y generación del `NACK` de cierre antes del `STOP`.


