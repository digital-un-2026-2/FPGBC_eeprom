# Hardware RTL Verilog: Controlador Maestro I2C

Esta sección describe el Hardware RTL que permite a la consola FPGBC **guardar datos de forma permanente** (por ejemplo, los puntajes de los jugadores) en una memoria EEPROM externa.

## Sección 1: Arquitectura General, Conexión al Bus del SoC

### 1.1 Visión general del subsistema

El subsistema de almacenamiento no volátil del FPGBC es un **controlador maestro I2C** integrado dentro de un System-on-Chip (SoC) que se sintetiza en la FPGA Gowin GW2AR-18C. Su función es dar **persistencia de datos** conectando el procesador con la memoria EEPROM externa `ST24C04`.


El sistema se organiza en cinco niveles encadenados. Cada uno puede enviar y recibir información del siguiente:

| # | Nivel | Archivo / Identificador | Función |
| :-: | :--- | :--- | :--- |
| 1 | **Procesador RISC-V** | `FemtoRV32` (variante `FemtoRVIntermissumIRQ`) | Ejecuta el firmware. Opera a **40 MHz** (`sys_clk_freq`), reloj que genera el PLL interno `GW2APLL` a partir del oscilador de la tarjeta (pin `11`). |
| 2 | **Bus del sistema** | Wishbone | Bus síncrono de 32 bits. Transporta las peticiones de lectura y escritura con las señales de control `cyc`, `stb`, `we`, la dirección y los datos `dat_w` / `dat_r`. |
| 3 | **Wrapper LiteX** | `I2CEEPROMController` (`i2c_litex.py`) | Módulo Migen/Python que hace de puente entre Wishbone y el periférico. Convierte la dirección de palabra en un *offset* de 5 bits (`byte_addr`) e instancia el módulo Verilog. |
| 4 | **Núcleo RTL Verilog** | `peripheral_i2c` (`perip_i2c.v`) | Contiene los registros mapeados en memoria (CSR), la FSM que genera el protocolo I2C a **50 kHz** (ver §4.1) y los buffers de drenador abierto (*open-drain*). |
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

- **`sda` es de drenador abierto.** El módulo solo puede *bajar* la línea a `0` o *soltarla* (`1'bz`, alta impedancia). Nunca fuerza un `1`. Quien la sube a `1` es una resistencia *pull-up* externa, como exige el estándar I2C. Así, el maestro y la EEPROM pueden compartir la misma línea sin cortocircuitarse. 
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


## 2. Mapa de registros CSR (`0x80450000`) y cómo los decodifica el RTL

### 2.1 Los cuatro registros

Desde el punto de vista del firmware, el controlador I2C es solo **cuatro "casillas" de memoria**. El procesador escribe y lee en ellas con `sw` y `lw` como si fueran RAM, pero cada casilla está conectada a hardware.

| Offset | Dirección (SoC) | Nombre | Acceso | Bits útiles | Qué hace |
| :-: | :---: | :--- | :-: | :-: | :--- |
| `0x00` | `0x80450000` | `I2C_ADDR` | R/W | `[7:0]` | Dirección **dentro** de la EEPROM (`0x00`–`0xFF`) donde se escribe o de donde se lee. Se guarda en `reg_addr`. |
| `0x04` | `0x80450004` | `I2C_DATA` | R/W | `[7:0]` | Al **escribir** guarda el byte que se enviará (`reg_tx_data`). Al **leer** devuelve el último byte recibido de la EEPROM (`reg_rx_data`). Son dos registros distintos que comparten dirección. |
| `0x08` | `0x80450008` | `I2C_CTRL` | solo W | `[1:0]` | El "botón de arranque". Bit 0 = `start_wr_req` (iniciar escritura), bit 1 = `start_rd_req` (iniciar lectura). Se **auto-limpia**: no hay que volver a ponerlo en 0. Si se lee, devuelve `0`. |
| `0x0C` | `0x8045000C` | `I2C_STATUS` | solo R | `[1:0]` | Bit 0 = `busy` (la FSM está trabajando). Bit 1 = `ack_error` (la EEPROM no contestó con ACK en algún byte). |

> **Analogía.** Es la ventanilla de un banco: `I2C_ADDR` es el número de casilla, `I2C_DATA` es lo que se deposita, `I2C_CTRL` es el timbre y `I2C_STATUS` es el letrero de "ocupado / libre".

### 2.2 De la dirección Wishbone al `addr` del Verilog

