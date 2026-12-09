# 4. Driver de Software y Aplicación en C

Esta sección documenta la parte de **software** del subsistema de almacenamiento no volátil: la librería `eeprom_scores` (driver de bajo nivel + lógica de la tabla de puntajes) y la aplicación de prueba `main.c`, que se ejecuta sobre el procesador RISC-V **FemtoRV32** del SoC LiteX.

Archivos documentados (carpeta [`Códigos/03_firmware_c/`](Códigos/03_firmware_c/)):

| Archivo | Rol |
| :--- | :--- |
| [`eeprom_scores.h`](Códigos/03_firmware_c/eeprom_scores.h) | Constantes del sistema, estructura `HighScore` y prototipos de la API pública. |
| [`eeprom_scores.c`](Códigos/03_firmware_c/eeprom_scores.c) | Registros MMIO del periférico I²C, primitivas de lectura/escritura por *polling* y lógica del Top 3. |
| [`main.c`](Códigos/03_firmware_c/main.c) | Aplicación interactiva por consola UART (menú `[n]`, `[x]`, `[r]`). |

## Contenido del documento

| Sección | Tema |
| :--- | :--- |
| **4.1** | Arquitectura del driver y estructuras de datos (`eeprom_scores.h`) |
| **4.2** | Mapa de memoria en la EEPROM (*Magic Byte* y registros de puntajes) |
| **4.3** | Primitivas I²C por *polling* y lógica de puntajes (`eeprom_scores.c`) |
| **4.4** | Referencia de la API pública y aplicación (`main.c`) |

---

## 4.1 Arquitectura del Driver y Estructuras de Datos (`eeprom_scores.h`)

### 4.1.1 Organización en capas

El software está dividido en tres capas. Cada capa solo conoce a la que está inmediatamente debajo:

```text
┌──────────────────────────────────────────────────────────────┐
│  main.c  (aplicación)                                        │
│  Menú UART: [n] nuevo puntaje · [x] resetear · [r] leer       │
└───────────────┬──────────────────────────────────────────────┘
                │  API pública (eeprom_scores.h)
                │  scores_init · scores_reset · scores_cargar_top · scores_registrar
┌───────────────▼──────────────────────────────────────────────┐
│  eeprom_scores.c  (lógica de puntajes)                        │
│  Magic Byte · inicialización · inserción ordenada Top 3       │
├──────────────────────────────────────────────────────────────┤
│  eeprom_scores.c  (primitivas privadas, static)               │
│  eeprom_write_byte() · eeprom_read_byte() · guardar_tabla()   │
└───────────────┬──────────────────────────────────────────────┘
                │  Registros MMIO en 0x80450000 (volatile)
┌───────────────▼──────────────────────────────────────────────┐
│  Hardware: peripheral_i2c (perip_i2c.v) → bus I²C → ST24C04   │
└──────────────────────────────────────────────────────────────┘
```

La aplicación **nunca** toca los registros del periférico: solo llama a las cuatro funciones públicas. Las primitivas I²C son `static`, es decir, privadas al archivo `eeprom_scores.c`.

### 4.1.2 Constantes del sistema

| Constante | Valor | Dónde se define | Significado |
| :--- | :--- | :--- | :--- |
| `MAX_SCORES` | `3` | `eeprom_scores.h` | Número de registros de la tabla (Top 3). |
| `MAX_NAME_LEN` | `7` | `eeprom_scores.h` | Máximo de caracteres visibles del nombre. El arreglo reserva `MAX_NAME_LEN + 1 = 8` bytes para incluir el terminador `'\0'`. |
| Dirección base del periférico | `0x80450000` | `eeprom_scores.c` (`#define I2C_ADDR`, …) | Inicio de la región de E/S mapeo en memoria (bus Wishbone, 4 KIB, si caché)donde el SoC ubica el controlador I²C (ver [documento 3](03_integracion_soc_litex.md)). |
| Dirección esclava I²C | `0x50` (7 bits) | `perip_i2c.v` (`CTRL_WRITE = 8'hA0`, `CTRL_READ = 8'hA1`) | Dirección de la ST24C04 con `E1 = E2 = 0` y bloque 0. En el bus viaja desplazada un bit a la izquierda junto con el bit R/W: `0x50 << 1 \| 0 = 0xA0` (escritura) y `0x50 << 1 \| 1 = 0xA1` (lectura). |
| `EEPROM_MAGIC_ADDR` | `0x10` | `eeprom_scores.c` | Dirección del *Magic Byte*. |
| `EEPROM_MAGIC_VAL` | `0xA7` | `eeprom_scores.c` | Valor que indica "EEPROM ya inicializada". |
| `EEPROM_DATA_ADDR` | `0x11` | `eeprom_scores.c` | Primera dirección de la tabla de puntajes. |

