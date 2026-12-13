# Compilación, Despliegue y Bitácora de Validación Experimental


## 1. Entorno de Desarrollo y Herramientas Utilizadas

Todo el flujo de síntesis, compilación cruzada y programación se ejecutó en un entorno Linux bajo gestión de paquetes **`pixi`**, utilizando herramientas de código abierto para la arquitectura Gowin y RISC-V:

* **Síntesis Lógica (`yosys`):** Genera el *netlist* en formato JSON (`synth_gowin`) a partir de los módulos RTL en Verilog.
* **Ubicación y Ruteo (`nextpnr-himbaechel`):** Realiza el *Place & Route* para la placa aplicando las restricciones físicas de pines (`.cst`).
* **Empaquetado de Bitstream:** Convierte el diseño ruteado en el archivo de configuración `.fs` descargable a la FPGA.
* **Compilación Cruzada RISC-V:** Compila el firmware en C y genera el binario crudo (`.bin`) posteriormente formateado a palabras de 32 bits (`firmware.hex`) para inicializar la memoria BRAM del procesador.
* **Programación JTAG y Consola Serial (`openFPGALoader` y `minicom` / `litex_term`):** El programador `openFPGALoader` descarga el *bitstream* a la SRAM de la FPGA mediante un adaptador USB-Serial/JTAG (`ft232RL`), mientras que `minicom` (a `57600` baudios en la etapa de validación con `min_soc`) y `litex_term` (a `115200` baudios en el SoC LiteX final) permiten interactuar por UART.

---

## 2. Flujo de Compilación del Firmware y Enlazado

Para ejecutar aplicaciones en C sobre el procesador RISC-V (`FemtoRV32`), el código fuente se compila sin librerías estándar del sistema operativo y se enlaza sobre la memoria SRAM interna mediante `linker.ld`:

### 2.1 Compilación y Generación de `firmware.hex` (Etapa `min_soc`)

```bash
# 1. Compilación y enlazado del firmware RISC-V (RV32I)
riscv32-unknown-elf-gcc -march=rv32i -mabi=ilp32 -Os -ffreestanding -nostdlib \
    -T fw_i2c/linker.ld fw_i2c/start.S fw_i2c/main.c fw_i2c/eeprom_scores.c \
    -o fw_i2c/fw.elf

# 2. Extracción del binario plano
riscv32-unknown-elf-objcopy -O binary fw_i2c/fw.elf fw_i2c/fw.bin

# 3. Formateo a 2048 palabras de 32 bits (8192 bytes) para inicializar la Gowin BSRAM
python3 -c '
data = open("fw_i2c/fw.bin", "rb").read().ljust(8192, b"\x00")
words = [int.from_bytes(data[i:i+4], "little") for i in range(0, 8192, 4)]
with open("firmware.hex", "w") as f:
    for i in range(0, len(words), 4):
        f.write(" ".join(f"{w:08x}" for w in words[i:i+4]) + "\n")
'
```

### 2.2 Compilación en el Entorno LiteX 

En la arquitectura final del SoC LiteX, el `Makefile` automatiza la compilación de `main.c` y `eeprom_scores.c` generando `firmware.bin` para su transmisión directa vía serial bootloader (`litex_term --kernel firmware.bin`).


## 3. Síntesis y Carga del Bitstream en la FPGA

El proceso completo de construcción del hardware desde los archivos Verilog y programación física en la tarjeta FPGBC sigue tres pasos:

```bash
# 1. Síntesis lógica con Yosys
pixi run yosys -p "read_verilog top_eeprom_test.v; synth_gowin -top top_eeprom_test -json test/test_synth.json"

# 2. Place & Route con nextpnr-himbaechel
pixi run nextpnr-himbaechel \
    --json test/test_synth.json \
    --write test/test_pnr.json \
    --device GW2AR-LV18EQ144PC8/I7 \
    --vopt family=GW2A-18C \
    --vopt cst=test.cst

# 3. Empaquetado del bitstream (.fs)
pixi run gowin_pack -d GW2A-18C -o test/test.fs test/test_pnr.json

# 4. Descarga a la SRAM de la FPGA mediante FT232RL en modo JTAG
pixi run openFPGALoader \
    --cable ft232RL \
    --pins TXD:CTS:DTR:RXD \
    --freq 1000000 \
    --write-sram \
    --bitstream test/test.fs

```

