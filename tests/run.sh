#!/bin/bash
# Runs every PC test inside the mangads-build container. Usage: run.sh SAMPLES_DIR SHOTS_DIR
set -u
samples=$1 shots=$2
flags="-std=gnu++17 -g -O1 -Wall -Wextra -D_GLIBCXX_ASSERTIONS -fsanitize=undefined -fno-sanitize-recover"
libs="-ljpeg -lpng -lwebpdecoder -lz -pthread"
mkdir -p /tmp/o "$shots"
export JSIMD_FORCENONE=1  # the 3DS uses libjpeg's plain C code, so test that too
for f in source/core/*.cpp source/ui/*.cpp source/*.cpp tests/test_core.cpp tests/test_ui.cpp; do
    echo "$f"
done | grep -v source/main.cpp | xargs -P 8 -I{} sh -c 'g++ '"$flags"' -c {} -o /tmp/o/$(basename {} .cpp).o' || exit 1
core=$(for f in source/core/*.cpp; do echo /tmp/o/$(basename $f .cpp).o; done)
ui=$(for f in source/ui/*.cpp source/[!m]*.cpp; do echo /tmp/o/$(basename $f .cpp).o; done)
g++ -fsanitize=undefined /tmp/o/test_core.o $core $libs -o /tmp/test_core || exit 1
g++ -fsanitize=undefined /tmp/o/test_ui.o $core $ui $libs -o /tmp/test_ui || exit 1

# Each run works on its own copy, because the tests move and rewrite files.
cp -r "$samples" /tmp/a
cp -r "$samples/lib" /tmp/b
(timeout 300 valgrind -q --error-exitcode=9 /tmp/test_core /tmp/a "$shots"; echo "core exit $?") > /tmp/core.log 2>&1 &
(MDS_ROOT=/tmp/b timeout 500 valgrind -q --error-exitcode=9 /tmp/test_ui /tmp/b "$shots"; echo "ui exit $?") > /tmp/ui.log 2>&1 &
# Optional real book: pictures of it in the library, and how well it shrinks.
if [ -f "$samples/../book/b.cbz" ]; then
    g++ -std=gnu++17 -O2 tests/check_cbz.cpp source/core/*.cpp $libs -o /tmp/check &&
    mkdir -p /tmp/real/manga/Клинок /tmp/real/data/covers /tmp/w1 /tmp/w2 &&
    cp "$samples/../book/b.cbz" "/tmp/real/manga/Том 1.cbz" &&
    cp "$samples/../book/b.cbz" /tmp/w1/a.cbz && cp "$samples/../book/b.cbz" /tmp/w2/a.cbz &&
    { MDS_ROOT=/tmp/real /tmp/test_ui /tmp/real "$shots" demo &
      (/tmp/check --shrink /tmp/w1/a.cbz 640 78; /tmp/check "/tmp/w1/a (640px 78).cbz" "$shots" 10 | tail -1) > /tmp/w1.log 2>&1 &
      /tmp/check --shrink /tmp/w2/a.cbz 800 82 > /tmp/w2.log 2>&1 & }
fi
wait
cat /tmp/w1.log /tmp/w2.log 2>/dev/null
head -c 5000 /tmp/core.log
head -c 5000 /tmp/ui.log
! grep -qE "exit [1-9]" /tmp/core.log /tmp/ui.log