> La dirección esclava `0x50` **no aparece en el código C**: está fija en el hardware (`perip_i2c.v`). El firmware solo indica *qué byte* de la EEPROM leer o escribir; el RTL se encarga de anteponer el byte de control `0xA0`/`0xA1` en cada transacción.

### 4.1.3 Estructura `HighScore` (12 bytes por registro)

```c
#define MAX_SCORES 3
#define MAX_NAME_LEN 7

typedef struct __attribute__((packed)) {
    char nombre[MAX_NAME_LEN + 1];   // 8 bytes: 7 caracteres + '\0'
    uint32_t score;                  // 4 bytes: puntaje sin signo
} HighScore;                         // total: 12 bytes
```

| Offset dentro del registro | Campo | Tamaño | Contenido |
| :---: | :--- | :---: | :--- |
| `+0` … `+7` | `nombre` | 8 bytes | Nombre en ASCII, relleno con `0x00` y terminado en `'\0'`. |
| `+8` … `+11` | `score` | 4 bytes | Puntaje de 32 bits en **little-endian** (el byte menos significativo primero, como lo almacena el RISC-V). |

**¿Por qué `__attribute__((packed))`?** Le indica al compilador que **no agregue bytes de relleno** entre campos. Así el tamaño de la estructura en RAM (`sizeof(HighScore) == 12`) es exactamente el mismo que ocupa en la EEPROM, y la tabla completa se puede copiar **byte a byte** usando un puntero `uint8_t *` sin ninguna conversión.

Con 3 registros, la tabla ocupa `3 × 12 = 36 bytes` (`0x24`).

---

## 4.2 Mapa de Memoria en la EEPROM

### 4.2.1 Distribución de direcciones

El driver usa un bloque contiguo de **37 bytes** del bloque 0 de la ST24C04: 1 byte de firma + 36 bytes de datos.

| Dirección | Tamaño | Contenido |
| :---: | :---: | :--- |
| `0x00` – `0x0F` | 16 B | Sin uso (reservado). |
| **`0x10`** | 1 B | ***Magic Byte*** (`0xA7` = tabla válida). |
| **`0x11` – `0x1C`** | 12 B | **Registro 0** — 1.er lugar (`nombre` en `0x11`–`0x18`, `score` en `0x19`–`0x1C`). |
| **`0x1D` – `0x28`** | 12 B | **Registro 1** — 2.º lugar (`nombre` en `0x1D`–`0x24`, `score` en `0x25`–`0x28`). |
| **`0x29` – `0x34`** | 12 B | **Registro 2** — 3.er lugar (`nombre` en `0x29`–`0x30`, `score` en `0x31`–`0x34`). |
| `0x35` – `0xFF` | 203 B | Libre para futuras ampliaciones. |
| `0x100` – `0x1FF` | 256 B | Bloque 1: **no accesible** con este driver (las direcciones son de 8 bits y el RTL siempre usa `0xA0`/`0xA1`, es decir, el bloque 0). |
> **Nota:** la tabla de puntajes comienza en `EEPROM_DATA_ADDR = 0x11`, inmediatamente después del Magic Byte, y ocupa `0x11`–`0x34` (3 registros × 12 bytes = 36 bytes). Esta es la distribución implementada y verificada en el firmware.
La dirección de cada byte se calcula como:

```text
dirección = EEPROM_DATA_ADDR + (índice_registro × 12) + offset_del_campo
          = 0x11 + i × 12 + k
```

### 4.2.2 *Magic Byte* (`0xA7` en `0x10`)

Una EEPROM nueva viene con todos sus bytes en `0xFF`, y una que ya se usó para otra cosa puede contener datos sin sentido. Antes de interpretar los 36 bytes como una tabla de puntajes, el driver necesita saber si **él mismo** escribió esa tabla. Para eso usa una firma:

| Valor leído en `0x10` | Interpretación | Acción del driver |
| :---: | :--- | :--- |
| `0xA7` | La tabla fue inicializada antes por este firmware. | Se usa tal cual. |
| Cualquier otro (`0xFF`, `0x00`, `0x5A`, …) | Chip nuevo, datos ajenos o tabla incompleta. | Se crea una tabla por defecto con `scores_reset()`. |

El valor `0xA7` (`1010 0111`) es arbitrario. Se eligió porque **no coincide** con los valores típicos de una memoria vacía o borrada (`0xFF` o `0x00`).

**Orden de escritura (robustez ante cortes de energía):** `guardar_tabla()` escribe **primero los 36 bytes de datos y al final** el *Magic Byte*. Si la consola se apaga a mitad de la primera inicialización, la firma todavía no estará escrita, y en el siguiente arranque el driver volverá a inicializar la tabla en lugar de leer datos a medio escribir.

### 4.2.3 Ejemplo del contenido después de `scores_reset()`

Cada registro queda con el nombre `"---"` y puntaje `0`:

```text
Dir.  : +0 +1 +2 +3 +4 +5 +6 +7 | +8 +9 +A +B
0x10  : A7                                        ← Magic Byte
0x11  : 2D 2D 2D 00 00 00 00 00 | 00 00 00 00     ← "---", 0
0x1D  : 2D 2D 2D 00 00 00 00 00 | 00 00 00 00     ← "---", 0
0x29  : 2D 2D 2D 00 00 00 00 00 | 00 00 00 00     ← "---", 0
```

Y después de registrar al jugador `ANA` con `1500` puntos (`1500 = 0x000005DC`, almacenado en little-endian como `DC 05 00 00`):

```text
0x11  : 41 4E 41 00 00 00 00 00 | DC 05 00 00     ← "ANA", 1500
0x1D  : 2D 2D 2D 00 00 00 00 00 | 00 00 00 00     ← "---", 0
0x29  : 2D 2D 2D 00 00 00 00 00 | 00 00 00 00     ← "---", 0
```

---

## 4.3 Primitivas I²C por *Polling* y Lógica de Puntajes (`eeprom_scores.c`)

### 4.3.1 Registros del periférico vistos desde C

```c
#define I2C_ADDR   (*(volatile uint32_t *)0x80450000)
#define I2C_DATA   (*(volatile uint32_t *)0x80450004)
#define I2C_CTRL   (*(volatile uint32_t *)0x80450008)
#define I2C_STATUS (*(volatile uint32_t *)0x8045000C)
```

Cada macro convierte una dirección fija en una "variable" que se puede leer o escribir directamente. La palabra clave **`volatile`** obliga al compilador a hacer **cada** acceso al bus. Sin ella, el compilador podría optimizar un bucle como `while (I2C_STATUS & 0x01);` leyendo el registro una sola vez, y el programa se quedaría colgado.

| Registro | Dirección | Acceso | Bits usados por el driver |
| :--- | :---: | :---: | :--- |
| `I2C_ADDR` | `0x80450000` | W | `[7:0]` dirección del byte dentro de la EEPROM (`0x00`–`0xFF`). |
| `I2C_DATA` | `0x80450004` | W / R | Escritura: byte a enviar. Lectura: último byte recibido de la EEPROM. |
| `I2C_CTRL` | `0x80450008` | W | `bit 0` = **START de escritura**, `bit 1` = **START de lectura**. Son autolimpiables: el hardware los borra cuando la FSM arranca. |
| `I2C_STATUS` | `0x8045000C` | R | `bit 0` = **BUSY** (transacción en curso), `bit 1` = `ack_error` (la EEPROM no respondió). |

### 4.3.2 Escritura de un byte: `eeprom_write_byte()`

```c
static void eeprom_write_byte(uint8_t addr, uint8_t data) {
    while (I2C_STATUS & 0x01);                      // (1) esperar a que el bus esté libre
    I2C_ADDR = addr; I2C_DATA = data; I2C_CTRL = 0x01; // (2) cargar y disparar START de escritura
    while (I2C_STATUS & 0x01);                      // (3) esperar fin de transacción + t_WR
}
```

1. **Espera previa:** si quedaba una transacción anterior en curso, se espera a que `BUSY = 0`. El hardware además **ignora** escrituras a sus registros mientras está ocupado, así que este paso evita que se pierdan datos.
2. **Disparo:** se cargan la dirección y el dato, y se escribe `0x01` en `I2C_CTRL`. Ese bit es el **START**: a partir de aquí el periférico genera solo la trama completa:
   ```text
   START | 0xA0 | ACK | addr | ACK | data | ACK | STOP
   ```