---

## 4. Bitácora de Validación Experimental
La validación del subsistema se ejecutó en **cinco etapas incrementales** sobre la placa:

![MOntaje Físico](<Imagenes/Montaje físico.jpeg>)

### Etapa 1: Prueba de Hardware Aislado — Verificación de `ACK` y Lectura de un Byte (`top_eeprom_test.v`)

* EL objetivo era confirmar antes de conectar el procesador RISC-V que la memoria EEPROM **ST24C04** responde físicamente en los pines asignados (`Pin 23` para `SDA` y `Pin 24` para `SCL`) y cumple con los tiempos del protocolo I²C.


Primero se sintetizó y cargó el módulo autónomo [top_eeprom_test.v](Códigos/04_testbench_standalone/top_eeprom_test.v), el cual envía la dirección esclava `0xA0`, verifica el pulso de reconocimiento (`ACK`), escribe el carácter `'G'` en la dirección `0x00` y posteriormente lo lee de vuelta.
2. Se conmutó el cableado del adaptador `ft232RL` de JTAG a UART (`Pin 28`) y se abrió la terminal `minicom` a `57600` baudios:

```bash
sudo minicom -D /dev/ttyUSB1 -b 57600
```

*  La consola reportó continuamente **`ACK OK`** seguido de **`RD: G`**, confirmando la integridad eléctrica del bus I²C y la correcta operación de lectura/escritura en la ST24C04.

```bash
RD: G   
RD: G                                                                                                       
RD: G     
```


---

### Etapa 2: Integración Inicial al SoC (`min_soc`) — Barrido Continuo de Escritura y Lectura

* Luego de hacer comprobar que la eeprom respondía correctamente, procedimos con la integraión inicial al soc donde buscabamos validar que el procesador RISC-V (`FemtoRV32`) pudiera controlar el periférico `peripheral_i2c` a través de sus registros mapeados en memoria (`0x00450000` en `min_soc` / `0x80450000` en LiteX).

* Se hizo un ajuste donde se incorporó un circuito de *Power-On Reset* interno (`sys_resetn`) en `SOC.v` para garantizar un arranque limpio de los periféricos al energizar la tarjeta.

* Se ejecutó un firmware de prueba que escribía secuencialmente las letras de `'A'` a `'Z'` en la dirección `0x05` de la EEPROM y las leía inmediatamente después.
* **Resultado Obtenido:**

```text
[CPU -> EEPROM] Escribiendo 'M' en 0x05... OK | [EEPROM -> CPU] Leido: 'M' (0x4D)
[CPU -> EEPROM] Escribiendo 'N' en 0x05... OK | [EEPROM -> CPU] Leido: 'N' (0x4E)
[CPU -> EEPROM] Escribiendo 'O' en 0x05... OK | [EEPROM -> CPU] Leido: 'O' (0x4F)
[CPU -> EEPROM] Escribiendo 'P' en 0x05... OK | [EEPROM -> CPU] Leido: 'P' (0x50)

```

---

### Etapa 3: Primera Prueba de Persistencia No Volátil (Un Carácter + Corte de Energía)

* Dado que la integración inicial al soc fue exitosa, el siguiente paso fue demostrar que la información escrita desde la CPU persiste en la memoria EEPROM tras desconectar completamente la alimentación de la placa FPGA.

1. Se cargó un firmware interactivo que al arrancar leía la firma `0x5A` en la dirección `0x10` y el dato almacenado en `0x11`.
2. Desde `minicom` se envió la tecla `'Z'`, confirmando el mensaje `[GUARDADO] Nuevo dato en EEPROM = 'Z'`.
3. Se desconectó físicamente la alimentación de la FPGA durante 3 minutos, se volvió a energizar y se reprogramó el *bitstream* (`make configure_test`).


* **Resultado:** Al iniciar nuevamente, el sistema detectó la firma `0x5A` sin sobrescribir la memoria y recuperó el carácter `'Z'` almacenado antes del corte de energía.

```text
--- ESTADO EEPROM AL ARRANCAR ---
Sin partida previa (memoria virgen)
Presiona una tecla (A-Z / 0-9) para guardar, o 'r' para leer:
[GUARDADO] Nuevo dato en EEPROM = 'A'
Listo. Puedes apagar la placa o presionar otra tecla:
[GUARDADO] Nuevo dato en EEPROM = 'Z'
Listo. Puedes apagar la placa o presionar otra tecla:

```

