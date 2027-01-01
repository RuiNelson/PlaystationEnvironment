# Third-party notices

`PlaystationEnvironment` is under the MIT licence in [`LICENSE`](LICENSE). What follows
is by others and has terms of its own.

## In this repository

### font8x8

The font of captures and of the controls screen,
`include/PlaystationEnvironment/util/font/FontData.hpp`, is the basic Latin part of
[font8x8](https://github.com/dhepper/font8x8) by Daniel Hepper, after Marcel Sondaar and
IBM's VGA fonts. It is in the public domain.

### Human Base Meshes

The head, neck and eyes in `examples/lost_island/blender/head/head.blend`, from which the face in
`examples/lost_island/assets/PORTRAIT.BIN` was made, are from Blender's
[Human Base Meshes](https://www.blender.org/download/demo-files/), version 1.4, by the Blender community
and Blender Studio; these models are by Dan Ulrich. They are in the public domain (CC0).

## Built into the library

CMake downloads these, or finds SDL3 installed. They become part of the library or of
the program that uses it. yaml-cpp's notice has to go with such a program, also in binary
form.

### SDL3

Window, input and sound. <https://libsdl.org>

```
Copyright (C) 1997-2026 Sam Lantinga <slouken@libsdl.org>

This software is provided 'as-is', without any express or implied
warranty.  In no event will the authors be held liable for any damages
arising from the use of this software.

Permission is granted to anyone to use this software for any purpose,
including commercial applications, and to alter it and redistribute it
freely, subject to the following restrictions:

1. The origin of this software must not be misrepresented; you must not
   claim that you wrote the original software. If you use this software
   in a product, an acknowledgment in the product documentation would be
   appreciated but is not required.
2. Altered source versions must be plainly marked as such, and must not be
   misrepresented as being the original software.
3. This notice may not be removed or altered from any source distribution.
```

### yaml-cpp

`controls.yaml`. <https://github.com/jbeder/yaml-cpp>

```
Copyright (c) 2008-2015 Jesse Beder.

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

It contains an adjusted copy of [dragonbox](https://github.com/jk-jeon/dragonbox),
Copyright (c) 2020-2024 Junekey Jeon, who licensed that under the same MIT terms for
yaml-cpp.

### zlib

Compression, for libpng. <https://zlib.net>

```
 (C) 1995-2024 Jean-loup Gailly and Mark Adler

  This software is provided 'as-is', without any express or implied
  warranty.  In no event will the authors be held liable for any damages
  arising from the use of this software.

  Permission is granted to anyone to use this software for any purpose,
  including commercial applications, and to alter it and redistribute it
  freely, subject to the following restrictions:

  1. The origin of this software must not be misrepresented; you must not
     claim that you wrote the original software. If you use this software
     in a product, an acknowledgment in the product documentation would be
     appreciated but is not required.
  2. Altered source versions must be plainly marked as such, and must not be
     misrepresented as being the original software.
  3. This notice may not be removed or altered from any source distribution.
```

### libpng

PNG captures. <http://www.libpng.org/pub/png/libpng.html>

```
PNG Reference Library License version 2
---------------------------------------

 * Copyright (c) 1995-2025 The PNG Reference Library Authors.
 * Copyright (c) 2018-2025 Cosmin Truta.
 * Copyright (c) 2000-2002, 2004, 2006-2018 Glenn Randers-Pehrson.
 * Copyright (c) 1996-1997 Andreas Dilger.
 * Copyright (c) 1995-1996 Guy Eric Schalnat, Group 42, Inc.

The software is supplied "as is", without warranty of any kind,
express or implied, including, without limitation, the warranties
of merchantability, fitness for a particular purpose, title, and
non-infringement.  In no event shall the Copyright owners, or
anyone distributing the software, be liable for any damages or
other liability, whether in contract, tort or otherwise, arising
from, out of, or in connection with the software, or the use or
other dealings in the software, even if advised of the possibility
of such damage.

Permission is hereby granted to use, copy, modify, and distribute
this software, or portions hereof, for any purpose, without fee,
subject to the following restrictions:

 1. The origin of this software must not be misrepresented; you
    must not claim that you wrote the original software.  If you
    use this software in a product, an acknowledgment in the product
    documentation would be appreciated, but is not required.

 2. Altered source versions must be plainly marked as such, and must
    not be misrepresented as being the original software.

 3. This Copyright notice may not be removed or altered from any
    source or altered source distribution.
```

## Only for development

Nothing of these is in this repository or in the library.

| What | Licence | For |
| --- | --- | --- |
| [Beetle PSX](https://github.com/libretro/beetle-psx-libretro) | GPL-2.0 | the reference emulator, which `tools/beetle` downloads and builds as a program of its own; `tests/vectors` has what it answered |
| [OpenBIOS](https://github.com/pcsx-redux/nugget) | MIT | the BIOS inside Beetle PSX |
| [PSn00bSDK](https://github.com/Lameguy64/PSn00bSDK) | MPL-2.0 | builds the PS1 programs that `tools/beetle` compares |

The hardware is described in [psx-spx](https://psx-spx.consoledev.net/), after Martin
Korth's specifications.

PlayStation is a trademark of Sony Interactive Entertainment, which has nothing to do
with this project.
