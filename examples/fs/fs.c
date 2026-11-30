// Filesystem demo (flag 3): write, read back, seek, list, rename, delete.
// Paths and buffers must live in RAM, so paths are char arrays rather than string literals.
// Runs in the current directory: it creates fs_demo.txt and fs_demo_dir/ and removes them again.
char name[32] = "fs_demo.txt";
char moved[32] = "fs_demo_dir/n.txt";
char folder[16] = "fs_demo_dir";
char root[2] = ".";
char text[16] = "hello world";
char world[8] = "WORLD";
char entry[32];
uint8 info[4];
uint8 data[16];

int main()
{
    flag(FLAG_FILESYSTEM, 1);
    if (!isflagsupported(FLAG_FILESYSTEM, 1)) { printf("no fs\n"); return 1; }

    uint32 h = fsopen(name, FS_WRITE | FS_CREATE | FS_TRUNC | FS_READ);
    printf("open=%u\n", h);
    printf("wrote=%u\n", fswrite(h, text, 11));
    fsseek(h, 6, FS_SEEK_SET);
    fswrite(h, world, 5);
    printf("size=%u\n", fssize(h));
    fsseek(h, 0, FS_SEEK_SET);
    uint32 n = fsread(h, data, 16);
    printf("read=%u\n", n);
    for (uint32 i = 0; i < n; i++) putchar(data[i]);
    putchar('\n');
    fsclose(h);

    printf("mkdir=%u\n", fsmkdir(folder));
    printf("mkdir again=%u err=%u\n", fsmkdir(folder), fslasterror());
    printf("rename=%u\n", fsrename(name, moved));
    printf("stat=%u size=%u\n", fsstat(moved, info), (info[2] << 8) | info[3]);

    uint32 d = fsopendir(root);
    uint32 t = fsreaddir(d, entry, 32);
    while (t != 0 && t != 0xFFFFFFFF)
    {
        printf("entry type=%u: %s\n", t, entry);
        t = fsreaddir(d, entry, 32);
    }
    fsclose(d);

    printf("delete=%u\n", fsdelete(moved));
    printf("delete again=%u err=%u\n", fsdelete(moved), fslasterror());
    printf("rmdir=%u\n", fsrmdir(folder));
    return 0;
}