El bus Wishbone numera por **palabras** de 4 bytes y el RTL trabaja con **bytes**. El wrapper (`i2c_litex.py`) hace la conversión pegando dos ceros a la derecha, que equivale a multiplicar por 4:

```python
# i2c_litex.py
byte_addr = Signal(5)
self.comb += byte_addr.eq(Cat(Constant(0, 2), self.bus.adr[:3]))
```

| `bus.adr[2:0]` | `addr` (5 bits) | Registro |
| :-: | :-: | :--- |
| `3'b000` | `5'h00` | `I2C_ADDR` |
| `3'b001` | `5'h04` | `I2C_DATA` |
| `3'b010` | `5'h08` | `I2C_CTRL` |
| `3'b011` | `5'h0C` | `I2C_STATUS` |

### 2.3 Escritura desde la CPU (bloque 5 de `perip_i2c.v`)

```verilog
always @(posedge clk) begin
    if (rst) begin
        reg_addr <= 8'h00;  reg_tx_data <= 8'h00;
        start_wr_req <= 1'b0;  start_rd_req <= 1'b0;  d_out <= 32'd0;
    end else begin
        // (a) los pulsos de arranque se borran cuando la FSM ya salió de IDLE
        if (state != ST_IDLE) begin
            start_wr_req <= 1'b0;
            start_rd_req <= 1'b0;
        end
        // (b) escritura de registros: SOLO si el controlador no está ocupado
        if (cs && wr && !busy) begin
            case (addr)
                5'h00: reg_addr    <= d_in[7:0];
                5'h04: reg_tx_data <= d_in[7:0];
                5'h08: begin
                    start_wr_req <= d_in[0];
                    start_rd_req <= d_in[1];
                end
            endcase
        end
        ...
```

Hay tres decisiones de diseño en estas líneas:

1. **`!busy` protege la transacción en curso.** Si la CPU escribiera `I2C_ADDR` a mitad de una trama, cambiaría la dirección que se está enviando. Con esta guarda, las escrituras que llegan con `busy = 1` **se pierden en silencio**. Por eso el firmware hace primero `while (I2C_STATUS & 1);`.
2. **`start_*_req` se queda en 1 hasta que la FSM lo "recoge"** (cuando `state` deja de ser `ST_IDLE`), no un solo ciclo. Así la FSM nunca se pierde un arranque, aunque tarde un ciclo en reaccionar.
3. **`busy` incluye `start_wr_req || start_rd_req`.** Entre la escritura de `I2C_CTRL` y el cambio de estado hay un par de ciclos. Si `busy` no cubriera ese hueco, el firmware podría leer `busy = 0` justo después de dar la orden y pensar que ya terminó.

### 2.4 Lectura hacia la CPU

```verilog
        if (cs && rd) begin
            case (addr)
                5'h00:   d_out <= {24'd0, reg_addr};
                5'h04:   d_out <= {24'd0, reg_rx_data};
                5'h08:   d_out <= 32'd0;
                5'h0C:   d_out <= {30'd0, ack_error, busy};
                default: d_out <= 32'd0;
            endcase
        end else begin
            d_out <= 32'd0;
        end
```

`d_out` es un **registro** (se actualiza en el flanco de reloj), no lógica combinacional. Entonces el dato llega **un ciclo después** de `rd`. Eso encaja con el wrapper: `ack` también se registra, así que la CPU recibe el `ack` justo cuando `d_out` ya tiene el valor. Cuando no hay lectura, `d_out` vuelve a `0`.

### 2.5 Figura 1: la CPU carga los registros y la FSM arranca

![Fig. 1 CPU escribe registros](Imagenes/rtl/01_cpu_escribe_registros.png)

**Qué hay en cada fila (de arriba a abajo)**

* `clk`: reloj de 40 MHz. Cada periodo mide 25 ns.
* `cs`, `wr`: la "petición" de la CPU. Cada escritura es un pulso de 1 ciclo (así lo fabrica el wrapper).
* `addr`, `d_in`: a qué registro y qué valor. En la simulación conservan el último valor entre pulsos porque el testbench no los borra. Lo que manda es `cs && wr`.
* `reg_addr`, `reg_tx_data`: los registros internos que van capturando.
* `start_wr_req`, `busy`, `state`: el arranque de la FSM.

**Cómo leerla (izquierda → derecha)**

