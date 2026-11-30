# VM instruction reference

[Assembly index](README.md) ·
[Bytecode encoding](bytecode-format.md) ·
[Annotated examples](examples.md)

Operands are listed in bytecode order. `u8`, `u16`, and `u32` are unsigned
big-endian immediates; `reg` is a one-byte register index (`0..15`); `addr` is
a four-byte RAM address; `target` is a four-byte absolute bytecode offset.
`text` is a two-byte byte length followed by that many raw bytes. See the
[format page](bytecode-format.md) for floating formats, `outfmt`, and the
`blit` descriptor.

## System, control, and output

| Opcode | Mnemonic | Operands | Behavior |
|---:|---|---|---|
| `00` | `nop` | — | Do nothing. |
| `01` | `flag` | `flag:u8, value:u8` | Set a packed VM flag; flag 0 changes trigger graphics callbacks. |
| `02` | `isflagsupported` | `flag:u8, value:u8, dst:reg` | Write host support result to `dst`; value 0 is always supported. |
| `03` | `setbyte` | `addr:u32, value:u8` | Store one byte in RAM. |
| `04` | `write` | `addr:u32, text` | Copy immediate raw text bytes into RAM. |
| `05` | `outc` | `addr:u32` | Output one byte at RAM address as a character. |
| `06` | `out` | `addr:u32` | Output one byte at RAM address as an unsigned number. |
| `07` | `input` | `max_chars:u32, addr:u32` | Ask host for input into RAM; host callback is optional. |
| `08` | `print` | `text` | Output immediate text and a newline. |
| `09` | `printn` | `text` | Output immediate text without a newline. |
| `0A` | `printv` | `length:u32, addr:u32` | Output RAM bytes as characters, then newline. |
| `0B` | `printvn` | `length:u32, addr:u32` | Output RAM bytes as characters, no newline. |
| `0C` | `cur` | — | Debug: print the current instruction address. |
| `0D` | `memory` | — | Debug: dump VM RAM. |
| `0E` | `flags` | — | Debug: dump VM flags. |
| `0F` | `setpc` | `target:u32` | Unconditional absolute jump. |
| `10` | `subroutine` | `target:u32` | Push return PC and call absolute target; bounded return stack. |
| `11` | `return` | — | Pop return PC; faults on underflow. |
| `12` | `sleep` | `ms:u32` | Sleep through optional host callback. |
| `13` | `refreshscreen` | — | Present framebuffer then invoke clear-screen callback. |
| `14` | `romread8` | `src:reg, dst:reg` | Read one ROM byte at offset in `src`. |
| `15` | `romread16` | `src:reg, dst:reg` | Read big-endian 16-bit ROM value. |
| `16` | `romread32` | `src:reg, dst:reg` | Read big-endian 32-bit ROM value. |
| `17` | `setpixel` | `x:reg, y:reg, color:reg` | Draw one pixel through host callback. |
| `18` | `getpixel` | `x:reg, y:reg, dst:reg` | Read one pixel through host callback. |
| `19` | `getkeyboard` | `dst:reg` | Read host keyboard bitmask. |
| `1A` | `gettime` | `dst:reg` | Read the full host elapsed millisecond count into one 64-bit register. |
| `1B` | `getmemsize` | `dst:reg` | Write VM RAM capacity. |
| `1C` | `getflag` | `flag:u8, dst:reg` | Read packed flag value. |
| `1D` | `randreg` | `min:reg, max:reg, dst:reg` | Random integer in `[min, max)`; VM PRNG. |
| `1E` | `srandreg` | `seed:reg` | Seed VM PRNG. |
| `1F` | `drawstring` | `x:reg, y:reg, color:reg, addr:reg, length:reg, source:u8, out_x:reg, out_y:reg` | Draw 4x6 glyphs from RAM (`source=0`) or ROM (`source=1`); returns cursor. |
| `20` | `numtostr` | `value:reg, addr:u32, out_length:reg` | Convert unsigned register value to decimal RAM text. |
| `21` | `floatop` | `operation:u8, format:u8, left:reg, right:reg, dst:reg` | Binary32/binary64 arithmetic, comparisons, and math functions. |
| `22` | `floatcast` | `src_format:u8, dst_format:u8, src:reg, dst:reg` | Convert/copy numeric values at RAM addresses held in registers. |
| `23` | `romread64` | `src:reg, high:reg, low:reg` | Read 8-byte big-endian ROM value into two 32-bit words. |

