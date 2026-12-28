# Box3D for Visual C++ 2008

This is [Box3D](https://github.com/erincatto/box3d) 0.2.0, changed so that Visual C++ 2008 compiles it, for 32-bit
Windows 2000 and later. The same files are still C17 for other compilers. Nothing it calculates has changed: Box3D's own
tests pass, and the hashes of the simulations in them are the ones that it gives elsewhere.

Visual C++ 2008 has neither C99 nor C11, so there the `.c` files are compiled as C++ (`/TP`), and are written in what the
two languages share:

- `(b3Vec3){ x, y, z }` is `b3Vec3_Make(x, y, z)`, and so on, and initializers have no `.name =`. The functions follow
  the structs in the headers.
- `{ 0 }` is `B3_ZERO_INIT`, and pointers from `void*` have casts.
- `include/box3d/compat.h` has the macros for this, and what the compiler's library lacks, such as `isfinite` and `roundf`.
- This folder has `stdint.h`, `stdbool.h` and `inttypes.h`. Only Visual C++ 2008 may have it on its include path.
- `platform.h` and `ctz.h` have 32-bit x86 versions of 64-bit atomics and bit counts, and `timer.c` calls nothing newer than Windows 2000.

The flags are:

```
cl /TP /EHsc /O2 /fp:strict /fp:except- /DBOX3D_DISABLE_SIMD /Iinclude /Isrc /Ivc2008
```

Without SSE, the processor calculates with more digits than a `float` has, and simulations take another course. `/fp:strict`
keeps the compiler from adding to that, and `b3SetFloatPrecision()`, which is new, sets the processor. Call it before
Box3D, and `b3RestoreFloatPrecision()` after, as `double` has fewer digits in between. It does nothing elsewhere.

`BOX3D_DISABLE_SIMD` is needed.
