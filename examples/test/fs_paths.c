// Self-checking test of real filesystem paths (flag 3 without a sandbox): "." and "..", nested
// folders and paths that climb out of a folder and back in. The runner starts it in an empty
// scratch directory (headless -cwd). main returns 0 when everything passes, otherwise the
// number of the check that failed.
char top[8] = "top";
char sub[16] = "top/sub";
char deep[16] = "top/sub/f.txt";
char viaup[32] = "top/sub/../sub/./f.txt";
char sibling[32] = "top/sub/../g.txt";
char dot[2] = ".";
char dotdot[3] = "..";
char climb[32] = "top/sub/../../top/g.txt";
char text[8] = "abc";
char name[32];
uint8 buf[8];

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
    flag(FLAG_FILESYSTEM, 1);
    check(fsmkdir(top) == 0);
    check(fsmkdir(sub) == 0);

    uint32 h = fsopen(deep, FS_WRITE | FS_CREATE | FS_TRUNC);
    check(h != 0xFFFFFFFF);
    check(fswrite(h, text, 3) == 3);
    check(fsclose(h) == 0);

    // the same file through paths that use "." and ".."
    h = fsopen(viaup, FS_READ);
    check(h != 0xFFFFFFFF);
    check(fsread(h, buf, 8) == 3);
    check(buf[0] == 'a' && buf[2] == 'c');
    fsclose(h);

    h = fsopen(sibling, FS_WRITE | FS_CREATE);
    check(h != 0xFFFFFFFF);
    fsclose(h);
    check(fsstat(climb, buf) == FS_TYPE_FILE);     // up two levels and back into top

    // "." and ".." are directories you can list
    uint32 d = fsopendir(dot);
    check(d != 0xFFFFFFFF);
    uint32 seen = 0;
    uint32 t = fsreaddir(d, name, 32);
    while (t != 0 && t != 0xFFFFFFFF)
    {
        if (name[0] == 't' && name[1] == 'o' && name[2] == 'p') seen = seen + 1;
        t = fsreaddir(d, name, 32);
    }
    check(seen == 1);
    fsclose(d);
    check(fsstat(dotdot, buf) == FS_TYPE_DIR);

    // clean up
    check(fsdelete(sibling) == 0);
    check(fsdelete(viaup) == 0);
    check(fsrmdir(sub) == 0);
    check(fsrmdir(top) == 0);
    check(fsstat(top, buf) == 0xFFFFFFFF);
    return failed;
}
