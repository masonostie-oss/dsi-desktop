#!/bin/bash
# build.sh OUT [SOURCE]   makes a PC program from the desktop's own code.
# SOURCE is an arm9/source folder (this checkout's when left out).
here=$(cd "$(dirname "$0")" && pwd); O=$1; S=$(cd "${2:-$here/../../arm9/source}" && pwd); B=$O.d
rm -rf "$B"; mkdir -p "$B"; B=$(cd "$B" && pwd); brain=$S/../data/poppol_brain.bin
printf '#pragma once\n#include <stdint.h>\n#define poppol_brain_bin_size %d\nextern const uint8_t poppol_brain_bin[];\n' $(stat -c %s "$brain") > "$B/poppol_brain_bin.h"
printf '.section .rodata\n.global poppol_brain_bin\n.balign 16\npoppol_brain_bin:\n.incbin "%s"\n.section .note.GNU-stack,"",@progbits\n' "$brain" > "$B/brain.s"
SAN=${SAN:-undefined}
F="-funsigned-char -O1 -g -w -std=gnu17 -U_FORTIFY_SOURCE -fsanitize=$SAN -I$here/inc -I$B -I$S -I$S/../../common"
for f in "$S"/*.c "$here/sim.c" "$B/brain.s"; do
    n=$(basename "$f")
    case $n in net.c|xfer.c|music.c|sound.c|launch.c) continue;; esac    # sim.c stands in for these
    gcc $F $([ $n = sim.c ] || echo -Dmain=app_main) -c "$f" -o "$B/$n.o" || touch "$B/failed" &
done; wait
[ -e "$B/failed" ] && exit 1
W=$(for w in fopen opendir stat rename remove unlink rmdir mkdir chdir getcwd time statvfs fwrite; do echo -n "-Wl,--wrap=$w "; done)
gcc -fsanitize=$SAN $W "$B"/*.o -lm -o "$O"
