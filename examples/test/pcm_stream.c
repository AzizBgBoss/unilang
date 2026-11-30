// Self-checking PCM streaming test (audio mode 3). main returns 0 when everything passes,
// otherwise the number of the check that failed. The regression runner captures audio (-wav),
// which is what makes the mixer drain the stream buffers during sleep().
uint8 buf[512];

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
    flag(FLAG_AUDIO, AUDIO_PCM);
    check(isflagsupported(FLAG_AUDIO, AUDIO_PCM) == 1);

    uint32 i = 0;
    while (i < 512) { buf[i] = 128 + (i & 63); i = i + 1; }

    uint32 a = pcmstream(8000, 200, 0);
    check(a != 255);
    check(pcmstatus(a) == 1);
    check(pcmfree(a) == 2048);

    // the ring buffer takes 2048 bytes, then reports full
    uint32 total = 0;
    i = 0;
    while (i < 5) { total = total + pcmwrite(a, buf, 512); i = i + 1; }
    check(total == 2048);
    check(pcmfree(a) == 0);
    check(pcmwrite(a, buf, 512) == 0);

    // a second stream gets its own buffer, a third is refused (two rings by default)
    uint32 b = pcmstream(22050, 100, 0);
    check(b != 255 && b != a);
    check(pcmfree(b) == 2048);
    check(pcmwrite(b, buf, 100) == 100);
    check(pcmfree(b) == 1948);
    check(pcmstream(8000, 100, 0) == 255);

    // non-stream voices are rejected
    check(pcmwrite(7, buf, 16) == 0xFFFFFFFF);
    check(pcmfree(7) == 0xFFFFFFFF);

    // the mixer drains the buffer: 2048 bytes at 8000 Hz take 256 ms
    sleep(300);
    check(pcmfree(a) == 2048);
    check(pcmstatus(a) == 1);                     // still open while empty (plays silence)

    // stopping frees the voice and its buffer
    pcmstop(a);
    check(pcmstatus(a) == 0);
    check(pcmfree(a) == 0xFFFFFFFF);
    check(pcmwrite(a, buf, 16) == 0xFFFFFFFF);
    uint32 c = pcmstream(8000, 100, 0);
    check(c != 255);
    pcmstop(b);
    pcmstop(c);

    // streaming needs audio mode 3
    flag(FLAG_AUDIO, AUDIO_OFF);
    check(pcmstream(8000, 100, 0) == 255);

    return failed;
}