`floatop` format is 7 (binary32) or 8 (binary64). Operation IDs are 1 add,
2 subtract, 3 multiply, 4 divide, 5 negate, 6 equality, 7 inequality,
8 less-than, 9 greater-than, 10 less-or-equal, 11 greater-or-equal, 12 sine,
13 cosine, 14 square root, and 15 `atan2(left, right)`. `floatcast` numeric
format IDs are described in [bytecode format](bytecode-format.md).

## Optional networking (`90`–`A0`)

All operands in this range are one-byte register indices. Networking is
available only when a host installs `ULVMNet` with `ULVM_set_net`;
`isflagsupported(15, 1)` detects it. Without networking, result registers
receive `0xffffffff` and `net_lasterror` reports `UNSUPPORTED`. The same
sentinel means operation failure. Status zero means closed or invalid.

| Opcode | Mnemonic | Operands | Behavior |
|---:|---|---|---|
| `90` | `net_open` | `kind, local_port, remote_port, host_addr, flags, dst` | Open a TCP, UDP, or HTTP endpoint; `host_addr` is zero for no remote host or points to a NUL-terminated RAM string. Flag bit 0 opens a TCP listener; local port zero requests an ephemeral port. |
| `91` | `net_status` | `handle, dst` | Status: closed 0, listening 1, connecting 2, connected 3, ready 4. |
| `92` | `net_send` | `handle, addr, length, dst` | Send up to 2048 bytes from RAM. |
| `93` | `net_recv` | `handle, addr, capacity, dst` | Copy currently available bytes without waiting. |
| `94` | `net_accept` | `listener, dst` | Accept a pending peer or fail. |
| `95` | `net_close` | `handle, dst` | Close one handle; returns 1 on success. |
| `96` | `net_option` | `handle, option, value, dst` | Set a supported option; returns 1 on success. |
| `97` | `net_avail` | `handle, dst` | Return buffered receive bytes. |
| `98` | `net_localip` | `addr, dst` | Write a NUL-terminated local address; returns 1 on success. |
| `99` | `net_peer` | `handle, host_addr, port_addr, dst` | Write peer hostname and big-endian 16-bit port. |
| `9A` | `net_lasterror` | `dst` | Return the most recent network error code. |
| `9B` | `net_http` | `handle, method, path, headers, body, length, dst` | Start HTTP GET (`method=1`) or POST (`method=2`) on an HTTP handle; path and headers are NUL-terminated RAM strings. |
| `9C` | `net_http_status` | `handle, dst` | Return zero while the response status is pending, then the HTTP status code. |
| `9D` | `net_discovery` | `flags, port, game_id, name_addr, dst` | Start/stop LAN announcements and listening; flags bit 0 listens, bit 1 announces. |
| `9E` | `net_discovery_count` | `dst` | Return the current nonexpired session count. |
| `9F` | `net_discovery_get` | `index, name_addr, host_addr, port_addr, game_id_addr, dst` | Write the session name, IPv4 address, big-endian port and game ID. |
| `A0` | `net_localport` | `handle, dst` | Return the actual local port, including an OS-selected ephemeral port. |

Kinds are TCP=1, UDP=2, HTTP=3. The in-memory reference backend implements
UDP. The SDL desktop host implements nonblocking TCP, UDP, and HTTP sockets.
`host_addr` is a
NUL-terminated RAM string of at most 63 bytes containing a numeric IPv4 or
IPv6 address, not a URL. DNS names and URL schemes are rejected; DNS lookup
is not performed. TCP sends and receives may be partial. A zero-length TCP
receive with status `CLOSED` indicates EOF.
HTTP is plain HTTP only; HTTPS/TLS is unsupported.
HTTP opens use port 80 when `remote_port` is zero. HTTP headers and bodies are
bounded by 512 and 2048 bytes respectively; response bodies are capped at 2048
bytes. Requests use HTTP/1.0 to avoid chunk-framed response bodies. Without
networking installed, network operations return `FFFFFFFF` except
`net_lasterror`, which returns `UNSUPPORTED`. UDP datagrams are appended to the
receive buffer and their boundaries are not preserved; applications that need
boundaries should include their own length field.

