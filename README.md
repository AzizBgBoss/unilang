# unilang

A custom low-level bytecode ISA (`uniClang`) targeting NDS/GBA-class and
Arduino-class hardware, a small C-like compiler that emits bytecode, and a
portable C VM with an SDL2 desktop host and embedded-target callbacks.

- `compiler.py` — compiles supported C-like source into `.ulc` bytecode
- `preprocessor.py` — handles source preprocessing (`#include`, `#define`,
  conditional compilation, and related directives)
- `C-interpreter/unilang.h` — a header-only C implementation of the VM, for
  Arduino/embedded targets; graphics, keyboard, timing, and I/O are all
  optional host callbacks (see Section 3)
- `C-interpreter/main.c` — an SDL2 example host wiring `unilang.h` up to a
  desktop window
- `examples/` — programs demonstrating games, graphics, numeric types, and
  multi-file projects; see [the examples index](examples/README.md)
- `docs/` — navigable C-like language, bytecode, instruction, and VM host
  references; start at [the documentation index](docs/README.md)

## Quick start

Install Python and `pycparser`, then compile an example:

```sh
python -m pip install pycparser
python compiler.py examples/cube3d/cube3d.c -o examples/cube3d/cube3d.ulc
```

To run it on a desktop, install an SDL2 development package and a C compiler,
build the SDL host, and launch the bytecode:

```sh
cc -std=c11 -O2 C-interpreter/main.c -o C-interpreter/main \
  $(pkg-config --cflags --libs sdl2) -lm
C-interpreter/main examples/cube3d/cube3d.ulc
# Resize the window freely; the VM display scales proportionally with letterboxing.
C-interpreter/main examples/cube3d/cube3d.ulc --window-size 800x600
# Add --net after the bytecode filename to enable SDL TCP/UDP/HTTP networking.
C-interpreter/main examples/network/pong_host.ulc --net
```

The same commands work in WSL/Linux. Rebuild the SDL host whenever VM or
interpreter source changes; the checked-in executable may be out of date.
On Windows, link the Winsock library (`-lws2_32`) when building the desktop
host. `main.c` enables the POSIX feature declarations it needs before system
headers, so the command also builds with strict `-std=c11` on Linux and WSL.

## Optional host networking hooks

