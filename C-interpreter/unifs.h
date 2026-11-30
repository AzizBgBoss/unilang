#ifndef UNIFS_H
#define UNIFS_H

/*
 * Desktop filesystem backend for the VM's optional filesystem (flag 3, FLAG_FILESYSTEM).
 *
 * By default the program gets the real filesystem: a path is passed to the operating system as
 * written, so relative paths (resolved against the host's current directory), "." and "..",
 * absolute paths and, on Windows, drive letters and backslashes all work. Only control
 * characters are rejected, and a path must be shorter than ULVM_FS_MAX_PATH.
 *
 * Optionally the program can be confined to one folder: pass its path to unifs_init. Paths then
 * use "/" as the separator, may start with "/" (the folder itself), and may not contain "..", ".",
 * ":", "\" or control characters; the folder is created on first use. Symbolic links inside it
 * are followed, so this guards against mistakes in a program, not against someone who can already
 * place links there.
 *
 * Needs POSIX on Unix hosts: define _POSIX_C_SOURCE 200112L (or compile without -std=c11 strict
 * mode) before the first system header, as main.c does. Directory listing order is host-defined.
 *
 *   ULVMFs fs;  UnifsContext ctx;
 *   unifs_init(&ctx, NULL);               // real filesystem; or unifs_init(&ctx, "sandbox")
 *   ULVM_fs_set_ops(&fs, &UNIFS_OPS, &ctx);
 *   ULVM_set_fs(&vm, &fs);
 */

#include "unilang.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>

#if defined(_WIN32)
#include <windows.h>
#include <direct.h>
#define UNIFS_MKDIR(p) _mkdir(p)
#define UNIFS_RMDIR(p) _rmdir(p)
#define UNIFS_STAT_T struct _stat
#define UNIFS_STAT(p, b) _stat((p), (b))
#define UNIFS_IS_DIR(m) (((m) & _S_IFMT) == _S_IFDIR)
#define UNIFS_IS_REG(m) (((m) & _S_IFMT) == _S_IFREG)
#else
#include <dirent.h>
#include <unistd.h>
#define UNIFS_MKDIR(p) mkdir((p), 0777)
#define UNIFS_RMDIR(p) rmdir(p)
#define UNIFS_STAT_T struct stat
#define UNIFS_STAT(p, b) stat((p), (b))
#define UNIFS_IS_DIR(m) S_ISDIR(m)
#define UNIFS_IS_REG(m) S_ISREG(m)
#endif

#define UNIFS_MAX_HANDLES 8
#define UNIFS_ROOT_MAX 480
#define UNIFS_FULL_MAX (UNIFS_ROOT_MAX + ULVM_FS_MAX_PATH + 2)

typedef struct UnifsSlot
{
    int kind; // 0 free, 1 file, 2 directory
    FILE *file;
    int can_read;
    int can_write;
    char dir_path[UNIFS_FULL_MAX];
#if defined(_WIN32)
    HANDLE find;
    WIN32_FIND_DATAA find_data;
    int find_pending;
#else
    DIR *dir;
#endif
} UnifsSlot;

typedef struct UnifsContext
{
    char root[UNIFS_ROOT_MAX];
    UnifsSlot slots[UNIFS_MAX_HANDLES];
} UnifsContext;

static inline int unifs_errno_to_error(int err)
{
    switch (err)
    {
    case ENOENT: return ULVM_FS_ERR_NOT_FOUND;
    case EEXIST: return ULVM_FS_ERR_EXISTS;
#ifdef ENOTEMPTY
    case ENOTEMPTY: return ULVM_FS_ERR_NOT_EMPTY;
#endif
    case ENOTDIR:
    case EISDIR: return ULVM_FS_ERR_WRONG_TYPE;
    case ENOSPC:
    case EMFILE:
    case ENFILE: return ULVM_FS_ERR_LIMIT;
    default: return ULVM_FS_ERR_IO;
    }
}