LAN discovery uses UDP broadcast on fixed port 45678. The wire record is
`ULND`, version:u8 (=1), type:u8 (1 announce, 2 goodbye), game_id:u32 in
big-endian order, game_port:u16 big-endian, name_length:u8, then up to 31 UTF-8 name
bytes. Announcements repeat once per second; sessions expire after 5 seconds.
Records contain no secrets and remain on the local broadcast network. If
broadcast setup fails, listening may still operate; `netdiscovery` returns
success with `netlasterror=UNSUPPORTED` to indicate degraded announce support.
The SDL backend does not use multicast.

Handle capacity is 8 across listeners and peers; transfer/buffer size is 2048
bytes. A TCP listener can accept multiple peers while free slots remain.
Errors are NONE=0,
INVALID_HANDLE=1, BAD_KIND=2, NO_BUFFER=3, TIMEOUT=4, IO=5, UNSUPPORTED=6,
LIMIT=7. Option IDs are timeout-ms=1, TCP_NODELAY=2, frame-size=3, HTTP
headers=4, UDP broadcast=5. TCP_NODELAY applies to TCP and UDP broadcast
applies to UDP; other kind/option pairs fail. Timeout applies to desktop
handles and closes an idle or connecting operation after the requested
milliseconds. Frame-size applies to TCP; positive values enable a 2-byte
big-endian length prefix, and zero disables it. `net_avail` reports a
complete framed payload length and `net_recv` consumes one full frame (the
buffer must fit it). HTTP headers are passed to `net_http`, so option 4 is
reserved and returns `UNSUPPORTED`. UDP local bind port is given as
`local_port`; zero asks the OS to select an ephemeral port. `net_peer` reports
the remote endpoint.

## Optional filesystem (`A1`–`AE`)