The VM exposes an optional host-owned network state blob through
`ULVM_set_net()`. Networking opcodes are nonblocking and RAM-bounded. The
reference implementation in `C-interpreter/unilang.h` provides an in-memory
UDP loopback backend. The SDL desktop host can install a nonblocking
TCP/UDP/HTTP socket backend and LAN discovery from `C-interpreter/net_sockets.h`
when launched with `--net`; networking is disabled by default. Bytecode
detects support with `isflagsupported(15, 1)`. See the [host integration guide](docs/vm/host-integration.md#optional-networking)
for the current API and limitations.

```c
ULVMNet net;
ULVM_net_init(&net);
UnilangVM vm = {0};
ULVM_init(&vm, output_char, read_byte);
ULVM_set_net(&vm, &net);

int handle = ULVM_net_open(&net, ULVM_NET_KIND_UDP, 5000, "127.0.0.1", 5001, 0);
```

---

## 1. The unilang machine model

- **Byte-addressable memory.** Every address is a byte offset. Loads/stores
  come in fixed widths (1, 2, or 4 bytes) via dedicated opcodes
  (`loadreg8/16/32`, `storereg8/16/32`, etc.) rather than a generic
  variable-width `mem` operand. The C VM bounds-checks memory access; addresses
  do not wrap.
- **16 general-purpose 32-bit registers** (`r0`-`r15`) do integer arithmetic,
  logic, and comparison. Floating-point opcodes operate on typed values in
  memory. Memory is byte-addressed, with integer load/store widths of 8/16/32
  bits and 64-bit double values handled by the float/copy opcodes.
- **Memory size** is set with the `ULVM_MEM_SIZE` macro, defined before
  `#include "unilang.h"`.
- **Flags** (separate from `mem`) configure hardware capabilities, packed as
  4-bit fields:
  - **Flag 0 — graphics**: `0` disabled, `1` mono 64x64, `2` 2-bit grayscale
    64x64 (4 shades), `3` 2-bit RGB555 palette 64x64, `4` 8-bit color 64x64,
    `5` 8-bit RGB555 palette 64x64, `6` mono 128x64, `7` 2-bit grayscale
    128x64 (4 shades), `8` 2-bit RGB555 palette 128x64, `9` 8-bit color
    128x64, `10` 8-bit RGB555 palette 128x64, `11` 16-bit RGB555 128x128,
    `12` 16-bit RGB555 256x128. The SDL host interprets grayscale values as
    four shades and 8-bit color as RGB332. In the palette modes (3, 5, 8, 10)
    pixel values are palette indices (0-3 or 0-255) that the host resolves
    to RGB555 through `setpalette`.
  - **Flag 1 — keyboard**: `0` disabled, `1` NES-style
    (Up/Down/Left/Right/A/B/Select/Start, 8 bits). Only meaningful once
    graphics are enabled. Bit layout: Up=`1`, Down=`2`, Left=`4`, Right=`8`,
    A=`16`, B=`32`, Select=`64`, Start=`128`. The SDL desktop host maps A, B,
    Select and Start to the C, V, Backspace and Enter keys.
  - **Flag 2 — audio**: `0` disabled, `1` tone playback (`beep`), `2` the
    four-channel SFX/music engine and `beep`. Support depends on the host's
    audio device. Sound data is copied into host-owned storage and does not
    consume VM RAM.
- **Host-owned graphics.** `setpixel`/`getpixel` forward to callbacks; the
  SDL host owns a framebuffer and window, while embedded hosts can use their
  own display implementation.
- **Call stack**: the C VM (`unilang.h`) has a bounded call stack
  (`ULVM_CALLSTACK_SIZE`, default 16). The compiler avoids depending on it by
  inlining function calls — see Section 2.
- **Screen redraw is explicit.** The VM only flips/clears the display when
  the bytecode executes `refreshscreen`; draw a complete frame with
  `setpixel` calls, then call `refreshscreen` once per frame.

### Opcode reference

All multi-byte operands are big-endian. `addr`/`val`/`pos` are 4 bytes,
`reg`/`flag`/`byte` are 1 byte, `text` is a 2-byte length prefix followed by
raw bytes.

| Byte | Name | Operands | Description |
|---|---|---|---|
| 0x00 | `nop` | — | do nothing |
| 0x01 | `flag` | flag, val | set a flag (see above) |
| 0x02 | `isflagsupported` | flag, val, reg | check if a flag value is supported; result → reg |
| 0x03 | `setbyte` | addr, byte | set a single memory byte |
| 0x04 | `write` | addr, text | write raw bytes into memory starting at addr |
| 0x05 | `outc` | addr | print the byte at addr as a character |
| 0x06 | `out` | addr | print the byte at addr as a number |
| 0x07 | `input` | chars, addr | read chars into memory starting at addr |
| 0x08 | `print` | text | print text + newline |
| 0x09 | `printn` | text | print text, no newline |
| 0x0A | `printv` | chars, addr | print chars bytes from memory + newline |
| 0x0B | `printvn` | chars, addr | same, no newline |
| 0x0C | `cur` | — | print current bytecode position (debug) |
| 0x0D | `memory` | — | dump memory (debug) |
| 0x0E | `flags` | — | dump flags (debug) |
| 0x0F | `setpc` | pos | unconditional jump |
| 0x10 | `subroutine` | pos | call |
| 0x11 | `return` | — | return from a subroutine |
| 0x12 | `sleep` | ms | sleep (literal ms, not a memory address) |
| 0x13 | `refreshscreen` | — | flip the display, then clear the framebuffer |
| 0x14-0x16 | `romread8/16/32` | reg_addr, reg_dst | read 1, 2, or 4 bytes from program bytecode/ROM |
| 0x17 | `setpixel` | regx, regy, regc | plot a pixel using x/y/color from registers |
| 0x18 | `getpixel` | regx, regy, regdst | read a pixel's value into a register |
| 0x19 | `getkeyboard` | reg | keyboard state → reg |
| 0x1A | `gettime` | reg | current time (ms) → reg |
| 0x1B | `getmemsize` | reg | total memory size (bytes) → reg |
| 0x1C | `getflag` | flag, reg | flag's current value → reg |
| 0x1D | `randreg` | min, max, reg | random value in `[min, max)` → reg |
| 0x20 | `numtostr` | reg, addr, reglen | convert a register value to decimal text |
| 0x21 | `floatop` | op, format, rleft, rright, rdest | binary32/binary64 arithmetic and comparisons |
| 0x22 | `floatcast` | src_format, dst_format, rsrc, rdst | typed numeric conversion or 64-bit copy |
| 0x23 | `romread64` | reg_addr, reg_hi, reg_lo | read 8 bytes from program bytecode/ROM |
| 0x24 | `fillrect` | regx, regy, regw, regh, regc | fill a clipped rectangle |
| 0x25 | `drawline` | regx0, regy0, regx1, regy1, regc | draw a clipped line |
| 0x26 | `blit` | desc_addr | draw a clipped sprite region described by 11 RAM words |
| 0x27 | `setpalette` | regindex, regcolor | set a palette entry to RGB555 |
| 0x28-0x29 | `save`/`load` | regaddr, reglen, regresult | save/load a VM RAM block; result is 1 on success |
| 0x2A | `beep` | regfreq, regms | play a tone when audio flag 2 is 1 or 2 |
| 0x2B | `audio_command` | command, rega, regb, regresult | issue an audio command (see builtins below) |
| 0x2C | `audio_load` | regkind, regindex, regaddr, reglen, source, regresult | copy audio data from RAM (`source=0`) or ROM (`source=1`) |
| 0x2D | `memcpy` | regdst, regsrc, reglen, source | copy RAM or ROM bytes into RAM, after range validation |
| 0x2E | `memset` | regdst, regvalue, reglen | fill a VM RAM byte range, after range validation |
| 0x2F | `fillscreen` | regcolor | fill the active framebuffer |
| 0x31 | `fillcircle` | regx, regy, regradius, regcolor | fill a clipped circle |
| 0x32 | `drawrect` | regx, regy, regw, regh, regcolor | draw a clipped outline rectangle |
| 0x33-0x36 | `minreg`/`maxreg`/`absreg`/`mul64` | registers and signedness | integer min/max/absolute value and 32×32-bit product |
| 0x37-0x38 | `jmpreg`/`callreg` | regtarget | validated indirect jump/call; call uses the bounded VM return stack |
| 0x39-0x3A | `pushr`/`popr` | reg | push/pop a 32-bit value on a separate, bounded 64-entry value stack |
| 0x3B | `outfmt` | addr, format, conversion, width, precision, flags | print a formatted integer, character, or binary32/binary64 value |
| 0x40 | `setreg` | reg, val | reg = val |
| 0x41 | `movreg` | dst, src | dst = src |
| 0x42-0x44 | `loadreg8/16/32` | reg, addr | reg = mem at addr (zero-extended) |
| 0x45-0x47 | `storereg8/16/32` | reg, addr | mem at addr = reg (truncated) |
| 0x48-0x4C | `addreg`/`subreg`/`mulreg`/`divreg`/`modreg` | r1, r2, dst | dst = r1 OP r2 (div/mod no-op if r2 == 0) |
| 0x4D-0x4F | `addregv`/`subregv`/`mulregv` | r1, val, dst | dst = r1 OP val |
| 0x50 | `compreg` | r1, r2, dst | dst = 0 if equal, 1 if r1 > r2, 2 if r1 < r2 |
| 0x51-0x54 | `ifreg`/`ifnotreg`/`ifsubreg`/`ifnotsubreg` | reg, pos | conditional jump / call |
| 0x55 | `notreg` | r1, dst | dst = ~r1 |
| 0x56-0x5D | `orreg`/`andreg`/`norreg`/`nandreg`/`xorreg`/`xnorreg`/`shlreg`/`shrreg` | r1, r2, dst | bitwise ops |
| 0x60-0x62 | `loadregi8/16/32` | reg_addr, reg_dst | reg_dst = mem at address held in reg[reg_addr] |
| 0x63-0x65 | `storeregi8/16/32` | reg_addr, reg_val | mem at address reg[reg_addr] = reg[reg_val] |
| 0x66-0x6B | `eqreg`/`neqreg`/`ltreg`/`gtreg`/`lereg`/`gereg` | r1, r2, dst | dst = 1 if comparison holds, else 0 |
| 0x6C | `outreg` | reg | print a register's full numeric value |
| 0x6D-0x6F | `sdivreg`/`smodreg`/`sshrreg` | r1, r2, dst | signed division/remainder and arithmetic right shift |
| 0x70 | `outregsigned` | reg | print signed 32-bit register value |
| 0x80 | `tilemap` | desc_addr | draw the visible tiles of a ROM/RAM map described by 12 RAM words |
| 0x81 | `pcm_play` | regaddr, reglen, regrate, regvolume, regflags, regresult | play a u8 PCM clip from ROM (audio mode 3); result is the voice or 255 |
| 0xFF | `exit` | — | halt; `r0` becomes the VM's exit code |

`floatop` formats are `7` for IEEE-754 binary32 and `8` for binary64. Its
operation selectors are `1` add, `2` subtract, `3` multiply, `4` divide,
`5` negate, and `6` through `11` for `==`, `!=`, `<`, `>`, `<=`, and `>=`.
`floatcast` format selectors are `1` signed 8-bit, `2` unsigned 8-bit,
`3` signed 16-bit, `4` unsigned 16-bit, `5` signed 32-bit, `6` unsigned
32-bit, `7` float, and `8` double.

---

## 2. The C-to-ULC compiler (`compiler.py`)

```
python -m pip install pycparser
python compiler.py input.c -o output.ulc [-I dir] [-D NAME=value] [-O0]
python compiler.py examples/microcity -o examples/microcity/microcity.ulc -D _WIN32=1
```

Directory and multi-file inputs are supported. MicroCity is an experimental
port; compile it with `_WIN32=1` to select its host-side `PROGMEM`
compatibility macros. The regression script includes it using this define.

It parses a **deliberately small subset of C-like syntax** with `pycparser`
and emits `.ulc` bytecode directly (no separate assembler step). Codegen
targets the register ISA above: every arithmetic/logic/comparison op
compiles to load-into-register → op → store-back, using two scratch
registers (r14/r15) that are never assumed to persist across statements.
Floating-point opcodes use address registers r13-r15; registers are not kept
live across statements.

### Types and memory sizing

- Integer values support signed and unsigned 8-, 16-, and 32-bit widths.
  `int`, `long`, and `uint32_t` are 32-bit; `short`/`int16_t` are 16-bit;
  `char`/`int8_t`/`uint8_t` are 8-bit. Narrow integer expressions are
  promoted to 32 bits for arithmetic. Signed division, remainder, comparisons,
  arithmetic right shift, casts, and `%d`/`%i` output use signed semantics.
- `float` is IEEE-754 binary32 (4 bytes); `double` is IEEE-754 binary64
  (8 bytes). Arithmetic, comparisons, assignments, casts, arrays, function
  arguments/returns, and increment/decrement are supported. The C VM host must
  provide IEEE binary32 and binary64; unsupported host formats fault rather
  than silently misinterpret values. Float-to-integer conversions outside the
  representable range produce zero; such conversions are undefined in C.
- Legacy unsigned types `uint1`, `uint2`, and `uint4` remain accepted. `bool`,
  `char`, and 8-bit integers occupy a full byte; 16-bit integers occupy 2 bytes,
  32-bit integers and `float` occupy 4 bytes, and `double` occupies 8.
  `true`/`false` are `1`/`0`.
- The compiler doesn't hardcode the VM's memory size. Every compiled program
  starts with a prologue that calls `getmemsize` at runtime and compares it
  against how many bytes the program's own variables need (computed at
  compile time), printing a warning if there isn't enough room:
  ```
  WARNING: this program needs at least 5344 bytes of memory, but only 4096
  are available. Increase ULVM_MEM_SIZE in the VM host.
  ```
  The program still runs after the warning — it just may misbehave, since
  variables can end up sharing an address. Host-owned graphics buffers are
  separate from VM RAM and do not count toward this check.
