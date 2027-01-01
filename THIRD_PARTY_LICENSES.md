# Third-party licences

## SameBoy

https://github.com/LIJI32/SameBoy

Parts of these files follow or are ported from SameBoy:

- `src/APU/APU.cpp`, `src/APU/APU.h`
- `src/PPU/PPU.cpp`, `src/PPU/PPU.h`
- `src/Memory/MemoryBus.cpp`, `src/Memory/MemoryBus.h`
- `src/CPU/CPU.cpp`, `src/CPU/CPU_INS.h`
- `src/TIMER/timer.cpp`
- `src/JOYPAD/JOYPAD.cpp`

SameBoy is under the Expat License:

```
Expat License

Copyright (c) 2015-2026 Lior Halphon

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

## Dear ImGui

Used for the menus and windows. MIT License.

```
The MIT License (MIT)

Copyright (c) 2014-2026 Omar Cornut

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

## SDL 3

Used for the window, sound, input and file dialogs. The `.deb`, `.rpm` and Windows packages have it built in.
zlib License.

```
Copyright (C) 1997-2025 Sam Lantinga <slouken@libsdl.org>
  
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

## Fonts

These ship in `assets/fonts/`, unchanged.

| Font | Copyright | License |
|---|---|---|
| Roboto Medium | Copyright 2011 Google Inc. | [Apache 2.0](licenses/Apache-2.0.txt) |
| Droid Sans | Digitized data copyright © 2007, Google Corporation | [Apache 2.0](licenses/Apache-2.0.txt) |
| Cousine | Digitized data copyright (c) 2010 Google Corporation | [SIL OFL 1.1](licenses/OFL-1.1.txt) |
| Karla | Copyright (c) 2011, Jonathan Pinhorn, with Reserved Font Names "Karla" and "Karla Tamil" | [SIL OFL 1.1](licenses/OFL-1.1.txt) |

## LZMA SDK (7z reading)

https://github.com/ip7z/7zip (release 26.07)

The files in `third_party/lzma/` are unmodified. Igor Pavlov placed them in the
public domain; the text is in `licenses/LZMA-SDK.txt`.
