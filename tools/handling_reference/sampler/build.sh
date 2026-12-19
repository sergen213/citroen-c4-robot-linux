#!/bin/sh
# Builds handling_sampler.exe (own i386 PE, kernel32 only) into $1 (default: this directory).
set -eu
src=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
out=${1:-$src}
mkdir -p "$out"
/usr/bin/llvm-dlltool -m i386 -k -d "$src/kernel32.def" -l "$out/kernel32.lib"
/usr/bin/clang --target=i686-pc-windows-msvc -std=c11 -O1 -ffreestanding -fno-builtin -fno-stack-protector \
    -Wall -Wextra -Werror -Wno-missing-field-initializers -c "$src/handling_sampler.c" -o "$out/handling_sampler.obj"
/usr/bin/lld-link /machine:x86 /subsystem:console /entry:samplerStartup /nodefaultlib /safeseh:no /opt:ref \
    /timestamp:0 /out:"$out/handling_sampler.exe" "$out/handling_sampler.obj" "$out/kernel32.lib"