- Declarations may have an initializer: `uint8_t x;` or `uint16_t x = 5;`
- `const` arrays with literal initializers are stored in ROM, not RAM:
  `const uint8_t rows[6] = { 6, 9, 15, 9, 9, 9 };`
- Const strings are null-terminated ROM arrays:
  `const char msg[] = "Hello!";`
- Character constants such as `'a'`, `'0'`, `'\n'` work as 8-bit values.

### Supported

- `uint32_t main() { ... }` — the entry point; its body is compiled last,
  followed by an implicit `exit`. `return value;` in `main` sets the exit
  code (see "Exit codes" below); falling off the end gives `0`.
- Assignment: `x = expr;`
- Arithmetic: `+ - * / %` (binary), `x++` / `x--`
- Bitwise: `& | ^ << >>`
- Logical: `&& ||`
- Comparisons: `== != < > <= >=` — usable directly in `if`/`while`
  conditions, and also as expressions (`uint8_t b = a < c;` works).
- Control flow: `if (...) { } else { }`, `while (...) { }`, `for (...) { }`
- `switch` uses a ROM jump table for dense case ranges and a comparison chain
  for sparse ranges; both preserve `default`, `break`, and fallthrough.
- Functions: `uint32_t add(uint32_t a, uint32_t b) { return a + b; }` — see
  caveats below.