1. Primer pulso: `addr = 0x0`, `d_in = 0x10`. Un ciclo después `reg_addr` pasa de `0x00` a `0x10`.
2. Segundo pulso: `addr = 0x4`, `d_in = 0xA7`. `reg_tx_data` pasa a `0xA7`.
3. Tercer pulso: `addr = 0x8`, `d_in = 0x1`. `start_wr_req` sube a 1 y `busy` sube **en el mismo instante** (porque `busy` incluye `start_wr_req`).
4. Un ciclo más tarde la FSM ve el pedido y `state` pasa de `0 IDLE` a `1 WR_START`. Después `start_wr_req` baja solo, porque `state != ST_IDLE`.

---

---

## 3. La máquina de estados: una FSM y un serializador 

### 3.1 La idea central

Mandar un byte por I2C exige 9 pulsos de reloj (8 bits más el ACK). Si la FSM tuviera un estado por cada pulso, serían decenas de estados.

**Cómo se entregan el trabajo (esto es lo que muestra la Figura 6):**

1. En un estado como `ST_WR_ADDR`, la FSM ejecuta **una sola vez** `i2c_tx_byte <= reg_addr; next_state <= ST_WR_DATA; byte_active <= 1`.
2. Desde el siguiente ciclo manda el serializador. `state` **no cambia** en todo el byte (180 µs).
3. Al terminar el noveno pulso, el serializador hace `state <= next_state` y `byte_active <= 0`.

### 3.2 Figura 6: el relevo entre estados

![Fig. 6 Transición 3 a 4](Imagenes/rtl/06_transicion_estado_3_a_4.png)

### 3.3 Diagrama de estados

```mermaid
stateDiagram-v2
    [*] --> ST_IDLE
    ST_IDLE --> ST_WR_START : start_wr_req
    ST_IDLE --> ST_RD_START1 : start_rd_req

    ST_WR_START --> ST_WR_CTRL : START hecho
    ST_WR_CTRL --> ST_WR_ADDR : byte 0xA0 + ACK
    ST_WR_ADDR --> ST_WR_DATA : byte reg_addr + ACK
    ST_WR_DATA --> ST_WR_STOP : byte reg_tx_data + ACK
    ST_WR_STOP --> ST_EEPROM_WAIT : STOP hecho
    ST_EEPROM_WAIT --> ST_IDLE : 10 ms

    ST_RD_START1 --> ST_RD_CTRL_W : START hecho
    ST_RD_CTRL_W --> ST_RD_ADDR : byte 0xA0 + ACK
    ST_RD_ADDR --> ST_RD_RESTART : byte reg_addr + ACK
    ST_RD_RESTART --> ST_RD_CTRL_R : Re-START hecho
    ST_RD_CTRL_R --> ST_RD_READ_BYTE : byte 0xA1 + ACK
    ST_RD_READ_BYTE --> ST_RD_STOP : 8 bits + NACK
    ST_RD_STOP --> ST_IDLE : STOP hecho
```

**Cómo leerlo.** Sale un único camino de `ST_IDLE` hacia arriba (escritura, 6 estados) o hacia abajo (lectura, 7 estados) y todos regresan a `ST_IDLE`. Si dos peticiones llegan juntas (`I2C_CTRL = 0x03`), gana la escritura porque el `if` la evalúa primero.

### 3.4 Qué hace cada estado y cuánto dura

Todos los tiempos son a 40 MHz, con el reloj I2C que genera el RTL (50 kHz, ver §4.1). Se midieron en la simulación.

| # | Estado | Qué hace en los pines | Duración |
| :-: | :--- | :--- | :-: |
| 0 | `ST_IDLE` | `SDA = SCL = 1` (soltados). Espera `start_*_req`. Al aceptar, borra `ack_error`. | — |
| 1 | `ST_WR_START` | **START:** SDA baja con SCL alto; luego baja SCL. | 15 µs |
| 2 | `ST_WR_CTRL` | Envía `0xA0` (dirección de la EEPROM + bit 0 = escritura). | 180 µs |
| 3 | `ST_WR_ADDR` | Envía `reg_addr` (a qué casilla escribir). | 180 µs |
| 4 | `ST_WR_DATA` | Envía `reg_tx_data` (el dato). | 180 µs |
| 5 | `ST_WR_STOP` | **STOP:** SDA sube con SCL alto. | 15 µs |
| 6 | `ST_EEPROM_WAIT` | Bus libre; `busy` sigue en 1 mientras la EEPROM graba. | 10 ms |
| 7 | `ST_RD_START1` | START (igual que el 1). | 15 µs |
| 8 | `ST_RD_CTRL_W` | Envía `0xA0` ("voy a escribir", solo para fijar la dirección). | 180 µs |
| 9 | `ST_RD_ADDR` | Envía `reg_addr`: el puntero interno de la EEPROM queda ahí. | 180 µs |
| 10 | `ST_RD_RESTART` | **Re-START:** nuevo START sin haber liberado el bus. | 20 µs |
| 11 | `ST_RD_CTRL_R` | Envía `0xA1` (dirección + bit 0 = lectura). | 180 µs |
| 12 | `ST_RD_READ_BYTE` | La EEPROM maneja SDA; la FPGA muestrea 8 bits en `reg_rx_data` y contesta **NACK**. | 180 µs |
| 13 | `ST_RD_STOP` | STOP. | 15 µs |

