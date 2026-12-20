#!/bin/bash
# Packs the finished build into an installable MangaDS.cia. Runs inside the build container.
set -e
bannertool makebanner -i assets/banner.png -a assets/banner.wav -o build/banner.bnr
makerom -f cia -o MangaDS.cia -elf MangaDS.elf -rsf tools/app.rsf -icon MangaDS.smdh \
    -banner build/banner.bnr -target t -exefslogo