- `printf("literal text\n", ...);` supports `%d`, `%i`, `%u`, `%o`, `%x`,
  `%X`, `%c`, `%s`, `%%`, and floating-point `%f`, `%F`, `%e`, `%E`, `%g`,
  `%G`. Numeric conversions support `-`, `+`, space, `#`, and `0` flags and
  literal width/precision from 0 to 99; `h` and `hh` narrow integer
  conversions. `%s` is supported without formatting modifiers. `*` width and
  precision, `ll`, `l`, and `z` integer conversions, and other conversions
  are rejected. Floating conversion uses the host C library's `snprintf`.
- `exit();` — halts immediately with exit code `0` (statement only, not an
  expression).
- Comments: `// line` and `/* block */`, stripped before parsing
  (string/char literals containing `//`/`/*` are left alone).
- **Preprocessor** (`preprocessor.py`): `#include "file"` (relative to the
  including file, then `-I` dirs), `#include <file>` (`-I` dirs; standard
  headers like `<stdint.h>`/`<stdbool.h>`/`<stdio.h>` are accepted and
  ignored since their contents are built in), `#define`/`#undef` (object-like
  and function-like, `#x`, `##`, `__VA_ARGS__`), `#if`/`#ifdef`/`#ifndef`/
  `#elif`/`#else`/`#endif` with `defined()` and full integer expressions,
  `#pragma once`, `#error`, `__LINE__`/`__FILE__`, and predefined `NULL`,
  `RAND_MAX`, `UINT8_MAX`... Macros aren't expanded inside strings. A
  function-like macro call must fit on one line.