**Por qué la lectura empieza con una "escritura falsa".** La EEPROM no sabe de qué casilla quieres leer, así que primero se le dice la dirección (estados 8 y 9, igual que en una escritura pero sin dato). Después se cambia a modo lectura con el Re-START y `0xA1`. El Re-START (sin STOP intermedio) mantiene el bus ocupado para que nadie más lo use entre medio.

**`busy`** se define en una línea y cubre todo eso:

```verilog
wire busy = (state != ST_IDLE) || byte_active || start_wr_req || start_rd_req;
```

### 3.5 Figura 2: la trama de escritura completa

![Fig. 2 Trama de escritura completa](Imagenes/rtl/02_trama_escritura_completa.png)

**Qué hay en cada fila:** `scl` y `sda` son los dos pines físicos. En `sda`, el **verde** es el nivel que impone la FPGA (o la resistencia pull-up) y el **naranja** es una EEPROM que baja la línea. `state` muestra la fase, `byte_active` y `bit_idx` el serializador, `busy` y `ack_error` lo que vería el firmware.

**Cómo leerla (izquierda → derecha)**

1. **START** (≈0,9–15,9 µs): `sda` cae mientras `scl` está en alto. Es la señal para que la EEPROM empiece a escuchar.
2. **`0xA0`**, **`0x10`** y **`0xA7`**: tres bloques de 180 µs. En cada uno `bit_idx` cuenta de 0 a 8 y `byte_active` se queda en 1.
3. Al final de cada bloque aparece un **pulso naranja** en `sda`. Es el ACK: la EEPROM baja la línea en el noveno pulso. Son 3 bytes, 3 ACK.
4. **STOP**: `sda` sube con `scl` en alto. La trama completa dura unos 570 µs. Lo que viene después (los 10 ms de espera) está en la Figura 7b.
5. `busy` sube al principio y no baja en toda la ventana. `ack_error` permanece en 0.

### 3.6 Figura 10: la trama de lectura completa

![Fig. 10 Trama de lectura completa](Imagenes/rtl/10_trama_lectura_completa.png)

Es la misma idea con dos diferencias: hay un **Re-START** en la mitad (entre `0x10` y `0xA1`) y el último byte lo maneja la EEPROM. Mientras `bit_idx` recorre el byte leído, `reg_rx_data` se va llenando de a un bit hasta quedar en `0xA7`. La trama dura unos 770 µs y no hay espera de 10 ms porque leer no graba nada.

---

---

## 4. Temporización I2C y control de los pines `SDA` / `SCL`

### 4.1 De 40 MHz a la velocidad del bus

```verilog
localparam DELAY_10MS   = CLK_FREQ / 100;      // 400 000 ciclos  = 10 ms
localparam I2C_HALF_BIT = CLK_FREQ / 200_000;  // 200 ciclos      = 5 µs
```

| Parámetro | Valor @ 40 MHz | Tiempo | Para qué sirve |
| :--- | :-: | :-: | :--- |
| `I2C_HALF_BIT` | 200 ciclos | 5 µs | Duración de **un sub-paso**. Todo el protocolo se mide en múltiplos de esto. |
| `DELAY_10MS` | 400 000 ciclos | 10 ms | Espera de `ST_EEPROM_WAIT` tras un STOP de escritura. |

**Cuánto vale realmente la frecuencia de SCL.** Cada bit se reparte en **cuatro sub-pasos** (§4.2), de 5 µs cada uno:

> 4 sub-pasos × 5 µs = **20 µs por bit** → f<sub>SCL</sub> = 1 / 20 µs = **50 kHz**

En la simulación se midieron **20 µs** entre dos flancos de subida consecutivos de `scl`. Los comentarios de `perip_i2c.v` dicen "100 kHz", pero lo que genera el RTL es **50 kHz**, que sigue dentro de la norma I2C (modo estándar, máximo 100 kHz) y la EEPROM lo acepta sin problema. Para llegar a 100 kHz bastaría con `I2C_HALF_BIT = CLK_FREQ / 400_000` (100 ciclos = 2,5 µs).

**Por qué 10 ms.** Después del STOP, la EEPROM graba internamente y no contesta nada durante ese tiempo (t<sub>WR</sub>). El diseño no consulta a la EEPROM: simplemente espera un tiempo fijo, 10 ms, que debe ser mayor o igual al t<sub>WR</sub> máximo del datasheet de la ST24C04. Conviene confirmar ese valor en tu hoja de datos (versiones anteriores del documento decían 5 ms).

Con esto, los tiempos de cada fase salen por multiplicación:

| Fase | Sub-pasos | Tiempo |
| :--- | :-: | :-: |
| START / STOP | 3 | 15 µs |
| Re-START | 4 | 20 µs |
| 1 byte (8 bits + ACK) | 9 × 4 = 36 | 180 µs |
| Escritura completa (START + 3 bytes + STOP) | | ≈ 570 µs, más 10 ms de espera |
| Lectura aleatoria (START + 2 bytes + Re-START + 2 bytes + STOP) | | ≈ 770 µs |

### 4.2 Un bit por dentro: los cuatro sub-pasos

El serializador usa un contador (`timer`) que cuenta hasta `I2C_HALF_BIT`. Cada vez que termina, ejecuta **una** rama del `case (sub_step)` y pasa a la siguiente.

```verilog
case (sub_step)
    3'd0: begin  scl_reg <= 1'b0;                                // asegura SCL abajo
                 if (bit_idx < 8) sda_out <= is_read_op ? 1'b1 : i2c_tx_byte[7 - bit_idx];
                 else             sda_out <= is_read_op ? send_nack : 1'b1;
                 sub_step <= 3'd1;  end
    3'd1: begin  scl_reg <= 1'b1;  sub_step <= 3'd2;  end        // SCL sube
    3'd2: begin  /* muestreo de SDA, ver abajo */  sub_step <= 3'd3;  end
    3'd3: begin  scl_reg <= 1'b0;  sub_step <= 3'd0;             // SCL baja y se avanza de bit
                 if (bit_idx < 8) bit_idx <= bit_idx + 1;
                 else begin bit_idx <= 0; byte_active <= 1'b0; state <= next_state; end  end
endcase
```

> **Ojo con la lectura de las ondas.** Cada rama se ejecuta **al final** de los 5 µs en que `sub_step` tiene ese valor. Por eso, en la Figura 3, el cambio de `sda` aparece cuando `sub_step` **pasa** de `000` a `001`, y no mientras vale `000`.

### 4.3 Figura 3: anatomía de un bit

![Fig. 3 Anatomía de un bit](Imagenes/rtl/03_anatomia_de_un_bit.png)

**Qué hay en cada fila:** `scl` (el reloj), `sda_out` (lo que el RTL pide: `1` = "suelto la línea"), `sda` (el nivel real en el pin), `sub_step` y `bit_idx`. Aquí se ve el bit 2 de `0xA0` (que vale 1), justo después del bit 1 (que vale 0).

**Cómo leerla (izquierda → derecha)**

1. **Flanco de bajada de SCL** (≈55,9 µs, fin del `case 3` del bit anterior). `bit_idx` pasa de 1 a 2.
2. **5 µs de espera** con SCL abajo.
3. **`case 0`** (≈60,9 µs): con SCL todavía abajo, el RTL pone en `sda_out` el bit nuevo (`i2c_tx_byte[7 - 2] = 1`). Es el momento seguro para cambiar SDA, porque la EEPROM solo mira SDA cuando SCL está arriba.
4. **`case 1`** (≈65,9 µs): `scl_reg ← 1`. SCL sube y la EEPROM empieza a leer SDA.
5. **`case 2`** (≈70,9 µs): mitad del pulso alto. Es el punto más estable para **leer** SDA (lo usa la lectura y la comprobación del ACK).
6. **`case 3`** (≈75,9 µs): SCL baja, `bit_idx` pasa a 3 y se repite todo para el siguiente bit.