3. **Espera activa (*polling*):** la CPU lee `I2C_STATUS` en un bucle hasta que el bit `BUSY` baje.

**Retardo del ciclo de escritura interna ($t_{WR}$).** Después del `STOP`, la EEPROM necesita varios milisegundos para grabar el byte internamente: unos 5 ms típicos, y el datasheet de la ST24C04 da **10 ms como máximo**. Durante ese tiempo no responde a nuevos comandos. El driver en C **no necesita** un `delay()` propio, porque el hardware ya lo cubre: la FSM pasa al estado `ST_EEPROM_WAIT` y espera `DELAY_10MS` (400 000 ciclos a 40 MHz) **manteniendo `BUSY = 1`**. Por eso el segundo bucle de *polling* termina solo cuando la EEPROM ya terminó de grabar.

### 4.3.3 Lectura de un byte: `eeprom_read_byte()`

```c
static uint8_t eeprom_read_byte(uint8_t addr) {
    while (I2C_STATUS & 0x01);          // (1) bus libre
    I2C_ADDR = addr; I2C_CTRL = 0x02;   // (2) START de lectura (bit 1)
    while (I2C_STATUS & 0x01);          // (3) esperar a que llegue el dato
    return (uint8_t)(I2C_DATA & 0xFF);  // (4) leer el byte recibido
}
```

La lectura usa el modo **lectura aleatoria** (*random read*) de la EEPROM, que el hardware genera completo:

```text
START | 0xA0 | ACK | addr | ACK | RESTART | 0xA1 | ACK | dato | NACK | STOP
```

Primero se hace una "escritura falsa" (`0xA0` + dirección) que solo sirve para posicionar el puntero interno de la EEPROM. Luego un *repeated START* con `0xA1` lee el byte. El maestro responde `NACK` al dato para indicar que no quiere más bytes. Al terminar, el dato queda disponible en `I2C_DATA`.

### 4.3.4 Tiempos aproximados

El periférico usa `I2C_HALF_BIT = 200` ciclos (5 µs) por sub-paso y 4 sub-pasos por bit, lo que da 20 µs por bit (SCL efectivo ≈ 50 kHz).

| Operación | Duración aproximada |
| :--- | :--- |
| `eeprom_read_byte()` | ≈ 0.8 ms |
| `eeprom_write_byte()` | ≈ 0.6 ms de trama + 10 ms de $t_{WR}$ ≈ **10.6 ms** |
| `scores_cargar_top()` (1 + 36 lecturas) | ≈ 30 ms |
| `guardar_tabla()` (36 + 1 escrituras) | ≈ **0.4 s** |

La escritura de la tabla completa tarda unas décimas de segundo. Es imperceptible en el menú, pero explica por qué conviene **no escribir la EEPROM si no hace falta** (ver 4.3.7).

### 4.3.5 `guardar_tabla()`: copia de la tabla a la EEPROM

```c
static void guardar_tabla(const HighScore top[MAX_SCORES]) {
    const uint8_t *p = (const uint8_t *)top;
    for (uint8_t i = 0; i < sizeof(HighScore) * MAX_SCORES; i++)
        eeprom_write_byte((uint8_t)(EEPROM_DATA_ADDR + i), p[i]);
    eeprom_write_byte(EEPROM_MAGIC_ADDR, EEPROM_MAGIC_VAL);
}
```

- El arreglo de estructuras se recorre como **36 bytes crudos** mediante el puntero `p`. Esto funciona gracias a `packed`.
- El byte `i` del arreglo se escribe en la dirección `0x11 + i`.
- Al final se escribe el *Magic Byte*, por la razón explicada en 4.2.2.

### 4.3.6 Flujo de `scores_init()` y `scores_reset()`

```c
void scores_init(void) {
    if (eeprom_read_byte(EEPROM_MAGIC_ADDR) != EEPROM_MAGIC_VAL)
        scores_reset();
}

void scores_reset(void) {
    HighScore v[MAX_SCORES];
    for (int i = 0; i < MAX_SCORES; i++) {
        memset(v[i].nombre, 0, sizeof(v[i].nombre));
        strcpy(v[i].nombre, "---");
        v[i].score = 0;
    }
    guardar_tabla(v);
}
```

