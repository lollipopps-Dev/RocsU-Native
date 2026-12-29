/* For trying the Cancel button: large, so building takes a moment, and it never ends by itself. No Nintendo code. */
.text
.macro filler
/* 8 x COUNT instructions that never run. The app's copy is large, the one for Linux tests small. */
.rept COUNT
  lwz 5, 8(1)
  add 6, 5, 4
  cmpwi 6, 100
  bne . + 8
  stw 6, 12(1)
  rlwinm 7, 6, 3, 0, 28
  fmadds 1, 2, 3, 4
  blr
.endr
.endm
#ifdef FAR  /* the program comes after the filler, far from the system functions */
  filler
#endif
.global start
start:
  lis 3, message@ha
  addi 3, 3, message@l
  li 4, message_end - message
  bl OSConsoleWrite
1: addi 5, 5, 1
  b 1b
#ifndef FAR
  filler
#endif
.section .rodata
message: .ascii "This program never stops by itself. Press Cancel.\n"
message_end:
.data
.long 1  /* the RPX tool needs a .data section */
