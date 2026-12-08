#include "dos2_api.h"

void dos_call(void) __naked
{
    __asm
        call    _win_release    ; pagina 2 volta ao segmento do TPA antes do DOS
        push    ix
        push    iy
        ld      a,(_dos_regs+0)
        ld      c,a
        ld      a,(_dos_regs+1)
        ld      b,a
        ld      a,(_dos_regs+3)
        ld      e,a
        ld      a,(_dos_regs+4)
        ld      d,a
        ld      a,(_dos_regs+5)
        ld      l,a
        ld      a,(_dos_regs+6)
        ld      h,a
        ld      a,(_dos_regs+2)
        ld      ix,(_dos_regs+7)
        call    0x0005
        ld      (_dos_regs+9),a
        ld      (_dos_regs+15),ix
        ld      a,b
        ld      (_dos_regs+10),a
        ld      a,c
        ld      (_dos_regs+19),a
        ld      a,e
        ld      (_dos_regs+11),a
        ld      a,d
        ld      (_dos_regs+12),a
        ld      a,l
        ld      (_dos_regs+13),a
        ld      a,h
        ld      (_dos_regs+14),a
        ld      (_dos_regs+17),iy
        pop     iy
        pop     ix
        ret
    __endasm;
}
