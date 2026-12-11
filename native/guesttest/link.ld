/* Layout de um módulo do Switch: text (R-X), ro (R) e data (RW, com .dynamic e o bss no fim), cada um em página própria. */
OUTPUT_FORMAT("elf64-littleaarch64")
OUTPUT_ARCH(aarch64)
ENTRY(_start)
PHDRS { text PT_LOAD FLAGS(5); ro PT_LOAD FLAGS(4); data PT_LOAD FLAGS(6); dyn PT_DYNAMIC; note PT_NOTE; }
SECTIONS {
  . = 0;
  .text : { *(.text.crt0) *(.text .text.*) } :text
  . = ALIGN(0x1000);
  .rodata : { *(.rodata .rodata.*) } :ro
  .note.gnu.build-id : { *(.note.gnu.build-id) } :ro :note
  .rela.dyn : { *(.rela.dyn .rela.*) } :ro
  .dynsym : { *(.dynsym) } :ro
  .dynstr : { *(.dynstr) } :ro
  .hash : { *(.hash) } :ro
  .gnu.hash : { *(.gnu.hash) } :ro
  . = ALIGN(0x1000);
  .data : { *(.data .data.*) } :data
  .data.rel.ro : { *(.data.rel.ro .data.rel.ro.*) } :data
  .got : { *(.got .got.*) } :data
  .dynamic : { *(.dynamic) } :data :dyn
  __bss_start__ = .;
  .bss : { *(.bss .bss.*) *(COMMON) } :data
  . = ALIGN(8);
  __bss_end__ = .;
  /DISCARD/ : { *(.comment) *(.note.GNU-stack) *(.eh_frame*) *(.interp) }
}
