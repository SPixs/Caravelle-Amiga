| À lier au programme. La base de bibliothèque est passée en argument.
.text
.macro call name,offset,count
.globl _RH_\name
_RH_\name:
    move.l %a6,-(%sp)
    move.l 8(%sp),%a6
    move.l 12(%sp),%a0
.if \count > 1
    move.l 16(%sp),%a1
.endif
.if \count > 2
    move.l 20(%sp),%d0
.endif
    jsr \offset(%a6)
    move.l (%sp)+,%a6
    rts
.endm
call Open,-30,2
call Get,-36,2
call Read,-42,3
call Reusable,-48,1
call Close,-54,1
| Version 2 : le quatrième argument passe par A2, que l'appelant garde (convention de GCC et d'Amiga).
.globl _RH_Request
_RH_Request:
    movem.l %a2/%a6,-(%sp)
    move.l 12(%sp),%a6
    move.l 16(%sp),%a0
    move.l 20(%sp),%a1
    move.l 24(%sp),%a2
    jsr -60(%a6)
    movem.l (%sp)+,%a2/%a6
    rts
.globl _RH_Header
_RH_Header:
    movem.l %a2/%a6,-(%sp)
    move.l 12(%sp),%a6
    move.l 16(%sp),%a0
    move.l 20(%sp),%a1
    move.l 24(%sp),%a2
    move.l 28(%sp),%d0
    jsr -66(%a6)
    movem.l (%sp)+,%a2/%a6
    rts