La regla que se cumple siempre: **SDA solo cambia mientras SCL está abajo.** La única excepción son START y STOP (§4.5).

### 4.4 Control de drenador abierto y quién maneja SDA

```verilog
assign sda = sda_out ? 1'bz : 1'b0;
assign scl = scl_reg;
```

La FPGA solo puede **bajar** `SDA` o **soltarla** (`1'bz`, alta impedancia). Quien la sube es la resistencia pull-up. Así, cuando la EEPROM quiere hablar, la FPGA simplemente suelta la línea y no hay cortocircuito. *Analogía:* varias personas jalan la misma cuerda hacia abajo; un resorte la sube cuando nadie jala.

| Momento | Quién maneja SDA | Cómo se ve en `sda_out` / `sda` |
| :--- | :--- | :--- |
| Bits 0–7 de un byte enviado | FPGA | `sda_out` = el bit, `sda` lo sigue |
| Bit 8 (ACK) de un byte enviado | EEPROM | `sda_out = 1` (suelta); la EEPROM baja `sda` a 0 |
| Bits 0–7 de un byte leído | EEPROM | `sda_out = 1`; `sda` = lo que ponga la EEPROM |
| Bit 8 de un byte leído | FPGA | `sda_out = send_nack = 1` (NACK) |

**Figura 4: ACK correcto.**

![Fig. 4 ACK correcto](Imagenes/rtl/04_ack_correcto.png)

1. En la franja naranja (`bit_idx = 8`) el RTL pone `sda_out = 1`, o sea, **suelta** SDA. Esto pasa en el `case 0` de ese noveno bit.
2. La EEPROM baja `sda` a 0 (línea naranja en el pin: `sda_out = 1` pero `sda = 0`).
3. En `case 2` el RTL lee `sda`. Como vale 0, **no** pone `ack_error`. En la última fila, `ack_error` sigue en 0.
4. Al final del noveno pulso, la EEPROM suelta la línea y `state` avanza (`2 WR_CTRL → 3 WR_ADDR`).

**Figura 5: sin ACK (la EEPROM no está o no contesta).**

![Fig. 5 Sin ACK](Imagenes/rtl/05_ack_ausente_error.png)

1. Igual que antes, la FPGA suelta SDA en el noveno pulso.
2. Nadie la baja: la pull-up la deja en 1.
3. En `case 2` el RTL ve `sda == 1` y ejecuta `ack_error <= 1`.
4. Observación importante: **la FSM no se detiene.** Sigue enviando los demás bytes y espera los 10 ms. `ack_error` queda en 1 hasta la siguiente operación (la FSM lo limpia cuando acepta una nueva petición en `ST_IDLE`) y el firmware lo ve en `I2C_STATUS[1]`.

```verilog
// case 2 del serializador
if (bit_idx < 8) begin
    if (is_read_op) reg_rx_data[7 - bit_idx] <= sda;      // leer un bit de dato
end else begin
    if (!is_read_op && (sda == 1'b1)) ack_error <= 1'b1;  // falta el ACK
end
```

### 4.5 Condiciones especiales: START, STOP y Re-START

Son los únicos momentos en que `SDA` cambia con `SCL` **arriba**. La EEPROM los reconoce justamente por eso.

| Condición | Qué ocurre | Dónde está en el RTL |
| :--- | :--- | :--- |
| **START** | SDA baja con SCL en alto; después baja SCL | `ST_WR_START`, `ST_RD_START1` (3 sub-pasos) |
| **STOP** | SCL sube; después SDA sube con SCL en alto | `ST_WR_STOP`, `ST_RD_STOP` (3 sub-pasos) |
| **Re-START** | SDA y SCL se sueltan, SCL sube, SDA baja con SCL en alto | `ST_RD_RESTART` (4 sub-pasos) |

**Figura 7a: STOP.**

![Fig. 7a Condición STOP](Imagenes/rtl/07a_condicion_stop.png)

1. En `ST_WR_STOP`, primer sub-paso: `sda_out ← 0` y `scl_reg ← 0`. SDA queda abajo (ya sin EEPROM) y SCL abajo.
2. Segundo sub-paso: `scl_reg ← 1`. SCL sube.
3. Tercer sub-paso: `sda_out ← 1`. **SDA sube con SCL arriba**: esa es la condición STOP. El estado pasa a `6 EEPROM_WAIT`.