static inline void unifs_init(UnifsContext *ctx, const char *root)
{
    memset(ctx, 0, sizeof(*ctx));
    if (root)
    {
        size_t n = strlen(root);
        if (n >= sizeof(ctx->root))
            n = sizeof(ctx->root) - 1;
        memcpy(ctx->root, root, n);
        ctx->root[n] = '\0';
    }
}

// "dir/game.ulc" -> "dir/game.ulfs". Returns 0 when it does not fit.
static inline int unifs_root_from_program(const char *program_path, char *out, size_t cap)
{
    size_t len = strlen(program_path), base = len;
    for (size_t i = len; i > 0; i--)
    {
        if (program_path[i - 1] == '/' || program_path[i - 1] == '\\')
            break;
        if (program_path[i - 1] == '.')
        {
            base = i - 1;
            break;
        }
    }
    if (base + 6 > cap)
        return 0;
    memcpy(out, program_path, base);
    memcpy(out + base, ".ulfs", 6);
    return 1;
}

static inline int unifs_ci_equal(const char *a, const char *b)
{
    for (; *a && *b; a++, b++)
    {
        char x = (char)(*a >= 'a' && *a <= 'z' ? *a - 32 : *a);
        char y = (char)(*b >= 'a' && *b <= 'z' ? *b - 32 : *b);
        if (x != y)
            return 0;
    }
    return *a == *b;
}

// Windows reserves device names such as CON or NUL.txt in every folder.
static inline int unifs_reserved_name(const char *part, size_t len)
{
#if defined(_WIN32)
    char stem[8];
    size_t n = 0;
    while (n < len && part[n] != '.')
        n++;
    if (n == 0 || n >= sizeof(stem))
        return 0;
    memcpy(stem, part, n);
    stem[n] = '\0';
    if (unifs_ci_equal(stem, "CON") || unifs_ci_equal(stem, "PRN") ||
        unifs_ci_equal(stem, "AUX") || unifs_ci_equal(stem, "NUL"))
        return 1;
    if (n == 4 && (unifs_ci_equal(stem, "COM1") || unifs_ci_equal(stem, "COM2") ||
                   unifs_ci_equal(stem, "COM3") || unifs_ci_equal(stem, "COM4") ||
                   unifs_ci_equal(stem, "LPT1") || unifs_ci_equal(stem, "LPT2") ||
                   unifs_ci_equal(stem, "LPT3") || unifs_ci_equal(stem, "LPT4")))
        return 1;
    return 0;
#else
    (void)part;
    (void)len;
    return 0;
#endif
}

static inline int unifs_ensure_root(UnifsContext *ctx)
{
    if (!ctx->root[0])
        return 0; // no sandbox
    UNIFS_STAT_T st;
    if (UNIFS_STAT(ctx->root, &st) == 0)
        return UNIFS_IS_DIR(st.st_mode) ? 0 : -ULVM_FS_ERR_WRONG_TYPE;
    if (UNIFS_MKDIR(ctx->root) != 0 && errno != EEXIST)
        return -unifs_errno_to_error(errno);
    return 0;
}

