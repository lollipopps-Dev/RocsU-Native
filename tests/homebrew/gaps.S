/* For "Check game": a program with planted gaps. No Nintendo code, only the names of system functions. */
.text
.global start
start:
  bl OSConsoleWrite
  bl OSDoesNotExist
  bl helper
  lis 3, table@ha
  lwz 3, table@l(3)
  mtctr 3
  bctr                       /* the report must follow this through the table */
  .long 0x04000001           /* data between functions: not an unknown instruction */
helper:
#ifndef NO_DATA                  /* without it: only functions are missing */
  lis 4, OSSomeData@ha
  addi 4, 4, OSSomeData@l
#endif
  cmpwi 4, 0
  beq 1f
  blr
1: .long 0x00000FFE          /* planted: no such instruction */
  .long 0x04000003           /* nobody gets here */
fromTable:
  bl OSDoesNotExist
  bl DoesNotExist
  blr
.data
table: .long fromTable
.section .fimport_coreinit, "ax", @0x80000002
.align 4
.long 4, 0
.string "coreinit"
.align 3
.macro import name
.global \name
.type \name, @function
\name: .long 0, 0
.endm
import OSConsoleWrite
import OSDoesNotExist
import DoesNotExist
import NeverUsed
#ifndef NO_DATA
.section .dimport_coreinit, "a", @0x80000002
.align 4
.long 1, 0
.string "coreinit"
.align 3
.global OSSomeData
.type OSSomeData, @object
OSSomeData: .long 0, 0
#endif