```mermaid
flowchart TD
    A([scores_init]) --> B["Leer byte 0x10<br/>eeprom_read_byte(0x10)"]
    B --> C{"¿Valor == 0xA7?"}
    C -- Sí --> D([La tabla es válida:<br/>no se escribe nada])
    C -- No --> E["scores_reset():<br/>3 registros = ---, 0"]
    E --> F["guardar_tabla():<br/>escribir 36 bytes en 0x11–0x34"]
    F --> G["Escribir 0xA7 en 0x10"]
    G --> H([Tabla inicializada])
```

- **`scores_init()`** cuesta una sola lectura (≈ 0.8 ms) cuando la EEPROM ya estaba inicializada. Solo escribe la primera vez, o cuando la firma está dañada.
- **`scores_reset()`** construye en RAM una tabla con tres registros `"---"` y puntaje `0`. El `memset` previo garantiza que los bytes sobrantes del nombre queden en `0x00` y no en basura de la pila. Luego guarda la tabla y la firma.

### 4.3.7 Algoritmo de inserción ordenada: `scores_registrar()`

La tabla se mantiene **siempre ordenada de mayor a menor puntaje** (posición 0 = primer lugar).

```c
void scores_registrar(const char *nombre, uint32_t nuevo_score) {
    HighScore top[MAX_SCORES];
    scores_cargar_top(top);                                   // (1) traer la tabla a RAM
    for (int i = 0; i < MAX_SCORES; i++) {
        if (nuevo_score > top[i].score) {                     // (2) primera posición superada
            for (int j = MAX_SCORES - 1; j > i; j--)          // (3) desplazar hacia abajo
                top[j] = top[j - 1];
            memset(top[i].nombre, 0, sizeof(top[i].nombre));  // (4) escribir el nuevo registro
            for (int k = 0; k < MAX_NAME_LEN && nombre[k] != '\0'; k++)
                top[i].nombre[k] = nombre[k];
            top[i].score = nuevo_score;
            guardar_tabla(top);                               // (5) persistir
            break;
        }
    }
}
```

1. **Cargar:** se lee la tabla actual de la EEPROM a un arreglo en RAM.
2. **Buscar la posición:** se recorre del 1.er al 3.er lugar y se busca el **primer** registro cuyo puntaje sea **estrictamente menor** que el nuevo.
3. **Desplazar:** los registros desde esa posición hacia abajo bajan un puesto. El último (3.er lugar) se pierde, porque sale del Top 3.
4. **Insertar:** se limpia el nombre con `memset` y se copian como máximo **7 caracteres**. Si el nombre recibido es más largo se trunca, y el byte 8 siempre queda en `'\0'`.
5. **Guardar:** solo si hubo cambio se escribe la tabla en la EEPROM, y se sale del ciclo con `break`.

**Ejemplo** (tabla inicial `[ANA 1500, LUIS 900, --- 0]`, se registra `PEDRO 1200`):

| Paso | `i` | Comparación | Resultado |
| :---: | :---: | :--- | :--- |
| 1 | 0 | `1200 > 1500`? No | Sigue buscando. |
| 2 | 1 | `1200 > 900`? **Sí** | `top[2] ← top[1]` (LUIS baja al 3.er lugar); `top[1] ← PEDRO 1200`. |
| 3 | — | — | Tabla final: `[ANA 1500, PEDRO 1200, LUIS 900]`, y se guarda. |

**Casos especiales:**

| Caso | Comportamiento |
| :--- | :--- |
| El puntaje no supera a ninguno del Top 3 | No se modifica nada y **no se escribe la EEPROM** (ahorra ciclos de escritura y unos 0.4 s). |
| Empate con un puntaje existente | Por usar `>` estricto, el nuevo queda **debajo** del que ya estaba. Si empata con el 3.er lugar, no entra. |
| Puntaje `0` | Nunca entra, porque los registros vacíos ya valen `0`. |
| Nombre de más de 7 letras | Se guardan solo las primeras 7. |

### 4.3.8 Lectura de la tabla: `scores_cargar_top()`

```c
void scores_cargar_top(HighScore top[MAX_SCORES]) {
    scores_init();
    uint8_t *p = (uint8_t *)top;
    for (uint8_t i = 0; i < sizeof(HighScore) * MAX_SCORES; i++)
        p[i] = eeprom_read_byte((uint8_t)(EEPROM_DATA_ADDR + i));
    for (int j = 0; j < MAX_SCORES; j++)
        top[j].nombre[MAX_NAME_LEN] = '\0';
}
```