- **C compatibility**: standard type names (`int`, `unsigned`, `short`,
  `long`, `uint8_t`..`uint32_t`, `size_t`, `_Bool`, `void`), `typedef`,
  `enum`, `const` scalars (compile-time constants), structs and unions with
  shared union storage, pointers (`T *p`, `&x`,
  `*p`, `p[i]`, scaled pointer arithmetic, arrays decaying to pointers,
  pointer parameters), casts, `sizeof`, `?:`, unary `- + ! ~`, short-circuit
  `&&`/`||`, compound assignment (`+= <<= ...`), `++`/`--` on any lvalue,
  the comma operator, `do`/`while`, `switch`/`case`/`default`, `break`,
  `continue`, function prototypes, `static` globals, early `return` from
  `main`, `void` functions with bare `return;` or no explicit return, array
  initializers of any constant expression (`{0}` zero-fills), and
  `char s[] = "text"`. Constant expressions are folded at compile time.
- `printf` supports the numeric formats and modifiers listed above; also
  `puts`, `putchar`, and C-style `rand()` (0..32767) besides `rand(min, max)`.
- General variadic functions are rejected with a compiler diagnostic; `printf`
  is handled by the compiler's fixed-format builtin, not the C varargs ABI.
- **Compatibility notes**: the compiler supports a broader C-like subset used
  by the MicroCity project, including struct and bitfield access, multi-file
  directory inputs, AVR-style `pgmspace` shims, C++-style tag names, and
  constant ROM arrays. The compiler still keeps the VM's simplified memory
  model: pointers are byte-addressed, `const` ROM data is read-only, and
  functions are inlined instead of recursively called. Union members share
  storage sized for the largest member; positional initialization initializes
  the first union member. `goto` and
  function-scoped labels are supported. `long double` maps to binary64 and
  does not provide precision beyond `double`.
  `alloc N x;` and `MEMORY[a:b]` remain legacy non-C extensions.
