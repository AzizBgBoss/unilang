# PCM streaming and the filesystem

## PCM streaming (audio mode 3)

Mode 3 plays clips from ROM with `pcmplay`. Streaming lets a program generate or decode samples at run time and push them into a buffer that the mixer drains. The VM starts with no buffer: the program reserves one with `pcmalloc`.

| Call | Meaning |
|---|---|
| `pcmalloc(bytes)` | Reserves the stream buffer on the host's heap. Returns `1` when done, `0` if `bytes` is 0, a buffer already exists, or the host is out of memory. |
| `pcmunalloc()` | Frees the buffer and stops the streamed voice. Returns `1` if a buffer was allocated, otherwise `0`. |
| `pcmstream(rate, volume, flags)` | Opens a streamed voice on the buffer. Returns the voice number, or 255 when there is no buffer. `rate` is in Hz, `volume` 0 to 255, `flags` is reserved (pass 0). Opening a new stream stops the previous one. |
| `pcmwrite(voice, buf, len)` | Copies up to `len` bytes of u8 samples (128 = silence) from RAM. Returns how many bytes were accepted, or `0xFFFFFFFF` if `voice` is not a streamed voice that is playing. `buf` must be in RAM. |
| `pcmfree(voice)` | Bytes the stream buffer can still accept, or `0` when there is no buffer or `voice` is not a streamed voice. |
| `pcmstop(voice)`, `pcmvolume(voice, v)`, `pcmstatus(voice)` | Work on streamed voices like on clip voices. |

The buffer is a ring whose size is the `bytes` passed to `pcmalloc`. A 2048 byte buffer is about 93 ms at 22050 Hz. When the ring runs dry the voice plays silence and stays open until it is stopped. Only one streamed voice plays at a time.

Streaming is compile-time optional: define `UNIAUDIO_PCM_STREAM_DISABLE` as `1` in `uniaudio.h`, and every stream call fails. Hosts register the buffer callbacks with `ULVM_set_pcm_stream` (open and write) and `ULVM_set_pcm_buffer` (alloc and unalloc). The SDL, headless and ESP32 hosts already do.

## Filesystem (flag 3)

Enable with `flag(FLAG_FILESYSTEM, 1)`. `isflagsupported(FLAG_FILESYSTEM, 1)` tells whether the host provides one. Without the flag set, every call fails with `FS_ERR_UNSUPPORTED`.

All calls return 0xFFFFFFFF on failure and set `fslasterror()`.

| Call | Result |
|---|---|
| `fsopen(path, mode)` | Handle. Mode is a combination of `FS_READ`, `FS_WRITE` (in place), `FS_APPEND`, `FS_CREATE`, `FS_TRUNC`. |
| `fsread(h, buf, len)` / `fswrite(h, buf, len)` | Bytes transferred, at most `FS_MAX_TRANSFER` (2048) per call. May be less than requested. |
| `fsseek(h, offset, whence)` | New position. `whence` is `FS_SEEK_SET`, `FS_SEEK_CUR` or `FS_SEEK_END`; offset may be negative. |
| `fssize(h)`, `fsclose(h)` | Size in bytes, or close a file or directory handle. |
| `fsdelete(path)`, `fsrename(from, to)` | Delete a file; rename or move a file or directory (fails if the target exists). |
| `fsmkdir(path)`, `fsrmdir(path)` | Create a directory; remove an empty one. |
| `fsstat(path, out)` | `FS_TYPE_FILE` (1) or `FS_TYPE_DIR` (2). Writes the size as 4 big-endian bytes to `out`. |
| `fsopendir(path)`, `fsreaddir(h, buf, cap)` | `fsreaddir` copies the next name (NUL terminated) and returns its type, or 0 at the end. Order is host-defined. |
| `fslasterror()` | One of `FS_ERR_*`: NONE 0, INVALID_HANDLE 1, BAD_ARGUMENT 2, NOT_FOUND 3, EXISTS 4, LIMIT 5, IO 6, UNSUPPORTED 7, NOT_EMPTY 8, WRONG_TYPE 9. |

Paths and buffers must be in RAM (use `char name[16] = "file.txt";`, not a string literal). Paths are shorter than 256 characters. On the desktop hosts a path goes to the operating system as written, so relative paths (from the directory the host was launched in), `.`, `..` and absolute paths all work, and `""` means the current directory. Editing a file means opening it with `FS_WRITE` (existing contents stay), seeking and overwriting, or `FS_APPEND`; there is no insert in the middle. Up to 8 files and directories can be open at once on the desktop host.

The SDL and headless hosts use the real filesystem, so a program can touch anything you can. The headless host can confine a program to one folder with `-fsdir DIR` (no `..`, `.`, `:` or `\` then) and start in a given directory with `-cwd DIR`. Other hosts install their own backend with `ULVM_set_fs`; see `ULVMFsOps` in `unilang.h` and `C-interpreter/unifs.h` for the reference implementation.

Opcodes: `pcm_stream` 0x82, `pcm_write` 0x83, `pcm_alloc` 0x84, `pcm_unalloc` 0x85, and `fs_open` 0xA1 to `fs_lasterror` 0xAE (see the enum in `unilang.h`).

Examples: `examples/audio/pcm_stream.c` (generated square wave), `examples/audio/pcm_http.c` (streams a 16000 Hz u8 PCM file over HTTP), `examples/fs/fs.c`.