---

### Etapa 4: Escalamiento a Estructuras Multi-Byte (`HighScore`), Ordenamiento Top 3 y Función Reset

* Al lograr guardar exitosamente un byte, se buscaba superar ese límite, para guardar palabras completas o incluso toda la información de una partida de juego de la gameboy. Se implementó el driver [eeprom_scores.c](Códigos/03_firmware_c/eeprom_scores.c) capaz de serializar estructuras completas (`nombre` + `uint32_t score`), mantener ordenados los 3 mejores puntajes y soportar borrado/reinicio (`scores_reset()`).

* **Procedimiento:**
1. Se implementó la firma de inicialización (*Magic Byte*) en `0x10` y el almacenamiento consecutivo de las 3 estructuras `HighScore` en memoria.
2. Se probaron inserciones automáticas (`[1] JZC (150)`, `[2] ANA (320)`, `[3] CPU (80)`), el reinicio de tabla con la tecla `[x]` y el ingreso manual por teclado con `[n]`.


* **Resultado Obtenido:**

```text
=== TOP 3 HIGH SCORES (EEPROM) ===
1. --- - 0 pts
2. --- - 0 pts
3. --- - 0 pts
[1] JZC(150) [2] ANA(320) [3] CPU(80) [n] Manual [x] Reset [r] Leer:
Escribe 3 letras (ej. JZC): SUS
Escribe el puntaje y presiona Enter: 123
=== TOP 3 HIGH SCORES (EEPROM) ===
1. SUS - 123 pts
2. --- - 0 pts
3. --- - 0 pts
[1] JZC(150) [2] ANA(320) [3] CPU(80) [n] Manual [x] Reset [r] Leer:
Escribe 3 letras (ej. JZC): CAT
Escribe el puntaje y presiona Enter: 450
=== TOP 3 HIGH SCORES (EEPROM) ===
1. CAT - 450 pts
2. SUS - 123 pts
3. --- - 0 pts
[1] JZC(150) [2] ANA(320) [3] CPU(80) [n] Manual [x] Reset [r] Leer:
Escribe 3 letras (ej. JZC): LIL
Escribe el puntaje y presiona Enter: 50
=== TOP 3 HIGH SCORES (EEPROM) ===
1. CAT - 450 pts
2. SUS - 123 pts
3. LIL - 50 pts

```

---

### Etapa 5: Versión Inicial en el SoC LiteX — Puntajes Top 3 (`0x10`–`0x37`, Magic `0xA7`)

* El objetivo de esta etapa fue integrar el controlador I²C en el SoC completo de LiteX (`FPGBC_unal_target.py`) mapeado en la región sin caché `0x80450000`, soportando nombres de hasta **7 caracteres** (`MAX_NAME_LEN = 7`, ocupando 12 bytes por registro entre las direcciones `0x14` y `0x37` con *Magic Byte* `0xA7` en `0x10`).
* **Compilación y Despliegue en LiteX:**
1. **Compilación del binario (`demo.bin`):**
```bash
cd ~/Documentos/FPGBC_digital_UN_Jzc
make -C firmware/test/eeprom clean
pixi run make -C firmware/test/eeprom BUILD_DIR=$(pwd)/soc/build/FPGBC_unal_platform

```


2. **Carga del bitstream del SoC en la FPGA (cables en modo JTAG):**
```bash
cd ~/Documentos/FPGBC_digital_UN_Jzc
pixi run openFPGALoader \
    --cable ft232RL \
    --pins TXD:CTS:DTR:RXD \
    --freq 1000000 \
    --write-sram \
    --bitstream soc/build/FPGBC_unal_platform/gateware/FPGBC_unal_platform.fs

```


3. **Transmisión del firmware vía UART (`litex_term` a 115200 baudios, cables en modo UART):**
Al abrir `litex_term`, si el BIOS de LiteX se encuentra en el *prompt* `litex>`, se envía el comando `serialboot` para descargar `demo.bin` en la dirección de ejecución `0x40000000`:
```bash
sudo modprobe ftdi_sio
sudo .pixi/envs/default/bin/litex_term --speed 115200 $(ls /dev/ttyUSB* | head -n 1) --kernel firmware/test/eeprom/demo.bin

```




