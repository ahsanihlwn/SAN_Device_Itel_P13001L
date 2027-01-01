ENTRY(_Head)
SECTIONS {
  . = 0;
  .text : { KEEP(*(.head)) *(.text .text.*) }
  .rodata : { *(.rodata .rodata.*) }
  .data : { *(.data .data.*) }
  .bss : { *(.bss .bss.* COMMON) }
  .shimstack : { *(.shimstack) }
  . = ALIGN(16);
  _Payload = .;
  /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) }
}
