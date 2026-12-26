# BulletRagdoll v0.6 (Mafia II, 2010, Steam)

ASI plugin (32-bit) that makes ragdolls react physically to bullet hits.

## What the plugin does

- Checks the bytes at `C_HumanInventory::DoShot` in `mafia2.exe`. If they do not match the supported version, the plugin turns itself off.
- Hooks that function and the raycast / simulate methods of the PhysX 2.8.3 scene, in the memory of the game process only.
- Finds the ragdoll body hit by the bullet and applies an impulse to it and to the bodies jointed to it.

## What it does not do

- No network access, no other processes, no registry, no autorun, no packing or obfuscation.
- It imports functions only from `kernel32.dll` and `user32.dll`.
- It does not modify game files, saves or the Steam API.
- Files used: reads `BulletRagdoll.ini`, and writes `BulletRagdoll.log` next to the plugin only when `LogLevel` is above 0 (0 in the release).

Scanners may flag it because it hooks functions in memory (`VirtualProtect`, `VirtualAlloc`), like most ASI plugins, and because it is an unsigned DLL built without the C runtime.

## Build steps

Tested on Ubuntu with clang / lld 18.1.3.

```sh
sudo apt install clang lld llvm git python3
sh get_physx_headers.sh   # downloads PhysX 2.8 headers from a public repository
sh build.sh               # result: out/BulletRagdoll.asi
```

With clang 18.1.3 the result matches the released file byte for byte, except for the build timestamp.

SHA-256 of the released `BulletRagdoll.asi`:
`ab2ac1f0baef239d6c0b133e23309d0d93dd677a70aebde082f2691a14ed7990`

The PhysX SDK headers belong to NVIDIA and are not included here.

## Files

- `src/BulletRagdoll.cpp` - full plugin source
- `shim/` - minimal replacements for C runtime headers
- `lib/*.def` - lists of the Windows functions used
- `BulletRagdoll.ini`, `ReadMe.txt` - the same files as in the release archive

## AI disclosure

The code was written with the help of Claude (Anthropic).
