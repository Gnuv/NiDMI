/* Text first (instructions and their literals, reached by the instruction bus), then data (the
 * data bus): the loader relocates a pointer into the first by the code alias of the PSRAM, into
 * the second by its data alias. Linked at 0x42000000, in the code's 1 GB region (a windowed call
 * into the firmware keeps its return), and moved by a delta at load; __text_end says where the
 * two parts meet. */
ENTRY(nidmi_module_header)
SECTIONS {
  . = 0x42000000;
  .header : { KEEP(*(.image_header)) }
  .text ALIGN(4) : { *(.literal .literal.* .text .text.*) }
  __text_end = ALIGN(4);
  .data ALIGN(4) : { *(.rodata .rodata.* .data .data.* .sdata .sdata.*) }
  .bss ALIGN(4) : { *(.bss .bss.* .sbss .sbss.* COMMON) }
  __image_end = .;
  /* A static constructor would never run: the loader calls none (§408). Refused, not loaded broken. */
  .init_array : { KEEP(*(.init_array .init_array.* .ctors .ctors.*)) }
  ASSERT(SIZEOF(.init_array) == 0, "un constructeur statique : le chargeur ne le lance pas (MESURES 408)")
  /DISCARD/ : { *(.eh_frame*) *(.comment) *(.xtensa.info) *(.xt.*) }
}
