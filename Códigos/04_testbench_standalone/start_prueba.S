.section .init
.globl _start
_start:
    li sp, 0x00001000      /* Pila al final de los primeros 4 KB de BRAM */
    call main
1:
    j 1b