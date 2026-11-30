# VM host integration

[Documentation index](../README.md) ·
[Assembly overview](../assembly/README.md) ·
[Instruction reference](../assembly/instruction-reference.md) ·
[Compiler builtins](../c-language/builtins.md)

The VM is implemented as a header-only C interpreter in
[`C-interpreter/unilang.h`](../../C-interpreter/unilang.h). The VM core does not
depend on SDL; display, keyboard, timing, storage, and sound are connected
through callbacks.

## Minimal embedding

```c
#define ULVM_MEM_SIZE 8192
#include "C-interpreter/unilang.h"

static void output_char(char c) { /* send one character to a console */ }
static uint8_t read_byte(uint32_t address) { return program[address]; }

int main(void)
{
    UnilangVM vm;
    ULVM_init(&vm, output_char, read_byte);
    ULVM_set_rom(&vm, program, program_size);  /* optional flat-ROM fast path */

    while (!ULVM_run(&vm, 1000)) {
        /* Poll platform events or service a watchdog between instruction batches. */
    }
    return vm.faulted ? 1 : (int)vm.exit_code;
}
```

`ULVM_init` requires output and bytecode-read callbacks. If the ROM is a
directly addressable byte array, `ULVM_set_rom` can avoid calling `readbyte`
for each fetched byte. Otherwise, leave the flat ROM unset and implement
`readbyte` for flash, SD, or external storage. `ULVM_run(vm, budget)` executes
up to `budget` instructions; `ULVM_handlenextinstruction` is the single-step
alternative. When the program executes `exit`, `vm.exit_code` holds register
`r0`, which is `main`'s return value (or `0`). A host can return it as its own
status, as the SDL host does, or ignore it.

## Optional callback setters

Install only the features the target supports:

```c
ULVM_set_graphics(&vm, setpixel, getpixel, refreshscreen,
                  enablegraphics, disablegraphics, clearscreen);
ULVM_set_graphics_fast(&vm, fillrect_fast, blitrow_fast); /* optional */
ULVM_set_keyboard(&vm, getkeyboard);
ULVM_set_time(&vm, gettime_ms, sleep_ms);
ULVM_set_input(&vm, input_text);
ULVM_set_flagsupport(&vm, isflagsupported);
ULVM_set_palette(&vm, setpalette);       /* optional */
ULVM_set_storage(&vm, save_block, load_block); /* optional */
ULVM_set_audio(&vm, beep, audio_command, audio_load); /* optional */
ULVM_set_pcm(&vm, pcm_play);             /* optional, audio mode 3 */
ULVM_set_pcm_stream(&vm, pcm_stream, pcm_write); /* optional, audio mode 3 streaming */
ULVM_set_pcm_buffer(&vm, pcm_alloc, pcm_unalloc); /* optional, audio mode 3 stream buffer */
ULVM_set_fs(&vm, &fs);                   /* optional, filesystem (flag 3) */
```

The callback typedefs and setters in `unilang.h` are authoritative for exact
C signatures. A missing optional callback usually makes that feature a
no-op, return zero, or report failure. Implement meaningful failure behavior
for storage/audio loading, and test the bytecode path on the intended host.

### Graphics callback behavior

- `setpixel(x, y, color)` and optional `getpixel(x, y)` operate in the host's
  active pixel format.
- `refreshscreen` presents the frame; VM execution then invokes
  `clearscreen`.
- `enablegraphics(width, height, colorsize)` and `disablegraphics` are called
  when flag 0 changes. `colorsize` is bits per pixel; palette modes pass
  `0x80 | bits` (`0x82` for 2-bit indexed and `0x88` for 8-bit indexed).
- `ULVM_set_graphics_fast` may provide rectangle and sprite-row bulk paths.
  The VM clips work and falls back to pixel callbacks where appropriate.
  Fast callbacks must interpret colors exactly like the host's normal
  `setpixel`.
- `setpalette(index, color)` receives RGB555.

The SDL host supports graphics flag 0 values 1 through 12. Other hosts decide
what they support and should report it through `isflagsupported`.

### Keyboard and time

Keyboard callback returns the NES-style 8-bit bitmask described in
[builtins](../c-language/builtins.md). `gettime` returns elapsed milliseconds;
resolution and epoch are host-specific. The `vm_gettime` callback has the
signature `uint64_t callback(void)` and returns the elapsed millisecond count
directly. This is a polling timer, not a VM interrupt. Sleep and input are host
callbacks.

### Persistence

Save and load callbacks receive a pointer to a validated VM RAM block and its
byte length. Return nonzero only on success. SDL uses a `.uls` sibling file
with a four-byte big-endian size followed by bytes. The headless host keeps
data in-process. Embedded hosts may use flash, EEPROM, or another storage
medium; define atomicity and lifetime in that host's documentation.

