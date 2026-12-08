foreach id [after info] { catch {after cancel $id} }
proc w {t} { after time $t [info coroutine]; yield }
proc lastline {} { set l ""; foreach x [split [get_screen] "\n"] { if {[string trim $x] ne ""} { set l [string trimright $x] } }; return $l }
proc waitprompt {} { w 2; for {set i 0} {$i < 900} {incr i} { if {[regexp {^[A-H]:\\.*>$} [lastline]]} { return $i }; w 1 }; return -1 }
proc go {} {
    set sp {C:/Users/nivardo/AppData/Local/Temp/claude/468ffde2f325d8d9/6c3b3f19-8d2b-42bf-b6e5-b7a1c57a5337/scratchpad}
    diskmanipulator chdir hda1 /
    diskmanipulator import hda1 C:/Users/nivardo/AppData/Local/Temp/claude/468ffde2f325d8d9/6c3b3f19-8d2b-42bf-b6e5-b7a1c57a5337/scratchpad/sys/COMMAND2.COM
    diskmanipulator import hda1 C:/Users/nivardo/AppData/Local/Temp/claude/468ffde2f325d8d9/6c3b3f19-8d2b-42bf-b6e5-b7a1c57a5337/scratchpad/sys/MSXDOS.SYS
    diskmanipulator import hda1 C:/Users/nivardo/AppData/Local/Temp/claude/468ffde2f325d8d9/6c3b3f19-8d2b-42bf-b6e5-b7a1c57a5337/scratchpad/sys/NEXTOR.SYS
    diskmanipulator mkdir hda1 /SDCC
    diskmanipulator mkdir hda1 /SDCC/UNZIPLFN
    diskmanipulator chdir hda1 /SDCC/UNZIPLFN
    diskmanipulator mkdir hda1 /SDCC/UNZIPLFN/FULL
    diskmanipulator chdir hda1 /SDCC/UNZIPLFN/FULL
    diskmanipulator import hda1 $sp/f14/F01.TXT
    diskmanipulator import hda1 $sp/f14/F02.TXT
    diskmanipulator import hda1 $sp/f14/F03.TXT
    diskmanipulator import hda1 $sp/f14/F04.TXT
    diskmanipulator import hda1 $sp/f14/F05.TXT
    diskmanipulator import hda1 $sp/f14/F06.TXT
    diskmanipulator import hda1 $sp/f14/F07.TXT
    diskmanipulator import hda1 $sp/f14/F08.TXT
    diskmanipulator import hda1 $sp/f14/F09.TXT
    diskmanipulator import hda1 $sp/f14/F10.TXT
    diskmanipulator import hda1 $sp/f14/F11.TXT
    diskmanipulator import hda1 $sp/f14/F12.TXT
    diskmanipulator import hda1 $sp/f14/F13.TXT
    diskmanipulator import hda1 $sp/f14/F14.TXT
    diskmanipulator chdir hda1 /SDCC/UNZIPLFN
    diskmanipulator import hda1 C:/FTP/MSX2_SDCC/PROJETOS/UNZIPLFN/build/UNZIPLFN.COM
    diskmanipulator import hda1 C:/FTP/MSX2_SDCC/PROJETOS/UNZIPLFN/teste/TEST2.ZIP
    reset; w 30
    set ::throttle off
    type_via_keybuf "cd \\sdcc\\unziplfn\r"; w 2
    type_via_keybuf "dir full /w\r"; waitprompt
    set f [open $sp/dir_antes.txt w]; puts $f [get_screen]; close $f
    type_via_keybuf "cls\r"; w 1
    type_via_keybuf "unziplfn test2.zip /d:full /v *demo*\r"; waitprompt
    set f [open $sp/saida14b.txt w]; puts $f [get_screen]; close $f
    type_via_keybuf "cls\r"; w 1
    type_via_keybuf "dir full /w\r"; waitprompt
    set f [open $sp/dir_depois.txt w]; puts $f [get_screen]; close $f
    set f [open $sp/done14 w]; puts $f ok; close $f
    exit
}
proc go_safe {} { if {[catch {go} err]} { set f [open {C:/Users/nivardo/AppData/Local/Temp/claude/468ffde2f325d8d9/6c3b3f19-8d2b-42bf-b6e5-b7a1c57a5337/scratchpad/erro14.txt} w]; puts $f $::errorInfo; close $f; exit } }
coroutine goco go_safe

