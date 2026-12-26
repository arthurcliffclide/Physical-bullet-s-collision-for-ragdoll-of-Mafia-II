#!/bin/sh
# Run get_physx_headers.sh first.
set -e
mkdir -p out
F="--target=i686-pc-windows-msvc -std=c++17 -O2 -msse2 -mfpmath=sse -fno-math-errno -fno-exceptions -fno-rtti -fno-stack-protector -fms-extensions -fno-builtin-memcpy -fno-builtin-memset -ffreestanding -isystem shim -include shim/prelude.h -I physx -DWIN32 -D_WIN32 -DNX32 -Wno-everything"
llvm-dlltool -m i386 -k -d lib/kernel32.def -l lib/kernel32.lib && llvm-dlltool -m i386 -k -d lib/user32.def -l lib/user32.lib &&
clang++ $F -c src/BulletRagdoll.cpp -o out/BulletRagdoll.obj &&
lld-link /dll /nodefaultlib /entry:DllMain /machine:x86 /subsystem:windows /safeseh:no /out:out/BulletRagdoll.asi out/BulletRagdoll.obj lib/kernel32.lib lib/user32.lib
