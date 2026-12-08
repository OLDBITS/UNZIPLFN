#pragma codeseg HOME

void msxdos_start(void) __naked
{
    __asm
        call    _msxdos_gsinit
        call    _main
        ret
    __endasm;
}

void msxdos_gsinit(void) __naked
{
    __asm
        ld      bc,#l__DATA
        ld      a,b
        or      a,c
        jr      Z,zeroed_data
        ld      hl,#s__DATA
        ld      (hl),#0
        dec     bc
        ld      a,b
        or      a,c
        jr      Z,zeroed_data
        ld      e,l
        ld      d,h
        inc     de
        ldir
zeroed_data:
        ld      bc,#l__INITIALIZER
        ld      a,b
        or      a,c
        jr      Z,gsinit_done
        ld      de,#s__INITIALIZED
        ld      hl,#s__INITIALIZER
        ldir
gsinit_done:
        ret
    __endasm;
}