- Llama primero a `scores_init()`. Así es seguro usarla aunque el programa no haya inicializado la EEPROM: nunca devuelve datos sin firma.
- Lee los 36 bytes y los deposita directamente en el arreglo de estructuras, que es la operación inversa de `guardar_tabla()`.
- Fuerza `nombre[7] = '\0'` en cada registro. Es una protección: aunque la EEPROM tuviera basura, `printf("%s")` nunca leería más allá de los 8 bytes del nombre.

---

## 4.4 Referencia de la API Pública y Aplicación (`main.c`)

### 4.4.1 Funciones de `eeprom_scores.h`

| Función | Recibe | Qué hace | Devuelve |
| :--- | :--- | :--- | :--- |
| `void scores_init(void)` | Nada | Lee el *Magic Byte* en `0x10`. Si no es `0xA7`, llama a `scores_reset()` para crear una tabla por defecto. Se llama una vez al arrancar. | Nada. Al volver, la EEPROM contiene una tabla válida. |
| `void scores_reset(void)` | Nada | Sobrescribe los 3 registros con `"---"` y puntaje `0` y escribe la firma `0xA7`. Borra todos los puntajes guardados. | Nada. |
| `void scores_cargar_top(HighScore top[MAX_SCORES])` | Un arreglo de 3 `HighScore` **ya reservado** por quien llama (por ejemplo, una variable local). | Verifica la firma (`scores_init()`), lee los 36 bytes de la EEPROM al arreglo y asegura el `'\0'` de cada nombre. | Nada como valor de retorno. **El resultado queda escrito en el arreglo `top`**, ordenado del 1.er al 3.er lugar. |
| `void scores_registrar(const char *nombre, uint32_t nuevo_score)` | `nombre`: cadena terminada en `'\0'` (se usan máximo 7 caracteres). `nuevo_score`: puntaje de 0 a 4 294 967 295. | Carga la tabla, inserta el registro en su lugar si supera algún puntaje del Top 3, desplaza los demás y guarda la tabla en la EEPROM. Si no entra al Top 3, no escribe nada. | Nada. |

**Ejemplo de uso desde cualquier programa (por ejemplo, un juego):**

```c
#include <lib_unal/eeprom_scores.h>

scores_init();                     // al arrancar
...
scores_registrar("ANA", 1500);     // al terminar una partida

HighScore top[MAX_SCORES];         // para mostrar la tabla
scores_cargar_top(top);
for (int i = 0; i < MAX_SCORES; i++)
    printf("%d. %s - %lu\n", i + 1, top[i].nombre, (unsigned long)top[i].score);
```

### 4.4.2 Aplicación interactiva (`main.c`)

`main()` hace lo siguiente al arrancar:

1. Habilita las interrupciones del CPU, si el SoC las tiene (`irq_setmask` / `irq_setie`).
2. Inicializa la consola serie con `uart_init()`, a 57 600 baudios por el puerto Link.
3. Llama a `scores_init()`, que en el primer arranque crea la tabla.
4. Muestra la tabla con `mostrar_tabla()` y entra en un ciclo infinito que lee una tecla con `getchar()`, la repite en pantalla y ejecuta la opción correspondiente.

Salida típica en la terminal serie (minicom):

```text
=== TOP 3 MEJORES PUNTAJES ===
1. ANA - 1500 pts
2. PEDRO - 1200 pts
3. LUIS - 900 pts
Opciones: [n] Nuevo puntaje  [x] Resetear  [r] Leer EEPROM:
```

| Tecla | Acción | Detalle |
| :---: | :--- | :--- |
| **`n`** / `N` | **Nuevo puntaje** | Llama a `registrar_manual()`. Pide el nombre (máximo 7 letras) y el puntaje, llama a `scores_registrar()` y vuelve a mostrar la tabla. |
| **`x`** / `X` | **Resetear EEPROM** | Llama a `scores_reset()`: los tres lugares vuelven a `"---"` con `0` puntos. Luego muestra la tabla. |
| **`r`** / `R` | **Leer tabla** | Llama a `mostrar_tabla()`, que lee la tabla **desde la EEPROM** con `scores_cargar_top()` y la imprime. Sirve para comprobar que los datos siguen ahí, por ejemplo después de apagar y encender la consola. |
| Otra | — | Solo se repite en pantalla y se ignora. |

