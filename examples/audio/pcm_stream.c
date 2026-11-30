// PCM streaming (audio mode 3): generate a square wave in RAM and keep the stream buffer topped up.
// pcmwrite() returns how many bytes fit, pcmfree() how much room is left (2048 bytes per stream).
uint8 chunk[256];

int main()
{
    flag(FLAG_AUDIO, AUDIO_PCM);
    if (!isflagsupported(FLAG_AUDIO, AUDIO_PCM)) { printf("no pcm\n"); return 1; }
    if (!pcmalloc(4096)) { printf("no buffer\n"); return 1; }
    uint32 voice = pcmstream(8000, 200, 0);
    if (voice == 255) { printf("no stream\n"); return 1; }
    uint32 phase = 0;
    for (uint32 round = 0; round < 40; round++)
    {
        while (pcmfree(voice) >= 256)
        {
            for (uint32 i = 0; i < 256; i++)
            {
                chunk[i] = ((phase >> 4) & 1) ? 192 : 64;
                phase++;
            }
            pcmwrite(voice, chunk, 256);
        }
        sleep(16);
    }
    printf("free=%u status=%u\n", pcmfree(voice), pcmstatus(voice));
    pcmstop(voice);
    printf("after stop status=%u free=%u\n", pcmstatus(voice), pcmfree(voice));
    return 0;
}