// Checks `path` and turns it into a host path inside the sandbox. *is_root is set when it names
// the sandbox folder itself. Returns 0 or a negative ULVM_FS_ERR_* code.
static inline int unifs_resolve(UnifsContext *ctx, const char *path, char *out, int *is_root)
{
    int rc = unifs_ensure_root(ctx);
    if (rc < 0)
        return rc;
    size_t length = strlen(path);
    if (length >= ULVM_FS_MAX_PATH)
        return -ULVM_FS_ERR_BAD_ARGUMENT;
    if (!ctx->root[0])
    {
        // Real filesystem: the OS interprets the path. "" means the current directory.
        for (size_t i = 0; i < length; i++)
            if ((unsigned char)path[i] < 32 || (unsigned char)path[i] == 127)
                return -ULVM_FS_ERR_BAD_ARGUMENT;
        if (length)
            memcpy(out, path, length + 1u);
        else
            strcpy(out, ".");
        if (is_root)
            *is_root = 0;
        return 0;
    }
    for (size_t i = 0; i < length; i++)
    {
        unsigned char ch = (unsigned char)path[i];
        if (ch < 32 || ch == 127 || ch == '\\' || ch == ':' || ch == '*' || ch == '?' ||
            ch == '"' || ch == '<' || ch == '>' || ch == '|')
            return -ULVM_FS_ERR_BAD_ARGUMENT;
    }
    size_t used = strlen(ctx->root);
    memcpy(out, ctx->root, used);
    int parts = 0;
    size_t pos = 0;
    while (pos < length)
    {
        while (pos < length && path[pos] == '/')
            pos++;
        size_t start = pos;
        while (pos < length && path[pos] != '/')
            pos++;
        size_t part = pos - start;
        if (!part)
            break;
        if ((part == 1 && path[start] == '.') || (part == 2 && path[start] == '.' && path[start + 1] == '.') ||
            unifs_reserved_name(path + start, part))
            return -ULVM_FS_ERR_BAD_ARGUMENT;
        if (used + 1u + part + 1u > UNIFS_FULL_MAX)
            return -ULVM_FS_ERR_BAD_ARGUMENT;
        out[used++] = '/';
        memcpy(out + used, path + start, part);
        used += part;
        parts++;
    }
    out[used] = '\0';
    if (is_root)
        *is_root = parts == 0;
    return 0;
}

static inline int unifs_slot_alloc(UnifsContext *ctx)
{
    for (int i = 0; i < UNIFS_MAX_HANDLES; i++)
        if (ctx->slots[i].kind == 0)
            return i;
    return -1;
}

static inline UnifsSlot *unifs_slot(UnifsContext *ctx, int32_t handle, int kind)
{
    if (handle < 0 || handle >= UNIFS_MAX_HANDLES || ctx->slots[handle].kind != kind)
        return NULL;
    return &ctx->slots[handle];
}

static inline int32_t unifs_open(void *vctx, const char *path, uint32_t mode)
{
    UnifsContext *ctx = (UnifsContext *)vctx;
    char full[UNIFS_FULL_MAX];
    int is_root = 0;
    int rc = unifs_resolve(ctx, path, full, &is_root);
    if (rc < 0)
        return rc;
    if (is_root)
        return -ULVM_FS_ERR_WRONG_TYPE;
    int slot_index = unifs_slot_alloc(ctx);
    if (slot_index < 0)
        return -ULVM_FS_ERR_LIMIT;

    int can_read = (mode & ULVM_FS_READ) != 0;
    int append = (mode & ULVM_FS_APPEND) != 0;
    int write = (mode & ULVM_FS_WRITE) != 0 || append;
    UNIFS_STAT_T st;
    int exists = UNIFS_STAT(full, &st) == 0;
    if (exists && UNIFS_IS_DIR(st.st_mode))
        return -ULVM_FS_ERR_WRONG_TYPE;
    if (!exists && (mode & ULVM_FS_CREATE))
    {
        FILE *created = fopen(full, "wb");
        if (!created)
            return -unifs_errno_to_error(errno);
        fclose(created);
        exists = 1;
    }
    if (!exists)
        return -ULVM_FS_ERR_NOT_FOUND;

    const char *fm;
    if (!write)
        fm = "rb";
    else if (append)
    {
        if (mode & ULVM_FS_TRUNC)
        {
            FILE *emptied = fopen(full, "wb");
            if (!emptied)
                return -unifs_errno_to_error(errno);
            fclose(emptied);
        }
        fm = can_read ? "a+b" : "ab";
    }
    else if (mode & ULVM_FS_TRUNC)
        fm = can_read ? "w+b" : "wb";
    else
        fm = "r+b"; // write in place, keep the existing contents
    FILE *file = fopen(full, fm);
    if (!file)
        return -unifs_errno_to_error(errno);
    UnifsSlot *slot = &ctx->slots[slot_index];
    memset(slot, 0, sizeof(*slot));
    slot->kind = 1;
    slot->file = file;
    slot->can_read = can_read;
    slot->can_write = write;
    return slot_index;
}