**Figura 7b: la espera de 10 ms.**

![Fig. 7b Espera 10 ms](Imagenes/rtl/07b_espera_10ms.png)

Es la misma señal vista a escala de milisegundos. Durante `ST_EEPROM_WAIT`, `scl` y `sda` quedan quietos en 1 y solo `busy` indica que el controlador sigue ocupado: el temporizador cuenta 400 000 ciclos y recién entonces `state` vuelve a `0 IDLE` y `busy` baja. El firmware que hace `while (I2C_STATUS & 1);` se queda esperando justo aquí.

**Figura 8: Re-START en la lectura.**

![Fig. 8 Repeated START](Imagenes/rtl/08_lectura_repeated_start.png)

1. A la izquierda termina el ACK de la dirección `0x10` (`state = 9 RD_ADDR`).
2. Entra `ST_RD_RESTART`. La FPGA mantiene SDA suelta (en 1) mientras SCL está abajo.
3. SCL sube.
4. **SDA baja con SCL arriba** (en el recuadro): es un START nuevo, sin STOP antes. Luego baja SCL.
5. Empieza `ST_RD_CTRL_R`, que envía `0xA1`. Fíjate que `byte_active` estuvo en 0 durante todo el Re-START, porque lo ejecuta la FSM y no el serializador.

### 4.6 Figura 9: lectura del byte y NACK

![Fig. 9 Lectura del byte y NACK](Imagenes/rtl/09_lectura_byte_y_nack.png)

**Qué hay en cada fila:** `scl`, `sda_out`, `sda` (naranja = EEPROM bajando la línea), `bit_idx`, `reg_rx_data` (donde se reconstruye el byte) y `state`.

**Cómo leerla (izquierda → derecha)**

1. Con `state = 12 RD_READ_BYTE`, `sda_out` queda en 1 todo el tiempo: la FPGA **no maneja** SDA, la maneja la EEPROM.
2. En cada pulso de `scl`, `sda` muestra un bit del dato `0xA7 = 1010 0111`, empezando por el más significativo. Los ceros aparecen en naranja (EEPROM bajando la línea) y los unos en verde (línea suelta y subida por la pull-up).
3. En el `case 2` de cada bit el RTL guarda `sda` en `reg_rx_data[7 - bit_idx]`. Por eso `reg_rx_data` crece en escalera: `0x00 → 0x80 → 0xA0 → 0xA4 → 0xA6 → 0xA7`.
4. En `bit_idx = 8` el maestro debería contestar al byte. Pone `sda_out = send_nack = 1` (**NACK**): "ya tengo lo que quería, no me mandes más". `sda` queda en 1.
5. `ST_RD_STOP` genera el STOP y `state` vuelve a `0`. Cuando `busy` baja, el firmware lee `I2C_DATA` y recibe `0xA7`.

---

---

## 5. Verificación RTL y simulación

### 5.1 Cómo se verificó

El módulo `peripheral_i2c` se simuló con **Icarus Verilog** y se revisaron las formas de onda (`.vcd`) con GTKWave. El testbench conecta el módulo a un **modelo comportamental de la ST24C04** (un bloque de 256 bytes que reconoce START/STOP, contesta ACK y entrega el byte pedido) y a una resistencia pull-up simulada (`tri1 sda`). La CPU se imita con tareas `bus_write` / `bus_read` que generan el mismo pulso de 1 ciclo que produce el wrapper.

```bash
iverilog -o sim_i2c.vvp tb_doc_i2c.v perip_i2c.v
vvp sim_i2c.vvp          # imprime resultados y genera i2c.vcd
gtkwave i2c.vcd          # ver las señales de las figuras
```

El testbench ejecuta tres pruebas en orden:

| # | Prueba | Qué se comprueba |
| :-: | :--- | :--- |
| 1 | `I2C_ADDR = 0x10`, `I2C_DATA = 0xA7`, `I2C_CTRL = 0x01` | La EEPROM modelo termina con `mem[0x10] = 0xA7`. |
| 2 | `I2C_ADDR = 0x10`, `I2C_CTRL = 0x02` y luego leer `I2C_DATA` | Se lee `0xA7`: el dato hizo el viaje de ida y vuelta. |
| 3 | Igual que 1, pero la EEPROM modelo **no contesta ACK** | `I2C_STATUS = 0x2`: `ack_error = 1` y `busy = 0` al final. |

