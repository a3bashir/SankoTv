# SankoTV - third-party notices

Started 2026-11-29 (Camera Phase 3, round 3A) with the two libraries that round adds. **This is not yet the
complete list of what SankoTV ships**: Qt, FFmpeg, the Windows encoder, the brushes, the fonts and the rest
are HANDOFF.md's "BEFORE SELLING" items 1 to 11, still open; item 9 ("a full third-party notice list is its
own task") is where the rest of this file comes from. Nothing here is legal advice.

**Since round 3B (2026-11-29) the three entries below are compiled into SankoTV.exe** (the 3D layer reads
models with them), so from here on their notices have to go with every copy of SankoTV. The user's word of
that day: a place where customers can read the notices stays on the BEFORE SELLING list (item 16).

Each entry: what it is, where it came from (the exact release and the file's SHA-256), what SankoTV uses it
for, and its copyright notice and licence text as its author wrote them. MIT asks that "the above copyright
notice and this permission notice shall be included in all copies or substantial portions of the Software":
this file is where SankoTV includes them, and it must ship with the application (how - an About box, a file
beside the exe - is not built yet; noted in BEFORE SELLING).

---

## cgltf 1.15

- What: a single-file glTF 2.0 parser in C. `app/third_party/cgltf/cgltf.h`
- From: https://github.com/jkuhlmann/cgltf , release tag `v1.15` (commit
  `360db1a95480fe102ae9c69b27c5d101167ff5ba`, 2025-02-09), fetched 2026-11-29.
  `cgltf.h` SHA-256 `e378a21c084bf1f288bb799de827bb26906efb024255f1ecf1705ea13f11c6ec`;
  its `LICENSE` SHA-256 `f619925f80ef862497aaf8e8155ef218fa6a2190055129523ca3df9119a9ba95`. Unchanged.
- Used for: reading `.gltf` and `.glb` model files (`app/src/scene3d/GltfReader.cpp`).
- Linked into: the engine library `SankoScene3D` - in round 3A the Camera test family and the measuring
  tool only; SankoTV.exe since round 3B (2026-11-29).
- Licence: MIT.

```
Copyright (c) 2018-2021 Johannes Kuhlmann

Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated documentation files (the "Software"), to deal in the Software without restriction, including without limitation the rights to use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of the Software, and to permit persons to whom the Software is furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
```

## jsmn (inside cgltf.h)

- What: a JSON tokenizer in C, copied by cgltf's author into `cgltf.h` (the sections marked
  "-- jsmn.h start --" and "-- jsmn.c start --"). It compiles into SankoTV with cgltf.
- From: https://github.com/zserge/jsmn , as embedded in cgltf 1.15 (the same file and hash as above).
- Used for: cgltf's reading of a glTF file's JSON.
- Licence: MIT, as `cgltf.h` records it:

```
Copyright (c) 2010 Serge A. Zaitsev

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in
all copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
THE SOFTWARE.
```

## fast_obj 1.3

- What: a single-file Wavefront OBJ (and .mtl) reader in C. `app/third_party/fast_obj/fast_obj.h`
- From: https://github.com/thisistherk/fast_obj , release tag `v1.3` (commit
  `42629f744269e004907a6fb4f16c6c7f69acc586`, 2024-06-04), fetched 2026-11-29.
  `fast_obj.h` SHA-256 `9b3380a6d17ae901081f76f7d86de037d63631db815b5a8936b56210426f14f0`;
  its `LICENSE` SHA-256 `ba17b3a33e8557c3a0aaabbd687f7d5873b8690e82656c4d73c63b9b4d963392`. Unchanged.
- Used for: reading `.obj` model files with their `.mtl` (`app/src/scene3d/ObjReader.cpp`).
- Linked into: the engine library `SankoScene3D`, as cgltf.
- Licence: MIT. The repository's `LICENSE` file and the header's own notice name the author two ways
  ("thisistherk", his GitHub name, and "Richard Knight"); both are given, as written.

The repository's `LICENSE` file:

```
MIT License

Copyright (c) 2018 thisistherk

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```

The notice at the top of `fast_obj.h` (the same permission text, under this line):

```
fast_obj

Version 1.3

MIT License

Copyright (c) 2018-2021 Richard Knight
```