static inline int32_t unifs_read(void *vctx, int32_t handle, uint8_t *buf, uint32_t len)
{
    UnifsSlot *slot = unifs_slot((UnifsContext *)vctx, handle, 1);
    if (!slot)
        return -ULVM_FS_ERR_INVALID_HANDLE;
    if (!slot->can_read)
        return -ULVM_FS_ERR_BAD_ARGUMENT;
    size_t got = len ? fread(buf, 1, len, slot->file) : 0;
    if (got < len && ferror(slot->file))
    {
        clearerr(slot->file);
        return -ULVM_FS_ERR_IO;
    }
    return (int32_t)got;
}

static inline int32_t unifs_write(void *vctx, int32_t handle, const uint8_t *buf, uint32_t len)
{
    UnifsSlot *slot = unifs_slot((UnifsContext *)vctx, handle, 1);
    if (!slot)
        return -ULVM_FS_ERR_INVALID_HANDLE;
    if (!slot->can_write)
        return -ULVM_FS_ERR_BAD_ARGUMENT;
    size_t put = len ? fwrite(buf, 1, len, slot->file) : 0;
    if (put < len)
    {
        int err = errno;
        clearerr(slot->file);
        return -unifs_errno_to_error(err);
    }
    return (int32_t)put;
}

static inline int32_t unifs_seek(void *vctx, int32_t handle, int32_t offset, uint32_t whence)
{
    UnifsSlot *slot = unifs_slot((UnifsContext *)vctx, handle, 1);
    if (!slot)
        return -ULVM_FS_ERR_INVALID_HANDLE;
    int origin = whence == 0 ? SEEK_SET : whence == 1 ? SEEK_CUR : SEEK_END;
    if (whence > 2 || fseek(slot->file, (long)offset, origin) != 0)
        return -ULVM_FS_ERR_BAD_ARGUMENT;
    long pos = ftell(slot->file);
    if (pos < 0)
        return -ULVM_FS_ERR_IO;
    if (pos > 0x7FFFFFFFl)
        return -ULVM_FS_ERR_LIMIT;
    return (int32_t)pos;
}

static inline int32_t unifs_size(void *vctx, int32_t handle)
{
    UnifsSlot *slot = unifs_slot((UnifsContext *)vctx, handle, 1);
    if (!slot)
        return -ULVM_FS_ERR_INVALID_HANDLE;
    fflush(slot->file);
    long here = ftell(slot->file);
    if (here < 0 || fseek(slot->file, 0, SEEK_END) != 0)
        return -ULVM_FS_ERR_IO;
    long end = ftell(slot->file);
    fseek(slot->file, here, SEEK_SET);
    if (end < 0)
        return -ULVM_FS_ERR_IO;
    if (end > 0x7FFFFFFFl)
        return -ULVM_FS_ERR_LIMIT;
    return (int32_t)end;
}

static inline void unifs_release(UnifsSlot *slot)
{
    if (slot->kind == 1 && slot->file)
        fclose(slot->file);
#if defined(_WIN32)
    if (slot->kind == 2 && slot->find != NULL && slot->find != INVALID_HANDLE_VALUE)
        FindClose(slot->find);
#else
    if (slot->kind == 2 && slot->dir)
        closedir(slot->dir);
#endif
    memset(slot, 0, sizeof(*slot));
}

static inline int32_t unifs_close(void *vctx, int32_t handle)
{
    UnifsContext *ctx = (UnifsContext *)vctx;
    if (handle < 0 || handle >= UNIFS_MAX_HANDLES || ctx->slots[handle].kind == 0)
        return -ULVM_FS_ERR_INVALID_HANDLE;
    UnifsSlot *slot = &ctx->slots[handle];
    int ok = 1;
    if (slot->kind == 1 && fclose(slot->file) != 0)
        ok = 0;
    slot->file = NULL;
    unifs_release(slot);
    return ok ? 0 : -ULVM_FS_ERR_IO;
}