### Audio

`audio_command` receives command IDs: 1 SFX, 2 music, 3 stop, 4 pause,
5 resume, 6 master volume, 7 status, and in audio mode 3 also 8 PCM stop,
9 PCM volume, 10 PCM status and 11 PCM free (bytes the stream buffer can still
accept, 0 without a buffer). `audio_load` receives one validated
record at a time; a bank-loading opcode is expanded by the VM into per-record
callbacks. SFX records are 68 bytes and music patterns are 4 bytes. `beep`
is separate from the SFX/music commands.

For command 2 (music), `a` is the pattern number, or `0xFFFFFFFF` to stop
music, and `b` is `channel_mask | (fade_ms << 4)`. A `b` of zero means no fade
and all four channels, so hosts that ignore `b` still play the music normally.
The bundled `uniaudio.h` engine implements the fade and the channel mask.

PCM playback (audio mode 3) needs one more callback, registered with
`ULVM_set_pcm`:

```c
uint32_t pcm_play(const uint8_t *data, uint32_t len, uint32_t rate,
                  uint8_t volume, uint8_t flags);
```

`data` points into the program ROM, so it stays valid and unchanged while the
clip plays and the host must not copy or free it. The VM calls this only when
`vm->rom` is a flat ROM (set with `ULVM_set_rom`), the audio mode is 3, `len`
is nonzero and the clip lies inside the ROM; `rate` is the clip's rate in Hz
(never 0) and `flags` bit 0 means loop. Return the voice number (0 to 255), or
`UINT32_MAX` if the clip cannot be played. The stop, volume and status
commands arrive through `audio_command` as 8, 9 and 10. The host's
`isflagsupported` must accept value 3 for flag 2. With `uniaudio.h` the
callback is one call, `uniaudio_pcm_play(&engine, data, len, rate, volume,
flags)`, made under the same lock as the other audio callbacks. A host with
no PCM support just leaves the callback unset and `pcmplay` returns 255.

PCM streaming (`pcmalloc`, `pcmunalloc`, `pcmstream`, `pcmwrite`, `pcmfree`) uses
four callbacks. The VM starts with no stream buffer; the program reserves one with
`pcmalloc`, so the host allocates memory only when a program asks for it:

```c
uint32_t pcm_stream(uint32_t rate, uint8_t volume, uint8_t flags);
uint32_t pcm_write(uint32_t voice, const uint8_t *data, uint32_t len);
uint32_t pcm_alloc(uint32_t bytes);   /* registered with ULVM_set_pcm_buffer */
uint32_t pcm_unalloc(void);
```

`pcm_alloc` returns 1 when the buffer is reserved, or 0 if `bytes` is 0, a buffer
already exists, or memory is short. `pcm_unalloc` frees the buffer and stops the
streamed voice; it returns 1 if a buffer existed. `pcm_stream` opens a streamed
voice on that buffer and returns its number (the VM reports values above 255 as
255), or `UINT32_MAX` if there is no buffer. `pcm_write` receives a pointer into VM
RAM and must copy the bytes, because the program reuses its buffer right away. It
returns how many bytes it accepted (0 when full) or `UINT32_MAX` if `voice` is not
a streamed voice. All of these are called only in audio mode 3, and `pcm_write`
only with a range already checked against RAM. The free-space query arrives through
`audio_command` as command 11 (`pcmfree`), which returns 0 without a buffer; stop,
volume and status work as for clips. With `uniaudio.h` the callbacks are
`uniaudio_pcm_alloc(&engine, bytes)`, `uniaudio_pcm_unalloc(&engine)`,
`uniaudio_pcm_stream(&engine, rate, volume, flags)` and
`uniaudio_pcm_write(&engine, voice, data, len)`. The engine owns the one heap
buffer (`malloc`/`free`), so the host must call `uniaudio_pcm_unalloc` when a
program stops or exits. All calls run under the same lock as the other audio
callbacks. A host that leaves the callbacks unset makes `pcmalloc` return 0 and
`pcmstream` return 255.

[`C-interpreter/uniaudio.h`](../../C-interpreter/uniaudio.h) implements the
reference four-channel synthesizer at 22050 Hz. It is an optional C header,
not part of the VM's core. The host can implement another sound engine or omit
audio entirely.

## Optional networking

Networking state is optional and installed with `ULVM_set_net(&vm, &net)`.
Initialize it with `ULVM_net_init(&net)`. `isflagsupported(15, 1)` reports
whether this pointer is present. The fixed handle capacity is
`ULVM_NET_MAX_HANDLES` (8); payload and receive-buffer capacity is
`ULVM_NET_MAX_BUFFER` (2048). Addresses passed to networking opcodes refer to
VM RAM and are bounds-checked. Network calls are nonblocking at the VM level;
receive copies only bytes already buffered.