- **Builtins** for hardware access:
  - `push(value)` and `pop()` — save and restore 32-bit values on the VM's
    separate 64-entry value stack. `pop()` returns the most recently pushed
    value. Overflow and underflow fault the VM; this stack is separate from
    the return-address stack.
  - `memcpy(dst, src, length)` and `memset(dst, value, length)` — bulk-copy
    or fill a VM RAM range. Both return `dst`; `memcpy` also accepts a const
    ROM array or string literal as its source. RAM ranges are validated before
    any write, and overlapping RAM copies behave like `memmove`.
  - `flag(index, value);` — raw `flag` opcode. Statement only.
  - `setpixel(x, y, val);` — plots a pixel via the native `setpixel` opcode.
    `x`/`y` may be any supported integer width; `val` is passed as an 8-bit
    pixel value, which carries the RGB332 color in 8-bit graphics mode.
    Statement only.
  - `fillrect(x, y, width, height, color);` and `fillscreen(color);` — fill
    half-open rectangles and the whole active framebuffer. Coordinates are
    clipped to the screen; non-positive rectangle dimensions draw nothing.
  - `fillcircle(x, y, radius, color);` — fills an integer-radius circle,
    including pixels whose centers are within the radius. Negative radii draw
    nothing, and partially off-screen circles are clipped.
  - `drawrect(x, y, width, height, color);` — draws the outline of a
    width-by-height rectangle with its right and bottom edges at
    `x + width - 1` and `y + height - 1`. Non-positive dimensions draw
    nothing; each edge is clipped independently.
  - `min(a, b)`, `max(a, b)`, and `abs(value)` — integer operations;
    `min`/`max` follow the operands' signedness, and `abs` uses 32-bit
    two's-complement behavior (so `abs(INT32_MIN)` remains `INT32_MIN`).
    `mul64(a, b, &high, &low);` stores the 64-bit product as two 32-bit
    words; signedness is selected from the input types.
  - Signed right shift (`>>`) uses arithmetic shift for signed integer
    operands and logical shift for unsigned operands.
  - `sin`, `cos`, and `sqrt` take one floating-point argument; `atan2(y, x)`
    takes two. Results use binary64, angles are in radians, and operations use
    the C math library's floating-point behavior.
  - `drawchar(c, x, y[, color])` and
    `drawstring(text, x, y[, color])` — draw glyphs with the optional pixel
    color; the default color is `1` for existing programs.
    In flag 0 value 9, colors use the same RGB332 byte values as `setpixel`.
  - `setpalette(index, color)` — sets one palette entry to an RGB555 color.
    Only meaningful in the palette modes (flag 0 = 3, 5, 8, 10). The host
    starts with a grayscale palette (2-bit) or RGB332 expanded to RGB555
    (8-bit) each time a palette mode is enabled. Statement only.
  - `getpixel(x, y)` — reads a pixel back. Returns a value.
  - `getkey()` — reads the 8-bit NES-style keyboard state. Assumes
    `flag(0, ...)` and `flag(1, 1)` were already set. Returns a value.
  - `isflagsupported(flag, val)` — both arguments must be compile-time
    constants. Returns a value.
  - `sleep(ms);` — `ms` must be a constant (the opcode takes a literal).
  - `gettime()` — returns the host's elapsed-time value in milliseconds.
    Its resolution and epoch are host-dependent.
  - `srand(seed);` — seeds the VM's deterministic pseudo-random generator.
  - `refreshscreen();` — flips the display and clears the framebuffer for
    the next frame. Call once per frame, after your `setpixel` calls.
  - `input(&name);` — reads external input into a variable.
  - `romread(pos, size)` — expression form of `romread8/16/32/64`. `pos` is a
    ROM byte offset expression; `size` must be a constant `1`, `2`, `4`, or `8`.
  - `beep(frequency, duration_ms);` — play a square-wave tone; available with
    audio flag 2 value `1` or `2`.
  - `audioload(kind, index, data, length)` — copy one or more complete sound
    records from an array into host storage. `kind` is `0` for SFX and `1` for
    music patterns; `index` is the first slot to fill. `data` may be a const
    ROM array or a RAM array, and `length` must be a multiple of that record's
    size. The call returns `1` on success, `0` on invalid data or unsupported
    mode. The record format is based on PICO-8's binary cartridge layout: each
    SFX is 68 bytes (32 little-endian 16-bit notes followed by mode, speed, loop
    start and exclusive loop end); each music pattern is four channel bytes.
    In each note, bits 0-5 are pitch, 6-8 waveform, 9-11 volume, 12-14 effect,
    and bit 15
    custom waveform. SFX speed is measured in 120 Hz ticks per note (`0`
    uses `16`). Music channel bytes hold an SFX ID in bits 0-5 (values
    `64..68` are silent channels) and pattern flags in bit 7: channel 0 marks
    the loop start, channel 1 loops back, channel 2 stops, and channel 3's mode
    flag is ignored. PICO-8 waveform IDs are triangle, tilted saw,
    saw, square, pulse, organ, noise, and custom (`0..7`); effects are none,
    slide, vibrato, drop, fade-in, fade-out, fast arpeggio, and slow arpeggio
    (`0..7`). The host approximates the custom waveform with a triangle and
    ignores SFX filter data. The extractor
    [`examples/smb/extract_cart.py`](examples/smb/extract_cart.py) emits
    `smb_audio_sfx` and `smb_audio_music` arrays that can be passed directly
    to `audioload(0, 0, smb_audio_sfx, sizeof(smb_audio_sfx))` and
    `audioload(1, 0, smb_audio_music, sizeof(smb_audio_music))`. Banks can be
    loaded in one call when the data is contiguous and record-aligned.
  - `audiosfxbasepitch(sfx_id, base_pitch)` — choose the MIDI pitch represented
    by note value 0 for a loaded SFX. The default is 36 (C2), so existing sound
    data is unchanged; note values 0..63 cover `base_pitch` through
    `base_pitch + 63`. Set the base after loading and before playback.
  - `sfx(id, channel)` — play an SFX on channel `0..3`; channel `-1` chooses a
    free channel, replacing channel 0 if all four are busy.
  - `music(pattern)` — play a music pattern; `music(-1)` stops music channels.
  - `audiostop();`, `audiopause();`, `audioresume();` — stop all sounds, pause
    synthesis, or resume it.
  - `audiovolume(0..255);` — set the master volume.
  - `pcmplay(data, size, rate, volume, flags)` — with `flag(2, 3)`, play a u8
    PCM clip from a `const` ROM array at any integer `rate` in Hz; returns a
    voice `0..7`, or `255` on failure. `flags` is `0` or `PCM_LOOP`. Clips
    that do not loop free their voice when they end. `pcmstop(voice)`,
    `pcmvolume(voice, volume)` and `pcmstatus(voice)` control the voice.
  - `audiostatus(channel)` — return the playing SFX slot on channel `0..3`,
    `-1` for the current music pattern, or `0xFFFFFFFF` when nothing is
    playing.
  - `save(buffer, length)` / `load(buffer, length)` — store or restore the
    requested bytes at a RAM pointer; both return `1` on success and `0` on
    failure. The SDL host saves to a `.uls` file beside the bytecode: a
    4-byte big-endian size followed by the bytes. The headless host keeps the
    saved block in memory for the current process only.

### How functions work (and their limits)

Function calls are compiled by **inlining**: each call site gets its own
fresh copy of the callee's parameters, locals, and a return-value slot, with
`return` compiled as "write result, then jump to the end of this inlined
copy." This sidesteps the ISA's limited call-stack support entirely, so:

- Functions can call other functions, including from inside other
  functions — not just from `main()`.
- **Recursion (direct or mutual) is not supported** and is rejected at
  compile time with a clear error, since inlining a recursive call would
  mean infinite code.
- Every call costs bytecode size and memory (a fresh copy of the callee's
  locals), not runtime overhead — heavily-called functions bloat the output
  and eat into the memory budget (see "Memory sizing" above).
