// Self-checking filesystem test (flag 3). main returns 0 when everything passes,
// otherwise the number of the check that failed.
char fa[16] = "a.txt";
char fb[16] = "b.txt";
char fd[16] = "d";
char fdb[16] = "d/b.txt";
char fup[16] = "../x";
char fmid[16] = "a/../b";
char fcol[16] = "c:x";
char fnone[16] = "none.txt";
char froot[2] = "";
char hello[16] = "hello world";
char world[8] = "WORLD";
char more[8] = "!!";
char name[32];
uint8 buf[32];
uint8 info[4];

uint32 failed = 0;
uint32 n = 0;

void check(uint32 ok)
{
    n = n + 1;
    if (!ok && failed == 0)
        failed = n;
}

int main()
{
    // 1: not enabled yet, everything fails with UNSUPPORTED
    check(fsopen(fa, FS_READ) == 0xFFFFFFFF);
    check(fslasterror() == FS_ERR_UNSUPPORTED);
    flag(FLAG_FILESYSTEM, 1);
    check(isflagsupported(FLAG_FILESYSTEM, 1) == 1);

    // path sandbox
    check(fsopen(fup, FS_READ | FS_CREATE) == 0xFFFFFFFF);
    check(fslasterror() == FS_ERR_BAD_ARGUMENT);
    check(fsopen(fmid, FS_READ | FS_CREATE) == 0xFFFFFFFF);
    check(fsopen(fcol, FS_READ | FS_CREATE) == 0xFFFFFFFF);
    check(fsopen(fa, 0) == 0xFFFFFFFF);          // no access mode
    check(fsopen(fnone, FS_READ) == 0xFFFFFFFF);
    check(fslasterror() == FS_ERR_NOT_FOUND);

    // create, write, seek, read back
    uint32 h = fsopen(fa, FS_READ | FS_WRITE | FS_CREATE | FS_TRUNC);
    check(h != 0xFFFFFFFF);
    check(fswrite(h, hello, 11) == 11);
    check(fsseek(h, 6, FS_SEEK_SET) == 6);
    check(fswrite(h, world, 5) == 5);
    check(fssize(h) == 11);
    check(fsseek(h, 0, FS_SEEK_SET) == 0);
    check(fsread(h, buf, 32) == 11);
    check(buf[0] == 'h' && buf[6] == 'W' && buf[10] == 'D');
    check(fsseek(h, 0 - 5, FS_SEEK_END) == 6);
    check(fsread(h, buf, 32) == 5);
    check(fsread(h, buf, 32) == 0);               // at the end
    check(fsclose(h) == 0);
    check(fsclose(h) == 0xFFFFFFFF);              // already closed
    check(fslasterror() == FS_ERR_INVALID_HANDLE);

    // read-only handles cannot write, write-only cannot read
    h = fsopen(fa, FS_READ);
    check(fswrite(h, more, 2) == 0xFFFFFFFF);
    fsclose(h);
    h = fsopen(fa, FS_WRITE);
    check(fsread(h, buf, 4) == 0xFFFFFFFF);
    fsclose(h);

    // append keeps the old contents, truncate empties
    h = fsopen(fa, FS_APPEND);
    check(fswrite(h, more, 2) == 2);
    fsclose(h);
    h = fsopen(fa, FS_READ);
    check(fssize(h) == 13);
    fsclose(h);
    h = fsopen(fa, FS_WRITE | FS_TRUNC);
    check(fssize(h) == 0);
    fsclose(h);

    // directories, stat, rename, listing
    check(fsmkdir(fd) == 0);
    check(fsmkdir(fd) == 0xFFFFFFFF);
    check(fslasterror() == FS_ERR_EXISTS);
    h = fsopen(fa, FS_WRITE | FS_TRUNC);
    fswrite(h, hello, 11);
    fsclose(h);
    check(fsstat(fa, info) == FS_TYPE_FILE);
    check(info[0] == 0 && info[1] == 0 && info[2] == 0 && info[3] == 11);
    check(fsstat(fd, info) == FS_TYPE_DIR);
    check(fsstat(fnone, info) == 0xFFFFFFFF);
    check(fsrename(fa, fdb) == 0);
    check(fsopen(fa, FS_READ) == 0xFFFFFFFF);
    h = fsopen(fb, FS_WRITE | FS_CREATE);
    fsclose(h);
    check(fsrename(fb, fdb) == 0xFFFFFFFF);       // target exists
    check(fslasterror() == FS_ERR_EXISTS);

    uint32 d = fsopendir(froot);
    check(d != 0xFFFFFFFF);
    uint32 files = 0;
    uint32 dirs = 0;
    uint32 t = fsreaddir(d, name, 32);
    while (t != 0 && t != 0xFFFFFFFF)
    {
        if (t == FS_TYPE_FILE) { files = files + 1; check(name[0] == 'b'); }
        if (t == FS_TYPE_DIR) { dirs = dirs + 1; check(name[0] == 'd'); }
        t = fsreaddir(d, name, 32);
    }
    check(files == 1 && dirs == 1);
    check(fsclose(d) == 0);

    // removing: directories must be empty, files must be files
    check(fsrmdir(fd) == 0xFFFFFFFF);
    check(fslasterror() == FS_ERR_NOT_EMPTY);
    check(fsdelete(fd) == 0xFFFFFFFF);
    check(fslasterror() == FS_ERR_WRONG_TYPE);
    check(fsdelete(fdb) == 0);
    check(fsdelete(fdb) == 0xFFFFFFFF);
    check(fslasterror() == FS_ERR_NOT_FOUND);
    check(fsrmdir(fd) == 0);
    check(fsdelete(fb) == 0);

    // handle limit: 8 open files, the 9th fails, closing one frees a slot
    uint32 hs[9];
    uint32 i = 0;
    while (i < 9) { hs[i] = fsopen(fa, FS_WRITE | FS_CREATE); i = i + 1; }
    check(hs[7] != 0xFFFFFFFF);
    check(hs[8] == 0xFFFFFFFF);
    check(fslasterror() == FS_ERR_LIMIT);
    fsclose(hs[0]);
    h = fsopen(fa, FS_READ);
    check(h != 0xFFFFFFFF);
    fsclose(h);
    i = 1;
    while (i < 8) { fsclose(hs[i]); i = i + 1; }
    check(fsdelete(fa) == 0);

    return failed;
}