Hosts may install native operations with `ULVM_net_set_ops(&net, &ops,
context)`. The operation table covers open, poll, send, receive, accept,
options, HTTP requests, peer/local address queries, discovery, and shutdown.
The context must remain alive until `ULVM_net_shutdown(&net)` closes all
handles and calls the backend shutdown hook. Without an operation table, the
VM retains its deterministic in-memory UDP backend.

The bundled backend in `unilang.h` is an in-memory UDP loopback. The SDL host
uses `C-interpreter/net_sockets.h` for nonblocking TCP, UDP, and HTTP over TCP.
It accepts numeric IPv4/IPv6 addresses, DNS names, and `http://` / `https://` URLs
(the URL form carries the host, an optional port and the request path). HTTPS
needs a build with `-DULVM_NET_TLS_OPENSSL` linked against OpenSSL, and
fails with `NET_ERR_UNSUPPORTED` otherwise. HTTP GET/POST requests use
caller-provided RAM headers and bounded request bodies;
response headers are parsed for status and response bytes are read with
`netrecv`. TCP listeners accept up to the remaining handle-table capacity.
TCP_NODELAY, TCP length-prefix framing, timeouts, and UDP broadcast are
supported. HTTP headers are passed per request; the HTTP-header option ID is
reserved. LAN discovery uses the fixed local broadcast protocol documented in
the [opcode reference](../assembly/instruction-reference.md#optional-networking-90-a0).
The opcode contract, limits, status values, and error codes are in the
[assembly reference](../assembly/instruction-reference.md#optional-networking-90-a0);
compiler calls are listed in [builtins](../c-language/builtins.md#networking).

### Polling and host security

Networking calls return without waiting for a remote peer. After opening TCP,
poll `netstatus` until it is connected or closed. Call `netaccept` on a
listener periodically; check `netlasterror` to distinguish a full handle table
or an I/O failure from no accepted connection. `netsend` may report a partial
write, so retry the remaining bytes. Check `netavail` before `netrecv`; receive
returns only buffered bytes. For framed TCP, `netavail` reports a complete
payload and `netrecv` consumes one frame. Start an HTTP request once, poll
`nethttpstatus`, and read response chunks with `netavail`/`netrecv`.

The VM does not enforce endpoint allowlists or application permissions. A host
controls access by withholding `ULVM_set_net` or installing its own callbacks
that restrict addresses, ports, and kinds. The SDL implementation accepts
numeric addresses and DNS names without an allowlist. TCP listeners bind all local
interfaces, so only use them on trusted networks or add a host-side firewall
rule. UDP discovery is opt-in, uses local-network broadcast only, and includes
the game ID, advertised port, and public session name; never put secrets in
these fields. The bundled discovery implementation does not use multicast.
The HTTP client does not check credentials or provide authentication helpers.
HTTPS on the desktop host verifies the server certificate and host name against
the system trust store; set `SSL_CERT_FILE` or `SSL_CERT_DIR` if OpenSSL cannot
find it (common on Windows). `-DULVM_NET_TLS_INSECURE` skips verification and
is for testing only. Do not send secrets over an unverified connection.

Endpoint syntax: `netopen(NET_HTTP, local, remote_port, host, flags)` takes
either a bare host (numeric IPv4/IPv6 or a DNS name, with the port given
separately) or a URL such as `https://example.com:8443/file.pcm`. A URL sets the
scheme (`https://` implies TLS), port and default path; the request path in
`nethttp` may be `""` to use the URL's path. Ports default to 80 for `http://`
and 443 for `https://`. Redirects are not followed, and response headers are not
exposed to the program. The in-memory reference backend implements UDP only;
the SDL backend implements nonblocking TCP, UDP, HTTP and HTTPS GET/POST,
framing, broadcast discovery, and up to eight total handles.

The ESP32 host (`Documents/PlatformIO/Projects/uni/include/esp_net.h`) is
separate from the desktop backend. It supports numeric IPv4 and DNS names over
plain HTTP and TCP/UDP, but not TLS yet, so an `https://` URL or
`NET_OPEN_TLS` fails with `NET_ERR_UNSUPPORTED` there.
See the [network examples](../../examples/network/README.md) for runnable
polling patterns and host/join samples.

The desktop interpreter leaves networking disabled by default. Pass `--net`
after the bytecode filename to initialize the SDL socket backend. UDP datagrams
are concatenated in the receive buffer, so applications must encode boundaries
if they need to distinguish individual datagrams.

## Optional filesystem

The filesystem is flag 3. The VM validates arguments (path strings, RAM ranges,
modes, transfer size) and passes simple requests to a table of functions that
the host provides; the host decides where files really live.

```c
ULVMFs fs;
ULVM_fs_set_ops(&fs, &my_ops, my_context);   /* ULVMFsOps table and a context pointer */
ULVM_set_fs(&vm, &fs);                       /* fs must outlive the VM */
...
ULVM_fs_shutdown(&fs);                       /* calls ops->shutdown, if set */
```

`ULVMFsOps` in `unilang.h` is authoritative. Every function except `shutdown`
must be set; if any is missing, the VM treats the filesystem as unsupported.
Each function receives the context pointer first and returns a value `>= 0` on
success or the negative of an `ULVM_FS_ERR_*` code on failure (the VM stores the
code for `fslasterror()` and gives the program `0xFFFFFFFF`).

| Function | Notes |
|---|---|
| `open(path, mode)` | Returns a handle. `mode` is `ULVM_FS_READ/WRITE/APPEND/CREATE/TRUNC` bits; the VM has already rejected modes with no access bit or unknown bits. |
| `read` / `write(handle, buf, len)` | Return the byte count. `len` is at most `ULVM_FS_MAX_TRANSFER` (2048) and `buf` is a checked pointer into VM RAM. |
| `seek(handle, offset, whence)` | `whence` 0 set, 1 current, 2 end. Returns the new position. |
| `size(handle)`, `close(handle)` | `close` must accept directory handles too. |
| `remove`, `rename`, `make_dir`, `remove_dir` | Paths are NUL-terminated and shorter than `ULVM_FS_MAX_PATH` (256). |
| `stat(path, &size)` | Returns `ULVM_FS_TYPE_FILE` or `ULVM_FS_TYPE_DIR` and the size. |
| `open_dir(path)` / `read_dir(handle, name, cap)` | `read_dir` writes a NUL-terminated name of at most `cap` bytes and returns the entry type, or `0` after the last entry. |
| `shutdown()` | Optional. Close everything on exit. |

The VM does not confine paths; the host backend decides what they mean. The VM calls the
backend only when the program has set flag 3 to 1 and every operation is
synchronous, so a slow backend blocks the VM. `isflagsupported(3, 1)` is true
when `ULVM_set_fs` was called with a ULVMFs whose `ops` is set (the host's own
flag callback is not consulted for flag 3).

[`C-interpreter/unifs.h`](../../C-interpreter/unifs.h) is the reference desktop
backend, built on stdio and `dirent` (or the Win32 find functions). Created with
`unifs_init(&ctx, NULL)`, it passes each path to the operating system as written:
relative paths, `.`, `..`, absolute paths and Windows drive letters all work, and
an empty path means the current directory. Created with a folder name, it instead
confines the program to that folder (created on first use): paths use `/`, a
leading `/` means the folder, and `..`, `.`, `:`, `\`, control characters and
Windows device names are rejected. Either way it offers 8 handles shared by files
and directories and rejects paths of `ULVM_FS_MAX_PATH` (256) bytes or more. On
Unix it needs POSIX declarations (`_POSIX_C_SOURCE 200112L` before the first
system header, as `main.c` and `headless.c` define). The SDL host uses the real
filesystem; the headless host does too, with `-fsdir DIR` to confine it and
`-cwd DIR` to pick the starting directory. Embedded hosts supply their own table
(for example LittleFS or an SD card library) and are responsible for their own
path rules.

## Memory and embedded targets

Define `ULVM_MEM_SIZE` before including `unilang.h`. The default is only
64 bytes and emits a compile-time warning; it is intended as a fail-safe
configuration, not a typical application size. The compiler emits a runtime
warning if its estimated program RAM need exceeds the host setting.

The VM checks RAM accesses against `ULVM_MEM_SIZE`. Its default bounded
return-address stack holds 16 entries; the separate value stack holds 1024
32-bit entries. Stack overflows and underflows fault the VM. Recursive
functions and `-Os` shared functions use both stacks (see
[functions and limitations](../c-language/functions-and-limitations.md#recursive-functions)).

For AVR-class Arduino targets, keep bytecode in `PROGMEM` and make
`readbyte` use `pgm_read_byte`. ARM-based targets can generally read a `const`
byte array directly. Check the target's flash/RAM model rather than assuming
desktop pointer behavior.

Each VM reserves 128 additional bytes for its 16 64-bit registers. 64-bit
operations may also be slow on AVR-class chips; the compiler emits them when
the source expression has a 64-bit type.

## Desktop and test hosts

- [`C-interpreter/main.c`](../../C-interpreter/main.c) is the SDL2 desktop host.
- [`tools/headless.c`](../../tools/headless.c) runs without SDL and supports
  deterministic tests, WAV audio output (which also makes the mixer run so
  PCM streams drain) and `-fsdir DIR` / `-cwd DIR` for the filesystem.
- [`tools/regress.py`](../../tools/regress.py) compiles the examples as a
  regression suite.

See the root [quick start](../../README.md#quick-start) for build commands.
