ENTRY(_start)
MEMORY {
    RAM (rwx) : ORIGIN = 0x00000000, LENGTH = 4K
}
SECTIONS {
    .text : {
        *(.init)
        *(.text*)
        *(.rodata*)
    } > RAM
    .data : {
        *(.data*)
    } > RAM
    .bss : {
        *(.bss*)
        *(COMMON)
    } > RAM
}