- Function parameters shadow same-named variables only for the duration of
  that inlined call.
- **Blocks are properly scoped.** A variable declared inside an
  `if`/`while`/function body is only visible until the closing `}`. This is
  scoping of *visibility* only — the underlying address a variable was
  allocated is not reused by the code generator itself, but the optimizer
  (below) repacks RAM afterwards, so short-lived block-local variables and
  temporaries only cost memory while they are alive.

### Exit codes

`return value;` in `main` loads an integer value into `r0` and then executes
`exit`. The VM stores `r0` in `vm.exit_code` and the SDL host returns it as its
process exit status (`echo $?`; POSIX shells keep the low 8 bits). Falling off
the end of `main`, a bare `return;` and `exit();` give `0`. Recompile old
`.ulc` files: bytecode built before this change does not set `r0`.

### Optimizer (`optimizer.py`)

On by default; `-O0` turns it off. It is a post-pass over the instruction
list and is behaviour-preserving (verified by comparing output of `-O0` and
optimized builds on all examples, plus `tools/fuzz_opt.py`). It does:

- jump cleanup, store-to-load forwarding and dead temp-store removal,
- constant propagation for never-reassigned variables,
- register promotion of locals into `r0`-`r12` (loop-depth weighted;
  variables whose address escapes stay in RAM),
