# The system functions our test program asks for. 0x80000002 marks an RPL import section.
.section .fimport_coreinit, "ax", @0x80000002
.align 4
.long 1, 0
.string "coreinit"
.align 3
.global OSConsoleWrite
.type OSConsoleWrite, @function
OSConsoleWrite: .long 0, 0
