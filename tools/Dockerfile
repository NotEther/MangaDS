# 3DS toolchain plus the PC versions of the image libraries, used by the tests.
FROM devkitpro/devkitarm:latest
RUN apt-get update && apt-get install -y --no-install-recommends \
    libjpeg62-turbo-dev libpng-dev zlib1g-dev valgrind && rm -rf /var/lib/apt/lists/*

# WebP decoder, built for the 3DS and for the PC tests (devkitPro has no package for it).
ADD --checksum=sha256:7d6fab70cf844bf6769077bd5d7a74893f8ffd4dfb42861745750c63c2a5c92c \
    https://storage.googleapis.com/downloads.webmproject.org/releases/webp/libwebp-1.5.0.tar.gz /tmp/webp/w.tgz
RUN cd /tmp/webp && tar xzf w.tgz --strip-components=1 && mkdir arm pc && \
    ls src/dec/*.c src/dsp/*.c src/utils/*.c | grep -vE "enc|_mips|_msa|ssim|cost|quant_levels_utils" > files && \
    xargs -P 8 -I{} sh -c '/opt/devkitpro/devkitARM/bin/arm-none-eabi-gcc -O2 -ffunction-sections -fdata-sections -mword-relocations -march=armv6k -mtune=mpcore -mfloat-abi=hard -mtp=soft -I. -c {} -o arm/$(basename {} .c).o' < files && \
    xargs -P 8 -I{} sh -c 'gcc -O2 -g -I. -c {} -o pc/$(basename {} .c).o' < files && \
    /opt/devkitpro/devkitARM/bin/arm-none-eabi-ar rcs /opt/devkitpro/portlibs/3ds/lib/libwebpdecoder.a arm/*.o && \
    ar rcs /usr/local/lib/libwebpdecoder.a pc/*.o && \
    for d in /opt/devkitpro/portlibs/3ds/include /usr/local/include; do mkdir -p $d/webp && cp src/webp/decode.h src/webp/types.h $d/webp/; done && \
    rm -rf /tmp/webp

# makerom turns the app into an installable .cia. Built from source, because the released
# program needs a newer glibc than this image has.
RUN git clone -q --depth 1 -b makerom-v0.19.0 https://github.com/3DSGuy/Project_CTR /tmp/m && cd /tmp/m/makerom && \
    test "$(git rev-parse HEAD)" = "e8f5f529c54ff9b22a2491a480ffa69206bf7b19" && \
    make deps > /tmp/m/log 2>&1 && make program >> /tmp/m/log 2>&1 && \
    install -m 755 bin/makerom /usr/local/bin/makerom && rm -rf /tmp/m

# bannertool makes the HOME Menu icon and banner.
ADD --checksum=sha256:3ae61ff21c7762e75ba37a57f248cc0d6a9d4bff92207c57f7420a86dfbd08e6 \
    https://github.com/carstene1ns/3ds-bannertool/releases/download/1.2.3/bannertool-1.2.3.tar.gz /tmp/b/b.tgz
RUN cd /tmp/b && tar xzf b.tgz --strip-components=1 && cmake -B out -DCMAKE_BUILD_TYPE=Release > log && \
    cmake --build out -j 8 >> log 2>&1 && install -m 755 $(find out -name bannertool -type f | head -1) /usr/local/bin/bannertool && rm -rf /tmp/b
