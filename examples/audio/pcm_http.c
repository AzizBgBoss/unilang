/* Streams a raw unsigned 8-bit mono PCM file at 16000 Hz over HTTP into a streamed voice.
   Serve the folder that holds file.pcm first, for example:
       python -m http.server 8000
   Change the URL below to match. The desktop host accepts http:// and https:// URLs and DNS
   names; the ESP32 host takes numeric IPv4 http:// URLs only. */

uint8 chunk[256];

int main()
{
    char url[64] = "http://192.168.1.67:8000/file.pcm";
    char path[2] = "";
    char headers[4] = "";

    flag(FLAG_AUDIO, AUDIO_PCM);
    flag(15, 1);
    if (!isflagsupported(FLAG_AUDIO, AUDIO_PCM)) { printf("no pcm\n"); return 1; }
    if (!isflagsupported(15, 1)) { printf("no network\n"); return 1; }

    // 8192 bytes is about 512 ms of audio at 16 kHz, enough to ride out network jitter.
    if (!pcmalloc(8192)) { printf("no buffer\n"); return 1; }
    uint32 voice = pcmstream(32000, 200, 0);
    if (voice == 255) { printf("no stream\n"); pcmunalloc(); return 1; }

    // The empty path means "use the path from the URL", so /file.pcm is requested.
    uint32 h = netopen(NET_HTTP, 0, 0, url, 0);
    if (h == 0xffffffff) { printf("netopen failed\n"); pcmunalloc(); return 2; }
    if (!nethttp(h, NET_HTTP_GET, path, headers, chunk, 0))
    { printf("request failed\n"); netclose(h); pcmunalloc(); return 3; }

    // Wait for the response headers, or for the connection to fail.
    uint32 status = 0;
    uint32 waited = 0;
    while (!status && waited < 5000)
    {
        status = nethttpstatus(h);
        if (netstatus(h) == NET_CLOSED) break;
        if (!status) { sleep(1); waited = waited + 1; }
    }
    if (status != 200) { printf("HTTP %u\n", status); netclose(h); pcmunalloc(); return 4; }

    // Prebuffer a little so the first samples do not underrun.
    while (netavail(h) < 1024 && netstatus(h) != NET_CLOSED) sleep(4);

    uint32 total = 0;
    while (1)
    {
        uint32 avail = netavail(h);
        if (avail == 0 && netstatus(h) == NET_CLOSED) break;
        uint32 room = pcmfree(voice);
        uint32 n = avail;
        if (n > 256) n = 256;
        if (n > room) n = room;
        if (n > 0)
        {
            uint32 got = netrecv(h, chunk, n);
            if (got > 0) { pcmwrite(voice, chunk, got); total = total + got; }
        }
        else
            sleep(4);
    }

    printf("streamed %u bytes\n", total);
    pcmstop(voice);
    netclose(h);
    pcmunalloc();
    return 0;
}