static inline int32_t unifs_remove(void *vctx, const char *path)
{
    char full[UNIFS_FULL_MAX];
    int is_root = 0;
    int rc = unifs_resolve((UnifsContext *)vctx, path, full, &is_root);
    if (rc < 0)
        return rc;
    UNIFS_STAT_T st;
    if (is_root || UNIFS_STAT(full, &st) != 0)
        return is_root ? -ULVM_FS_ERR_WRONG_TYPE : -ULVM_FS_ERR_NOT_FOUND;
    if (UNIFS_IS_DIR(st.st_mode))
        return -ULVM_FS_ERR_WRONG_TYPE;
    return remove(full) == 0 ? 0 : -unifs_errno_to_error(errno);
}

static inline int32_t unifs_rename(void *vctx, const char *from, const char *to)
{
    char a[UNIFS_FULL_MAX], b[UNIFS_FULL_MAX];
    int from_root = 0, to_root = 0;
    int rc = unifs_resolve((UnifsContext *)vctx, from, a, &from_root);
    if (rc < 0)
        return rc;
    rc = unifs_resolve((UnifsContext *)vctx, to, b, &to_root);
    if (rc < 0)
        return rc;
    if (from_root || to_root)
        return -ULVM_FS_ERR_BAD_ARGUMENT;
    UNIFS_STAT_T st;
    if (UNIFS_STAT(a, &st) != 0)
        return -ULVM_FS_ERR_NOT_FOUND;
    if (UNIFS_STAT(b, &st) == 0)
        return -ULVM_FS_ERR_EXISTS;
    return rename(a, b) == 0 ? 0 : -unifs_errno_to_error(errno);
}

static inline int32_t unifs_make_dir(void *vctx, const char *path)
{
    char full[UNIFS_FULL_MAX];
    int is_root = 0;
    int rc = unifs_resolve((UnifsContext *)vctx, path, full, &is_root);
    if (rc < 0)
        return rc;
    if (is_root)
        return -ULVM_FS_ERR_EXISTS;
    return UNIFS_MKDIR(full) == 0 ? 0 : -unifs_errno_to_error(errno);
}

static inline int32_t unifs_remove_dir(void *vctx, const char *path)
{
    char full[UNIFS_FULL_MAX];
    int is_root = 0;
    int rc = unifs_resolve((UnifsContext *)vctx, path, full, &is_root);
    if (rc < 0)
        return rc;
    if (is_root)
        return -ULVM_FS_ERR_BAD_ARGUMENT;
    UNIFS_STAT_T st;
    if (UNIFS_STAT(full, &st) != 0)
        return -ULVM_FS_ERR_NOT_FOUND;
    if (!UNIFS_IS_DIR(st.st_mode))
        return -ULVM_FS_ERR_WRONG_TYPE;
    return UNIFS_RMDIR(full) == 0 ? 0 : -unifs_errno_to_error(errno);
}

static inline int32_t unifs_stat(void *vctx, const char *path, uint32_t *size)
{
    char full[UNIFS_FULL_MAX];
    int is_root = 0;
    int rc = unifs_resolve((UnifsContext *)vctx, path, full, &is_root);
    if (rc < 0)
        return rc;
    UNIFS_STAT_T st;
    if (UNIFS_STAT(full, &st) != 0)
        return -ULVM_FS_ERR_NOT_FOUND;
    if (UNIFS_IS_DIR(st.st_mode))
    {
        *size = 0;
        return ULVM_FS_TYPE_DIR;
    }
    if (!UNIFS_IS_REG(st.st_mode))
        return -ULVM_FS_ERR_WRONG_TYPE;
    *size = st.st_size > 0xFFFFFFFFll ? 0xFFFFFFFFu : (uint32_t)st.st_size;
    return ULVM_FS_TYPE_FILE;
}