- folding into `*regv`/`cmpregv`/`jcmpv` forms, loop rotation,
- RAM repacking by variable lifetime (address `0` is never used, since pointer
  arguments like `netopen`'s host string treat it as NULL).

`switch` jump tables are handled too: a `jmpreg` ends its basic block and its
successors are the case labels stored in the ROM tables.

The compiler also emits plain load/store for integer narrowing instead of
`floatcast`, `x = x + 1` as `addregv`, and shifts/masks for division by
powers of two. Typical result: 2-3.8x fewer VM instructions and about half
the bytecode size. Debug with `UNILANG_OPT_DEBUG=1` or
`UNILANG_OPT_SKIP=jumps,forward,dse,promote,regs,reloc,constvars,rotate`.

Testing tools: `tools/headless.c` (deterministic host that prints a digest
of the framebuffer/output; `cc -O2 -std=c11 -I C-interpreter tools/headless.c
-o tools/headless -lm`; add `-wav out.wav` to render host audio) and
`tools/fuzz_opt.py` (random-program differential test, `--gcc` to also compare
with gcc).

### Other limitations

- 64-bit integer types (`long long`, `int64_t`, and `uint64_t`), recursive
  functions, and indirect function calls (such as calls through
  function pointers) are not supported. Function calls must resolve to a
  named function known to the compiler.
- General C variadic declarations are rejected with a compiler diagnostic;
  `printf` is a compiler builtin with the fixed conversions documented above,
  not the C varargs ABI.
- **Variable lifetime.** Without the optimizer (`-O0`) every declaration
  permanently owns its address. With it, variables and temporaries that are
  dead or never read are dropped and the rest of RAM is repacked by
  lifetime; globals and anything whose address is taken stay put.

### Example

```c
#define MAX_ITERS 5
#define addfour(x) (x + 4)

uint32_t add(uint32_t a, uint32_t b) {
    return a + b;
}

uint32_t main() {
    if (isflagsupported(0, 1)) {
        flag(0, 1);   // mono 64x64 graphics on
        flag(1, 1);   // NES keyboard on
    }

    uint32_t i = 0;
    uint32_t sum = 0;

    while (i < MAX_ITERS) {
        i = i + 1;
        sum = add(sum, i);
        printf("i = %d, sum = %d\n", i, sum);
    }

    printf("addfour(sum) = %d\n", addfour(sum));

    if (sum > 10) {
        printf("Big sum!\n");
    } else {
        printf("Small sum.\n");
    }

    setpixel(i, 0, 1);
    refreshscreen();

    uint8_t key = getkey();
    if (key != 0) {
        printf("key: %d\n", key);
    }

    if (true) {
        exit();   // stops here; nothing after this runs
    }

    return 0;
}
```

See `examples/pong/pong.c` and `examples/game/game.c` for fuller programs
using functions, graphics, and keyboard input together. The
[`audio` example](examples/audio/audio.c) demonstrates SFX/music loading and
playback; the [`save counter`](examples/save_counter/save_counter.c) shows
persistent storage; and the [`off-screen drawing example`](examples/offscreen/offscreen.c)
exercises clipping at the screen edges.

---

## 3. The C interpreter (`C-interpreter/unilang.h`)

A header-only, freestanding implementation of the same ISA, for
Arduino/embedded targets (and desktop hosts, via `main.c`'s SDL2 example).
It never touches any specific graphics/input library directly — everything
that needs the outside world is an optional function pointer, wired up
after `ULVM_init`:

```c
#define ULVM_MEM_SIZE 256      // define before including
#include "unilang.h"

UnilangVM vm;
ULVM_init(&vm, my_outputchar, my_readbyte);   // required
ULVM_set_graphics(&vm, my_setpixel, my_getpixel, my_refreshscreen,
                   my_enablegraphics, my_disablegraphics, my_clearscreen);
ULVM_set_graphics_fast(&vm, my_fillrect_fast, my_blitrow_fast); // optional
ULVM_set_keyboard(&vm, my_getkeyboard);
ULVM_set_time(&vm, my_gettime, my_sleep);
ULVM_set_input(&vm, my_input);
ULVM_set_flagsupport(&vm, my_isflagsupported);
ULVM_set_palette(&vm, my_setpalette);   // optional, only for the palette modes
ULVM_set_storage(&vm, my_save, my_load); // optional save/load handlers
ULVM_set_audio(&vm, my_beep, my_audio_command, my_audio_load); // optional audio
ULVM_set_pcm(&vm, my_pcm_play);          // optional, audio mode 3 (PCM clips from ROM)

while (!ULVM_handlenextinstruction(&vm)) { /* runs until OP_EXIT */ }
```

- `outputchar`/`readbyte` are the only required callbacks (text output,
  bytecode/ROM fetch).   `readbyte` is also reused for `romread8/16/32/64`
  (absolute-address reads into the program's own bytecode), since on
  ROM-paged targets that isn't necessarily a flat pointer into RAM.
- Any other callback left `NULL` makes that opcode a safe no-op / return-0
  — a program that never touches graphics needs none of the graphics hooks.
- `ULVM_set_graphics_fast` optionally registers host bulk operations for
  clipped rectangles and sprite rows. When omitted, the VM falls back to
  `setpixel`; fast callbacks must apply the host's normal color format.
- `save`/`load` callbacks receive a pointer to the selected VM RAM block and
  its byte length, and return nonzero only when the operation succeeds.
  Audio callbacks are host-owned; `audio_load` receives one validated SFX or
  music record at a time, even when a single bytecode call loads a whole bank.
- **`enablegraphics(wx, wy, colorsize)` / `disablegraphics()`** fire
  automatically whenever the bytecode's flag 0 value actually *changes* —
  this is how the host knows when to create/destroy a window (or turn on a
  physical display) and at what size, rather than polling. `colorsize` is
  bits-per-pixel (1/4/8/16) matching the flag-0 mode table; the palette modes
  pass `0x80 | bits` (`0x82` or `0x88`).
- The SDL host supports every graphics mode (flag 0 values 1 to 12): 1-bit
  monochrome, grayscale, 8-bit RGB332 color, 16-bit RGB555 color and the
  2-bit and 8-bit RGB555 palette modes, at the sizes listed above.
- **`clearscreen()`** is called automatically right after `refreshscreen()`
  fires, matching the VM's "flip then clear" framebuffer semantics from
  Section 1 — the host doesn't need to remember to clear manually.
- `ULVM_MEM_SIZE` defaults to 64 bytes with a compile-time `#warning` if you
  don't define it yourself.
- All memory access is bounds-checked; a malformed/unknown opcode halts the
  VM (`running = 0`) instead of reading past the end of `mem`.

`C-interpreter/main.c` is a working example wiring all of this to SDL2 for
a desktop build; see it for the concrete callback signatures. For AVR-based
Arduino boards (Uno/Nano/Mega), keep bytecode `const` **and** `PROGMEM`, and
read it back through `pgm_read_byte(&rom[addr])` — a plain `const` array
still gets copied into RAM on those boards otherwise. ARM-based boards
(Due, most ESP32/SAMD) don't need `PROGMEM`; a plain `const` array is fine.

**Speed on weak devices.** Two optional calls make the VM much faster without
using extra RAM beyond two small fields (a pointer and a length):

- `ULVM_set_rom(&vm, rom, size)` hands the VM a directly addressable bytecode
  array (RAM, or `PROGMEM` on AVR, read through `READ_FLASH_BYTE`), so
  instruction fetch no longer calls your `readbyte` callback for every byte.
  `ULVM_init` still needs a `readbyte` function; it is simply unused while a
  flat ROM is set. Skip this call if your bytecode lives somewhere that can't
  be addressed directly (SD card, external flash) and keep using `readbyte`.
- `ULVM_run(&vm, budget)` executes up to `budget` instructions per call
  (returns nonzero once the program has exited), keeping the program counter
  in a local variable. Use it instead of looping on
  `ULVM_handlenextinstruction` (which still works and runs one instruction),
  and do your own housekeeping (event polling, watchdog) between calls.

On a desktop test loop this made a compute-heavy program run about 2.2x
faster. Integer arithmetic remains 32-bit; floating-point operations use the
host's IEEE binary32/binary64 arithmetic. A target without binary64 support
can still run integer and `float` programs, but bytecode requiring `double`
will fault.