These need flag 3 set to 1 and a host filesystem installed with `ULVM_set_fs`;
otherwise every result is `0xFFFFFFFF` and `fs_lasterror` reports 7
(`UNSUPPORTED`). Failures also give `0xFFFFFFFF` and set the error code. Path
operands are RAM addresses of NUL-terminated strings shorter than 256 bytes.
See [builtins](../c-language/builtins.md#flag-3-filesystem) for the language
view and [host integration](../vm/host-integration.md#optional-filesystem) for
the host side.

| Opcode | Mnemonic | Operands | Behavior |
|---|---|---|---|
| `A1` | `fs_open` | `path, mode, dst` | Open a file; `mode` bits are read 1, write 2, append 4, create 8, truncate 16. Result is a handle (0 to 7). |
| `A2` | `fs_read` | `handle, addr, len, dst` | Read up to `len` bytes (at most 2048) into RAM. Result is the byte count. |
| `A3` | `fs_write` | `handle, addr, len, dst` | Write up to `len` bytes (at most 2048) from RAM. Result is the byte count. |
| `A4` | `fs_seek` | `handle, offset, whence, dst` | Move the position; `offset` is a signed 32-bit value and `whence` 0 set, 1 current, 2 end. Result is the new position. |
| `A5` | `fs_size` | `handle, dst` | Size of an open file in bytes. |
| `A6` | `fs_close` | `handle, dst` | Close a file or directory handle. Result 0. |
| `A7` | `fs_delete` | `path, dst` | Delete a file. Result 0. |
| `A8` | `fs_rename` | `from, to, dst` | Rename or move a file or directory; fails if the target exists. Result 0. |
| `A9` | `fs_mkdir` | `path, dst` | Create a directory. Result 0. |
| `AA` | `fs_rmdir` | `path, dst` | Remove an empty directory. Result 0. |
| `AB` | `fs_stat` | `path, out_addr, dst` | Result 1 (file) or 2 (directory). Writes the size as 4 big-endian bytes at `out_addr`. |
| `AC` | `fs_opendir` | `path, dst` | Open a directory for listing. Result is a handle; files and directories share 8 handle slots. |
| `AD` | `fs_readdir` | `handle, name_addr, capacity, dst` | Write the next entry name (NUL-terminated, at most `capacity` bytes) to RAM. Result is 1 (file), 2 (directory) or 0 at the end. |
| `AE` | `fs_lasterror` | `dst` | Last filesystem error: 0 none, 1 invalid handle, 2 bad argument, 3 not found, 4 exists, 5 limit, 6 I/O, 7 unsupported, 8 not empty, 9 wrong type. |

Every operand is a register index, as with the networking instructions.

## Graphics, storage, and audio

| Opcode | Mnemonic | Operands | Behavior |
|---:|---|---|---|
| `24` | `fillrect` | `x:reg, y:reg, width:reg, height:reg, color:reg` | Fill a clipped half-open rectangle; optional host fast path. |
| `25` | `drawline` | `x0:reg, y0:reg, x1:reg, y1:reg, color:reg` | Draw clipped Bresenham line. |
| `26` | `blit` | `descriptor_addr:u32` | Blit a clipped sprite using the 11-word descriptor. |
| `27` | `setpalette` | `index:reg, rgb555:reg` | Set palette entry through optional callback. |
| `28` | `save` | `addr:reg, length:reg, result:reg` | Host-save a validated RAM block; result is 1 on success. |
| `29` | `load` | `addr:reg, length:reg, result:reg` | Host-load a validated RAM block; result is 1 on success. |
| `2A` | `beep` | `frequency:reg, duration_ms:reg` | Start host tone. |
| `81` | `pcm_play` | `addr:reg, len:reg, rate:reg, volume:reg, flags:reg, result:reg` | Play a u8 PCM clip from ROM (audio mode 3); flag bit 0 loops it. Result is the voice number or 255. |
| `82` | `pcm_stream` | `rate:reg, volume:reg, flags:reg, result:reg` | Open a streamed PCM voice (audio mode 3). Result is the voice number or 255. `flags` is reserved. |
| `83` | `pcm_write` | `voice:reg, addr:reg, len:reg, result:reg` | Queue `len` u8 samples from RAM on a streamed voice. Result is the number of bytes accepted (0 when its buffer is full) or `0xFFFFFFFF` on failure. |
| `84` | `pcm_alloc` | `bytes:reg, result:reg` | Reserve the stream buffer (audio mode 3). Result is 1 when done, or 0 if `bytes` is 0, a buffer exists, or memory is short. |
| `85` | `pcm_unalloc` | `result:reg` | Free the stream buffer and stop its voice. Result is 1 if a buffer was allocated, otherwise 0. |
| `2B` | `audio_command` | `command:u8, a:reg, b:reg, result:reg` | Send audio command to host and store result. |
| `2C` | `audio_load` | `kind:reg, index:reg, addr:reg, length:reg, source:u8, result:reg` | Copy sound records from RAM (`0`) or ROM (`1`) into host. |
| `2D` | `memcpy` | `dst:reg, src:reg, length:reg, source:u8` | Copy RAM (`0`) or ROM (`1`) bytes to validated RAM destination. RAM overlap uses memmove semantics. |
| `2E` | `memset` | `dst:reg, value:reg, length:reg` | Fill validated RAM byte range. |
| `2F` | `fillscreen` | `color:reg` | Fill active framebuffer. |
| `30` | `alu64` | `selector:u8, left:reg, right:reg, dst:reg` | Execute one 64-bit integer operation; see selectors below. |
| `31` | `fillcircle` | `x:reg, y:reg, radius:reg, color:reg` | Fill clipped integer circle. |
| `32` | `drawrect` | `x:reg, y:reg, width:reg, height:reg, color:reg` | Draw clipped outline; right/bottom edges are inclusive. |
| `33` | `minreg` | `left:reg, right:reg, dst:reg, signed:u8` | Select minimum; signed is nonzero for signed comparison. |
| `34` | `maxreg` | `left:reg, right:reg, dst:reg, signed:u8` | Select maximum; signed is nonzero for signed comparison. |
| `35` | `absreg` | `src:reg, dst:reg` | 32-bit two's-complement absolute value. |
| `36` | `mul64` | `left:reg, right:reg, high:reg, low:reg, signed:u8` | 32x32 multiply; write high and low words. |
| `37` | `jmpreg` | `target:reg` | Jump to absolute bytecode offset in register. Invalid target faults. |
| `38` | `callreg` | `target:reg` | Bounded indirect call; push return PC. |
| `39` | `pushr` | `src:reg` | Push 32-bit value onto 64-entry value stack; overflow faults. |
| `3A` | `popr` | `dst:reg` | Pop value-stack word; underflow faults. |
| `3B` | `outfmt` | `addr:u32, format:u8, conversion:u8, width:u8, precision:u8, flags:u8` | Formatted numeric output; see [format page](bytecode-format.md#outfmt-encoding). |
| `3C` | `setreg64` | `dst:reg, value:u64` | Set a register to an eight-byte big-endian immediate. |
| `3D` | `loadreg64` | `dst:reg, addr:u32` | Load a big-endian 64-bit value from RAM. |
| `3E` | `storereg64` | `src:reg, addr:u32` | Store a register's full 64-bit value to RAM. |
| `3F` | `loadregi64` | `addr_reg:reg, dst:reg` | Load a big-endian 64-bit value from an indirect RAM address. |
| `5E` | `outreg64` | `src:reg` | Print a register as unsigned decimal. |
| `5F` | `outregsigned64` | `src:reg` | Print a register as signed decimal. |
| `7E` | `storeregi64` | `addr_reg:reg, value_reg:reg` | Store a register's full 64-bit value to an indirect RAM address. |
| `7F` | `numtostr64` | `value:reg, addr:u32, out_length:reg` | Convert an unsigned register to decimal text in RAM. |
| `80` | `tilemap` | `descriptor_addr:u32` | Draw the visible tiles of a ROM/RAM map using the 12-word descriptor (see [bytecode format](bytecode-format.md#tilemap-descriptor)). |

`alu64` selectors are: 1 add, 2 subtract, 3 multiply, 4 unsigned divide,
5 unsigned remainder, 6 signed divide, 7 signed remainder, 8 AND, 9 OR,
10 XOR, 11 NOT, 12 negate, 13 left shift, 14 logical right shift,
15 arithmetic right shift, 16 equal, 17 not equal, 18–21 unsigned less,
greater, less-or-equal, greater-or-equal, 22–27 the same six comparisons
with signed interpretation, 28 sign-extend 8 bits, 29 sign-extend 16 bits,
30 sign-extend 32 bits, and 31 zero-extend 32 bits. Shift amounts of 64 or
more produce zero for logical shifts and sign fill for arithmetic right shift.
Division by zero leaves `dst` unchanged. `INT64_MIN / -1` produces
`INT64_MIN`; its remainder is zero.

`audio_command` command IDs are 1 `sfx`, 2 `music`, 3 `stop`, 4 `pause`,
5 `resume`, 6 `volume`, and 7 `status`. Commands 8 `pcmstop`, 9 `pcmvolume`,
10 `pcmstatus` and 11 `pcmfree` (bytes the stream buffer can still accept, 0 without a buffer)
only reach the host when audio mode (flag 2) is 3; in other
modes the result is `0xFFFFFFFF`. `pcm_play` (opcode `81`) starts a PCM clip:
it reads ROM address, length, rate, volume and flags from five registers and
writes the voice number, or 255 on failure, to the sixth. It fails unless the
audio mode is 3, the host registered a PCM callback and has a flat ROM, and
the clip lies inside the ROM. `pcm_stream` (`82`) and `pcm_write` (`83`) need
only audio mode 3 and the stream callbacks from `ULVM_set_pcm_stream`; they do
not use the ROM, and `pcm_write` checks that the source range lies in RAM.
Audio callback details and SFX/music
record sizes are in [host integration](../vm/host-integration.md) and
[builtins](../c-language/builtins.md).

## Register and indirect-memory operations

| Opcode | Mnemonic | Operands | Behavior |
|---:|---|---|---|
| `40` | `setreg` | `dst:reg, value:u32` | Set register to immediate. |
| `41` | `movreg` | `dst:reg, src:reg` | Copy register. |
| `42`-`44` | `loadreg8/16/32` | `dst:reg, addr:u32` | Load big-endian RAM value; zero-extend. |
| `45`-`47` | `storereg8/16/32` | `src:reg, addr:u32` | Store low 8/16/32 bits big-endian. |
| `48`-`4C` | `addreg/subreg/mulreg/divreg/modreg` | `left:reg, right:reg, dst:reg` | 32-bit arithmetic wraps modulo 2^32; div/mod by zero leave destination unchanged. |
| `4D`-`4F` | `addregv/subregv/mulregv` | `src:reg, immediate:u32, dst:reg` | Arithmetic with immediate. |
| `50` | `compreg` | `left:reg, right:reg, dst:reg` | Store 0 if equal, 1 if unsigned left greater, 2 if unsigned left less. |
| `51`-`52` | `ifreg/ifnotreg` | `condition:reg, target:u32` | Jump if nonzero / zero. |
| `53`-`54` | `ifsubreg/ifnotsubreg` | `condition:reg, target:u32` | Conditional call if nonzero / zero. |
| `55` | `notreg` | `src:reg, dst:reg` | Bitwise NOT. |
| `56`-`5B` | `orreg/andreg/norreg/nandreg/xorreg/xnorreg` | `left:reg, right:reg, dst:reg` | 32-bit bitwise operation. |
| `5C`-`5D` | `shlreg/shrreg` | `left:reg, amount:reg, dst:reg` | Logical shifts; amount >= 32 yields zero. |
| `60`-`62` | `loadregi8/16/32` | `addr_reg:reg, dst:reg` | Load from RAM address held in register; zero-extend. |
| `63`-`65` | `storeregi8/16/32` | `addr_reg:reg, value_reg:reg` | Store to RAM address held in register. |
| `66`-`6B` | `eqreg/neqreg/ltreg/gtreg/lereg/gereg` | `left:reg, right:reg, dst:reg` | Unsigned comparisons; write 0 or 1. |
| `6C` | `outreg` | `src:reg` | Print unsigned register value. |
| `6D`-`6E` | `sdivreg/smodreg` | `left:reg, right:reg, dst:reg` | Signed division/remainder; zero divisor leaves destination unchanged; `INT32_MIN / -1` yields `INT32_MIN` and remainder 0. |
| `6F` | `sshrreg` | `left:reg, amount:reg, dst:reg` | Arithmetic right shift; amounts >= 32 yield all sign bits. |
| `70` | `outregsigned` | `src:reg` | Print signed 32-bit register value. |
| `71`-`74` | `sltreg/sgtreg/slereg/sgereg` | `left:reg, right:reg, dst:reg` | Signed comparison; write 0 or 1. |
| `75`-`77` | `andregv/orregv/xorregv` | `src:reg, immediate:u32, dst:reg` | Bitwise operation with immediate. |
| `78`-`7A` | `shlregv/shrregv/sshrregv` | `src:reg, amount:u8, dst:reg` | Logical left/right or arithmetic right; amounts >= 32 yield zero for logical and sign-fill for arithmetic. |
| `7B` | `cmpregv` | `src:reg, immediate:u32, dst:reg, condition:u8` | Compare register with immediate and store encoded comparison result. |
| `7C` | `jcmp` | `left:reg, right:reg, condition:u8, target:u32` | Conditional branch using comparison selector. |
| `7D` | `jcmpv` | `left:reg, immediate:u32, condition:u8, target:u32` | Conditional branch against immediate. |
| `FF` | `exit` | — | Halt VM. Register `r0` is recorded as the exit code (`vm.exit_code`). The compiler loads `main`'s return value into `r0` first, or `0` if there is none. |

For `cmpregv`, `jcmp`, and `jcmpv`, condition selectors 0..5 are unsigned
`==`, `!=`, `<`, `>`, `<=`, `>=`; selectors 6..9 are signed `<`, `>`, `<=`,
`>=`. Gaps `0x5E..0x5F` and `0x7E..0x7F` contain the 64-bit output and store
instructions listed above; `0x86..0x8F` and `0xAF..0xFE` are reserved/undefined.

## Callback dependence and errors

Graphics, audio, input, timing, storage, and flag-support instructions depend
on callbacks installed by the embedding host. Missing optional callbacks
generally produce no output or a zero/failure result, as documented on
[host integration](../vm/host-integration.md).

Unknown opcodes, invalid float operations, invalid checked indirect targets,
return/value stack overflow or underflow, and malformed bytecode operands
halt the VM and set fault metadata. Out-of-range checked memory operations
also report failure or fault according to the instruction. Do not treat
reserved opcode bytes as no-ops.