* **Resultado Validado en Hardware Real:**
Al arrancar el programa tras el *boot* serial, el driver consulta el *Magic Byte* (`0xA7`) en `0x10` y recupera los puntajes almacenados previamente en la EEPROM física sin pérdida de información:

```text
litex> serialboot
Booting from serial...
Press Q or ESC to abort boot completely.
sL5DdSMmkekro
[LITEX-TERM] Received firmware download request from the device.
[LITEX-TERM] Uploading firmware/test/eeprom/demo.bin to 0x40000000 (5616 bytes)...
[LITEX-TERM] Upload calibration... (inter-frame:  0.00us, length: 251, window: 8)
[LITEX-TERM] Upload complete (10.4KB/s).
[LITEX-TERM] Booting the device.
[LITEX-TERM] Done.
Executing booted program at 0x40000000

--============== Liftoff! ==============--

=== TOP 3 MEJORES PUNTAJES ===
1. LOLA  - 444 pts
2. SUSAN - 89 pts
3. --- - 0 pts
Opciones: [n] Nuevo puntaje  [x] Resetear  [r] Leer EEPROM:

```

---

### Etapa 6: Driver Definitivo para el Juego — Perfiles de Jugador con 3 Ranuras (`0x40`–`0x91`, Magic `0xB8`)

* Para la integración con el juego **Pong**, se desarrolló el driver modular `eeprom_perfil` (`firmware/test/eeprom_perfil/`), ubicado en una región aislada de la EEPROM (`0x40`–`0x91`, *stride* de `0x20` bytes por ranura y *Magic Byte* `0xB8`) para evitar colisiones con las pruebas anteriores (`0x10`–`0x37`). Cada ranura almacena un nombre de hasta **12 caracteres** (`MAX_NAME_LEN = 12`) más un contador de partidas ganadas (`uint32_t`).

* **Compilación y Despliegue en LiteX:**
1. **Compilación del binario de perfiles (`demo.bin`):**
```bash
cd ~/Documentos/FPGBC_digital_UN_Jzc
make -C firmware/test/eeprom_perfil clean
pixi run make -C firmware/test/eeprom_perfil BUILD_DIR=$(pwd)/soc/build/FPGBC_unal_platform

```


2. **Reinicio del SoC cargando el bitstream en SRAM (cables en modo JTAG):**
```bash
cd ~/Documentos/FPGBC_digital_UN_Jzc
pixi run openFPGALoader \
    --cable ft232RL \
    --pins TXD:CTS:DTR:RXD \
    --freq 1000000 \
    --write-sram \
    --bitstream soc/build/FPGBC_unal_platform/gateware/FPGBC_unal_platform.fs

```


3. **Carga del firmware por UART (`litex_term` a 115200 baudios, cables en modo UART):**
*(Si el BIOS muestra `litex>`, escribir `serialboot` y presionar Enter para iniciar la transferencia).*
```bash
sudo modprobe ftdi_sio
sudo .pixi/envs/default/bin/litex_term --speed 115200 $(ls /dev/ttyUSB* | head -n 1) --kernel firmware/test/eeprom_perfil/demo.bin

```




* **Resultado Final Validado en Hardware Real (Coexistencia sin Colisiones):**
Se comprobó que las 3 ranuras mantienen sus nombres y victorias de forma independiente y persisten intactas incluso tras alternar la ejecución con el binario de puntajes Top 3 (`0xA7`) y tras desconectar la alimentación de la FPGA:

```text
[INIT] 3 Ranuras listas en 0x40..0x91 (Magic 0xB8).

=== RANURAS DE GUARDADO (EEPROM ST24C04) ===
  [Ranura 1] Usuario: PAOLA        | Victorias: 3
  [Ranura 2] Usuario: pablo        | Victorias: 1
  [Ranura 3] Usuario: ---          | Victorias: 0
============================================

[Ranura activa: 2] Menu:
  1. Ver las 3 ranuras guardadas
  2. Cambiar ranura activa (1-3)
  3. Registrar nuevo usuario en ranura activa
  4. Sumar +1 victoria en ranura activa
  5. Resetear ranura activa
>

```