**Captura del nombre (`registrar_manual()`):**
- Acepta solo caracteres imprimibles (ASCII 32 a 126) y **convierte las minúsculas a mayúsculas** (`c - 32`).
- Admite **retroceso** (`'\b'` o `127`): borra el último carácter, también en pantalla con `"\b \b"`.
- **Enter** termina el nombre, pero solo si hay al menos un carácter. Al llegar a 7 caracteres la captura termina sola.

**Captura del puntaje:**
- Acepta solo dígitos `0`–`9` y construye el número decimal con `pts = pts * 10 + dígito`. Cualquier otra tecla se ignora.
- **Enter** termina el número.
- No se controla el desbordamiento: un número mayor que 4 294 967 295 da la vuelta en 32 bits.

### 4.4.3 Diagrama del menú

```mermaid
flowchart TD
    S([Arranque]) --> IRQ{"¿CONFIG_CPU_HAS_INTERRUPT?"}
    IRQ -- "Sí" --> IRQ1["irq_setmask(0)<br/>irq_setie(1)"]
    IRQ -- "No" --> U
    IRQ1 --> U["uart_init()"]
    U --> SI["scores_init()<br/>lee Magic Byte en 0x10"]
    SI --> MG{"¿Magic Byte == 0xA7?"}
    MG -- "Sí" --> M
    MG -- "No" --> RS["scores_reset():<br/>3 registros '---', 0<br/>escribe 0x11–0x34 y 0xA7 en 0x10"]
    RS --> M

    M["mostrar_tabla():<br/>scores_cargar_top()<br/>imprime Top 3 y el menú"] --> K{"getchar()<br/>y eco en pantalla"}

    K -- "r / R" --> M
    K -- "x / X" --> X["scores_reset()"]
    X --> M
    K -- "otra tecla" --> K

    K -- "n / N" --> RM["registrar_manual()"]
    RM --> NOM["Pide nombre: máx. 7 caracteres<br/>minúsculas → mayúsculas<br/>retroceso permitido<br/>Enter si hay ≥ 1 carácter"]
    NOM --> PTS["Pide puntaje: solo dígitos 0–9<br/>Enter termina"]
    PTS --> SR["scores_registrar(nombre, puntaje)"]
    SR --> CMP{"¿puntaje > algún<br/>puntaje del Top 3?"}
    CMP -- "No" --> M
    CMP -- "Sí" --> INS["Desplaza registros hacia abajo<br/>inserta el nuevo en su lugar<br/>guardar_tabla(): 36 bytes + 0xA7"]
    INS --> M
```

### 4.4.4 Limitaciones conocidas

| Limitación | Consecuencia | Posible mejora |
| :--- | :--- | :--- |
| El driver no revisa el bit `ack_error` de `I2C_STATUS`. | Si la EEPROM no responde, la lectura devuelve el último valor recibido y la escritura se pierde sin aviso. | Leer el bit 1 de `I2C_STATUS` tras cada transacción y devolver un código de error. |
| Direcciones de 8 bits (`uint8_t addr`) y byte de control fijo `0xA0`/`0xA1` en el RTL. | Solo se accede al bloque 0 (`0x000`–`0x0FF`). | Usar el bit A8 en el byte de control (`0xA2`/`0xA3`) para llegar al bloque 1. |
| `guardar_tabla()` reescribe los 36 bytes aunque solo cambie un registro. | Cada guardado tarda unos 0.4 s (37 escrituras de ≈ 10.6 ms) y desgaste innecesariamente las celdas. | Escribir solo los registros que cambiaron, o usar el modo *multibyte write* del chip. |
| `scores_cargar_top()` vuelve a leer el *Magic Byte* en cada llamada. | Una lectura extra (≈ 0.8 ms) por consulta. | Guardar en RAM un indicador de "ya inicializado". |
| En `registrar_manual()`, si el nombre tiene 7 letras la captura termina sola, sin esperar Enter. | El Enter que el usuario pulsa después lo consume la lectura del puntaje, que termina de inmediato con `0`. El puntaje se registra como 0 y no entra al Top 3. | Descartar el Enter pendiente tras el nombre, o exigir siempre Enter para terminarlo. |
---

**Siguiente documento:** [5. Compilación, Despliegue y Pruebas Experimentales](05_compilacion_despliegue_y_pruebas.md)
