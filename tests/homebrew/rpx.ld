/* Puts our test program where Wii U programs live. */
ENTRY(start)
SECTIONS {
  . = 0x02000000;
  .text : { *(.text .text.*) }
  . = 0x10000000;
  .rodata : { *(.rodata .rodata.* .sdata2 .sdata2.*) }
  .data ALIGN(4096) : { *(.data .data.* .sdata .sdata.*) }
  .tdata ALIGN(64) : { *(.tdata) }
  .tbss : { *(.tbss) }
  .bss ALIGN(64) : { *(.bss .bss.* .sbss .sbss.* COMMON) }
  . = 0xC0000000;
  .fimport_coreinit ALIGN(16) : { KEEP(*(.fimport_coreinit)) *(.fimport_coreinit.*) }
  /DISCARD/ : { *(.comment .gnu.attributes .eh_frame .note*) }
}