static inline int32_t unifs_open_dir(void *vctx, const char *path)
{
    UnifsContext *ctx = (UnifsContext *)vctx;
    char full[UNIFS_FULL_MAX];
    int is_root = 0;
    int rc = unifs_resolve(ctx, path, full, &is_root);
    if (rc < 0)
        return rc;
    UNIFS_STAT_T st;
    if (UNIFS_STAT(full, &st) != 0)
        return -ULVM_FS_ERR_NOT_FOUND;
    if (!UNIFS_IS_DIR(st.st_mode))
        return -ULVM_FS_ERR_WRONG_TYPE;
    int slot_index = unifs_slot_alloc(ctx);
    if (slot_index < 0)
        return -ULVM_FS_ERR_LIMIT;
    UnifsSlot *slot = &ctx->slots[slot_index];
    memset(slot, 0, sizeof(*slot));
    strcpy(slot->dir_path, full);
#if defined(_WIN32)
    char pattern[UNIFS_FULL_MAX + 3];
    strcpy(pattern, full);
    strcat(pattern, "/*");
    slot->find = FindFirstFileA(pattern, &slot->find_data);
    if (slot->find == INVALID_HANDLE_VALUE)
    {
        slot->find = NULL;
        memset(slot, 0, sizeof(*slot));
        return -ULVM_FS_ERR_IO;
    }
    slot->find_pending = 1;
#else
    slot->dir = opendir(full);
    if (!slot->dir)
    {
        int err = errno;
        memset(slot, 0, sizeof(*slot));
        return -unifs_errno_to_error(err);
    }
#endif
    slot->kind = 2;
    return slot_index;
}

static inline int32_t unifs_read_dir(void *vctx, int32_t handle, char *name, uint32_t cap)
{
    UnifsSlot *slot = unifs_slot((UnifsContext *)vctx, handle, 2);
    if (!slot)
        return -ULVM_FS_ERR_INVALID_HANDLE;
    if (cap == 0)
        return -ULVM_FS_ERR_BAD_ARGUMENT;
    for (;;)
    {
        const char *entry;
        int is_dir;
#if defined(_WIN32)
        if (!slot->find_pending)
        {
            if (!FindNextFileA(slot->find, &slot->find_data))
            {
                name[0] = '\0';
                return 0;
            }
        }
        slot->find_pending = 0;
        entry = slot->find_data.cFileName;
        is_dir = (slot->find_data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
#else
        struct dirent *item = readdir(slot->dir);
        if (!item)
        {
            name[0] = '\0';
            return 0;
        }
        entry = item->d_name;
        char full[UNIFS_FULL_MAX + 260];
        if (strlen(slot->dir_path) + strlen(entry) + 2 > sizeof(full))
            continue;
        strcpy(full, slot->dir_path);
        strcat(full, "/");
        strcat(full, entry);
        UNIFS_STAT_T st;
        if (UNIFS_STAT(full, &st) != 0)
            continue;
        is_dir = UNIFS_IS_DIR(st.st_mode);
#endif
        if (!strcmp(entry, ".") || !strcmp(entry, ".."))
            continue;
        size_t n = strlen(entry);
        if (n >= cap)
            n = cap - 1u;
        memcpy(name, entry, n);
        name[n] = '\0';
        return is_dir ? ULVM_FS_TYPE_DIR : ULVM_FS_TYPE_FILE;
    }
}

static inline void unifs_shutdown(void *vctx)
{
    UnifsContext *ctx = (UnifsContext *)vctx;
    for (int i = 0; i < UNIFS_MAX_HANDLES; i++)
        if (ctx->slots[i].kind)
            unifs_close(ctx, i);
}

static const ULVMFsOps UNIFS_OPS = {
    unifs_open, unifs_read, unifs_write, unifs_seek, unifs_size, unifs_close,
    unifs_remove, unifs_rename, unifs_make_dir, unifs_remove_dir, unifs_stat,
    unifs_open_dir, unifs_read_dir, unifs_shutdown
};

#endif
