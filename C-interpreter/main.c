#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200112L
#endif

#if defined(_WIN32)
#include <winsock2.h>
#include <ws2tcpip.h>
#endif
#include <SDL2/SDL.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>

#define ULVM_MEM_SIZE 8192
#include "unilang.h"
#include "uniaudio.h"
#include "net_sockets.h"
#include "unifs.h"
#include "host_options.h"

#define DEFAULT_SCALE 10

static int debug_enabled = 0;

#define DEBUG_PRINT(...) \
    do { if (debug_enabled) printf(__VA_ARGS__); } while (0)
#define DEBUG_ERROR(...) \
    do { if (debug_enabled) fprintf(stderr, __VA_ARGS__); } while (0)

#define FRAMEBUFFER_WIDTH 256
#define FRAMEBUFFER_HEIGHT 128

static uint8_t *rom = NULL;
static long romsize = 0;

static SDL_Window *window = NULL;
static SDL_Renderer *renderer = NULL;
static SDL_Texture *screen_texture = NULL;
static uint16_t framebuffer[FRAMEBUFFER_WIDTH * FRAMEBUFFER_HEIGHT];
static uint32_t display_buffer[FRAMEBUFFER_WIDTH * FRAMEBUFFER_HEIGHT];
static uint16_t graphics_width = 0;
static uint16_t graphics_height = 0;
static uint8_t graphics_colorsize = 0;
static uint16_t palette[256];
static int requested_window_width = 0;
static int requested_window_height = 0;
static uint32_t presented_frames = 0;
static uint32_t last_frame_time = 0;
static uint8_t previous_keyboard_state = 0;
static SDL_AudioDeviceID audio_device = 0;
static Uniaudio audio_engine;
static char *save_file_path;
static ULVMFs vm_fs;
static UnifsContext fs_context;

static void my_outputchar(char c)
{
    putchar(c);
}

static uint8_t my_readbyte(uint32_t addr)
{
    if (addr < (uint32_t)romsize)
        return rom[addr];
    return 0;
}

static uint16_t my_normalize_pixel_color(uint16_t color)
{
    if (graphics_colorsize & 0x80)
        color &= (graphics_colorsize == 0x82) ? 0x03 : 0xFF;
    else if (graphics_colorsize == 1)
        color = color ? 1 : 0;
    else if (graphics_colorsize == 4)
        color &= 0x03;
    else if (graphics_colorsize == 8)
        color &= 0xFF;
    else if (graphics_colorsize == 16)
        color &= 0x7FFF;
    return color;
}

static void my_setpixel(uint8_t x, uint8_t y, uint16_t color)
{
    if (!graphics_colorsize || x >= graphics_width || y >= graphics_height)
        return;

    framebuffer[(size_t)y * FRAMEBUFFER_WIDTH + x] = my_normalize_pixel_color(color);
}

static void my_fillrect_fast(uint8_t x, uint8_t y, uint16_t w, uint16_t h, uint16_t color)
{
    if (!graphics_colorsize || x >= graphics_width || y >= graphics_height)
        return;
    if (w > graphics_width - x) w = (uint16_t)(graphics_width - x);
    if (h > graphics_height - y) h = (uint16_t)(graphics_height - y);
    color = my_normalize_pixel_color(color);
    for (uint16_t row = 0; row < h; ++row)
    {
        size_t start = (size_t)(y + row) * FRAMEBUFFER_WIDTH + x;
        for (uint16_t col = 0; col < w; ++col)
            framebuffer[start + col] = color;
    }
}

static void my_blitrow_fast(uint8_t x, uint8_t y, uint16_t count,
                            const uint16_t *colors, const uint8_t *opaque)
{
    if (!graphics_colorsize || y >= graphics_height || x >= graphics_width)
        return;
    if (count > graphics_width - x) count = (uint16_t)(graphics_width - x);
    size_t start = (size_t)y * FRAMEBUFFER_WIDTH + x;
    for (uint16_t col = 0; col < count; ++col)
        if (opaque[col])
            framebuffer[start + col] = my_normalize_pixel_color(colors[col]);
}

static uint16_t my_getpixel(uint8_t x, uint8_t y)
{
    if (!graphics_colorsize || x >= graphics_width || y >= graphics_height)
        return 0;
    return framebuffer[(size_t)y * FRAMEBUFFER_WIDTH + x];
}

static void my_disablegraphics(void);

static uint32_t my_color_to_argb(uint16_t color)
{
    uint8_t red;
    uint8_t green;
    uint8_t blue;

    if (graphics_colorsize & 0x80)
    {
        uint16_t rgb = palette[color & 0xFF];
        red = (uint8_t)(((rgb >> 10) & 0x1F) * 255 / 31);
        green = (uint8_t)(((rgb >> 5) & 0x1F) * 255 / 31);
        blue = (uint8_t)((rgb & 0x1F) * 255 / 31);
    }
    else if (graphics_colorsize == 1)
    {
        red = green = blue = color ? 255 : 0;
    }
    else if (graphics_colorsize == 4)
    {
        red = green = blue = (uint8_t)((color & 0x03) * 85);
    }
    else if (graphics_colorsize == 16)
    {
        red = (uint8_t)(((color >> 10) & 0x1F) * 255 / 31);
        green = (uint8_t)(((color >> 5) & 0x1F) * 255 / 31);
        blue = (uint8_t)((color & 0x1F) * 255 / 31);
    }
    else
    {
        red = (uint8_t)(((color >> 5) & 0x07) * 255 / 7);
        green = (uint8_t)(((color >> 2) & 0x07) * 255 / 7);
        blue = (uint8_t)((color & 0x03) * 255 / 3);
    }

    return 0xFF000000u | ((uint32_t)red << 16) |
           ((uint32_t)green << 8) | blue;
}

static void my_refreshscreen(void)
{
    if (!renderer || !screen_texture)
        return;

    for (uint16_t y = 0; y < graphics_height; ++y)
    {
        for (uint16_t x = 0; x < graphics_width; ++x)
        {
            size_t index = (size_t)y * FRAMEBUFFER_WIDTH + x;
            display_buffer[index] = my_color_to_argb(framebuffer[index]);
        }
    }

    SDL_UpdateTexture(screen_texture, NULL, display_buffer,
                      FRAMEBUFFER_WIDTH * (int)sizeof(display_buffer[0]));
    SDL_RenderClear(renderer);
    // SDL's logical-size viewport scales to the current window and letterboxes
    // when its aspect ratio differs from the VM display.
    SDL_RenderCopy(renderer, screen_texture, NULL, NULL);
    SDL_RenderPresent(renderer);
    uint32_t now = SDL_GetTicks();
    if (debug_enabled)
    {
        DEBUG_PRINT("[debug] frame %u presented at %u ms (+%u ms)\n",
                    (unsigned)++presented_frames, (unsigned)now,
                    (unsigned)(last_frame_time ? now - last_frame_time : 0));
        last_frame_time = now;
    }
}

static void my_clearscreen(void)
{
    memset(framebuffer, 0, sizeof(framebuffer));
}

static void my_setpalette(uint8_t index, uint16_t color)
{
    palette[index] = color & 0x7FFF;
}

static void my_enablegraphics(uint16_t wx, uint16_t wy, uint8_t colorsize)
{
    if ((wx != 64 && wx != 128 && wx != 256) || (wy != 64 && wy != 128) ||
        (colorsize != 1 && colorsize != 4 && colorsize != 8 && colorsize != 16 &&
         colorsize != 0x82 && colorsize != 0x88))
    {
        DEBUG_ERROR("[debug] unsupported graphics mode: %ux%u, %u bits per pixel\n",
                    wx, wy, colorsize);
        return;
    }

    my_disablegraphics();
    int default_scale = (wx <= 128 && wy <= 64) ? DEFAULT_SCALE : 5;
    int window_width = requested_window_width ? requested_window_width : wx * default_scale;
    int window_height = requested_window_height ? requested_window_height : wy * default_scale;
    DEBUG_PRINT("[debug] enabling graphics: %ux%u, window=%dx%d\n",
                wx, wy, window_width, window_height);
    window = SDL_CreateWindow("unilang", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                               window_width, window_height, SDL_WINDOW_RESIZABLE);
    if (!window)
    {
        DEBUG_ERROR("[debug] SDL_CreateWindow failed: %s\n", SDL_GetError());
        return;
    }
    graphics_width = wx;
    graphics_height = wy;
    graphics_colorsize = colorsize;
    if (colorsize & 0x80)
    {
        // default palettes: 2-bit = black/dark/light/white, 8-bit = RGB332 expanded to RGB555
        for (int i = 0; i < 256; ++i)
        {
            if (colorsize == 0x82)
            {
                uint16_t v = (uint16_t)((i & 3) * 31 / 3);
                palette[i] = (uint16_t)((v << 10) | (v << 5) | v);
            }
            else
            {
                palette[i] = (uint16_t)(((((i >> 5) & 7) * 31 / 7) << 10) |
                                        ((((i >> 2) & 7) * 31 / 7) << 5) |
                                        ((i & 3) * 31 / 3));
            }
        }
    }
    renderer = SDL_CreateRenderer(window, -1, SDL_RENDERER_ACCELERATED);
    if (!renderer)
    {
        DEBUG_ERROR("[debug] accelerated renderer unavailable: %s; trying software renderer\n",
                    SDL_GetError());
        renderer = SDL_CreateRenderer(window, -1, SDL_RENDERER_SOFTWARE);
    }
    if (!renderer)
    {
        DEBUG_ERROR("[debug] SDL_CreateRenderer failed: %s\n", SDL_GetError());
        my_disablegraphics();
        return;
    }
    if (SDL_RenderSetLogicalSize(renderer, wx, wy) != 0)
    {
        DEBUG_ERROR("[debug] SDL_RenderSetLogicalSize failed: %s\n", SDL_GetError());
        my_disablegraphics();
        return;
    }
    SDL_RenderSetIntegerScale(renderer, SDL_FALSE);
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "0");
    screen_texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ARGB8888,
                                       SDL_TEXTUREACCESS_STREAMING, wx, wy);
    if (!screen_texture)
    {
        DEBUG_ERROR("[debug] SDL_CreateTexture failed: %s\n", SDL_GetError());
        my_disablegraphics();
        return;
    }
    DEBUG_PRINT("[debug] graphics window created\n");
    my_clearscreen();
    my_refreshscreen();
}

static void my_disablegraphics(void)
{
    if (renderer)
    {
        if (screen_texture)
        {
            SDL_DestroyTexture(screen_texture);
            screen_texture = NULL;
        }
        SDL_DestroyRenderer(renderer);
        renderer = NULL;
    }
    if (window)
    {
        SDL_DestroyWindow(window);
        window = NULL;
    }
    graphics_width = 0;
    graphics_height = 0;
    graphics_colorsize = 0;
}

static uint8_t my_getkeyboard(void)
{
    SDL_PumpEvents();
    const uint8_t *keys = SDL_GetKeyboardState(NULL);
    uint8_t state = 0;
    state |= keys[SDL_SCANCODE_UP] << 0;
    state |= keys[SDL_SCANCODE_DOWN] << 1;
    state |= keys[SDL_SCANCODE_LEFT] << 2;
    state |= keys[SDL_SCANCODE_RIGHT] << 3;
    state |= keys[SDL_SCANCODE_C] << 4;
    state |= keys[SDL_SCANCODE_V] << 5;
    state |= keys[SDL_SCANCODE_BACKSPACE] << 6;
    state |= keys[SDL_SCANCODE_RETURN] << 7;
    if (state != previous_keyboard_state)
    {
        DEBUG_PRINT("[debug] keyboard state: 0x%02x -> 0x%02x\n",
                    (unsigned)previous_keyboard_state, (unsigned)state);
        previous_keyboard_state = state;
    }
    return state;
}

static uint64_t my_gettime(void)
{
    return SDL_GetTicks64();
}

static void my_sleep(uint32_t ms)
{
    SDL_Delay(ms);
}

static void my_audio_callback(void *userdata, Uint8 *stream, int length)
{
    Uniaudio *audio = (Uniaudio *)userdata;
    uniaudio_render(audio, (int16_t *)stream, (uint32_t)(length / (int)sizeof(int16_t)));
}

static void my_beep(uint32_t frequency, uint32_t duration_ms)
{
    if (audio_device)
    {
        SDL_LockAudioDevice(audio_device);
        uniaudio_beep(&audio_engine, frequency, duration_ms);
        SDL_UnlockAudioDevice(audio_device);
    }
}

static uint32_t my_audio_command(uint8_t command, uint32_t a, uint32_t b)
{
    if (!audio_device)
        return UINT32_MAX;
    SDL_LockAudioDevice(audio_device);
    uint32_t result = uniaudio_command(&audio_engine, command, a, b);
    SDL_UnlockAudioDevice(audio_device);
    return result;
}

static uint32_t my_pcm_play(const uint8_t *data, uint32_t len, uint32_t rate, uint8_t volume, uint8_t flags)
{
    if (!audio_device)
        return UINT32_MAX;
    SDL_LockAudioDevice(audio_device);
    uint32_t voice = uniaudio_pcm_play(&audio_engine, data, len, rate, volume, flags);
    SDL_UnlockAudioDevice(audio_device);
    return voice;
}

static uint32_t my_pcm_stream(uint32_t rate, uint8_t volume, uint8_t flags)
{
    if (!audio_device)
        return UINT32_MAX;
    SDL_LockAudioDevice(audio_device);
    uint32_t voice = uniaudio_pcm_stream(&audio_engine, rate, volume, flags);
    SDL_UnlockAudioDevice(audio_device);
    return voice;
}

static uint32_t my_pcm_write(uint32_t voice, const uint8_t *data, uint32_t len)
{
    if (!audio_device)
        return UINT32_MAX;
    SDL_LockAudioDevice(audio_device);
    uint32_t accepted = uniaudio_pcm_write(&audio_engine, voice, data, len);
    SDL_UnlockAudioDevice(audio_device);
    return accepted;
}

static uint32_t my_pcm_alloc(uint32_t bytes)
{
    if (!audio_device)
        return 0;
    SDL_LockAudioDevice(audio_device);
    uint32_t ok = uniaudio_pcm_alloc(&audio_engine, bytes);
    SDL_UnlockAudioDevice(audio_device);
    return ok;
}

static uint32_t my_pcm_unalloc(void)
{
    if (!audio_device)
        return 0;
    SDL_LockAudioDevice(audio_device);
    uint32_t ok = uniaudio_pcm_unalloc(&audio_engine);
    SDL_UnlockAudioDevice(audio_device);
    return ok;
}

static int my_audio_load(uint8_t kind, uint8_t index, const uint8_t *data, uint32_t len)
{
    if (!audio_device)
        return 0;
    SDL_LockAudioDevice(audio_device);
    int result = uniaudio_load(&audio_engine, kind, index, data, len);
    SDL_UnlockAudioDevice(audio_device);
    if (!result)
        fprintf(stderr, "[audio] invalid data kind/index/length (%u/%u/%u)\n",
                (unsigned)kind, (unsigned)index, (unsigned)len);
    return result;
}

static int my_save(uint8_t *data, uint32_t len)
{
    if (!save_file_path || len > ULVM_MEM_SIZE)
        return 0;
    FILE *f = fopen(save_file_path, "wb");
    if (!f)
    {
        fprintf(stderr, "[save] cannot open %s: %s\n", save_file_path, strerror(errno));
        return 0;
    }
    uint8_t size[4] = {(uint8_t)(len >> 24), (uint8_t)(len >> 16),
                       (uint8_t)(len >> 8), (uint8_t)len};
    int ok = fwrite(size, 1, sizeof(size), f) == sizeof(size) &&
             fwrite(data, 1, len, f) == len;
    if (fclose(f) != 0)
        ok = 0;
    if (!ok)
        fprintf(stderr, "[save] failed writing %s\n", save_file_path);
    return ok;
}

static int my_load(uint8_t *data, uint32_t len)
{
    if (!save_file_path || len > ULVM_MEM_SIZE)
        return 0;
    FILE *f = fopen(save_file_path, "rb");
    if (!f)
    {
        fprintf(stderr, "[save] cannot open %s: %s\n", save_file_path, strerror(errno));
        return 0;
    }
    uint8_t size[4];
    int ok = fread(size, 1, sizeof(size), f) == sizeof(size);
    uint32_t stored = ok ? ((uint32_t)size[0] << 24) | ((uint32_t)size[1] << 16) |
                           ((uint32_t)size[2] << 8) | size[3] : 0;
    if (!ok || stored > ULVM_MEM_SIZE || stored < len)
        ok = 0;
    uint8_t *staged = NULL;
    if (ok && len)
    {
        staged = (uint8_t *)malloc(len);
        if (!staged)
            ok = 0;
        else if (fread(staged, 1, len, f) != len)
            ok = 0;
    }
    if (fclose(f) != 0)
        ok = 0;
    if (ok && len)
        memcpy(data, staged, len);
    free(staged);
    if (!ok)
        fprintf(stderr, "[save] invalid or undersized save data in %s\n", save_file_path);
    return ok;
}

static char *my_save_path(const char *bytecode_path)
{
    size_t len = strlen(bytecode_path);
    size_t base = len;
    for (size_t i = len; i > 0; i--)
    {
        if (bytecode_path[i - 1] == '/' || bytecode_path[i - 1] == '\\')
            break;
        if (bytecode_path[i - 1] == '.')
        {
            base = i - 1;
            break;
        }
    }
    char *path = (char *)malloc(base + 5);
    if (!path)
        return NULL;
    memcpy(path, bytecode_path, base);
    memcpy(path + base, ".uls", 5);
    return path;
}

static int my_open_audio(void)
{
    if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0)
    {
        fprintf(stderr, "[audio] SDL audio unavailable: %s\n", SDL_GetError());
        return 0;
    }
    SDL_AudioSpec desired;
    SDL_zero(desired);
    desired.freq = (int)UNIAUDIO_SAMPLE_RATE;
    desired.format = AUDIO_S16SYS;
    desired.channels = 1;
    desired.samples = 512;
    desired.callback = my_audio_callback;
    desired.userdata = &audio_engine;
    audio_device = SDL_OpenAudioDevice(NULL, 0, &desired, NULL, 0);
    if (!audio_device)
    {
        fprintf(stderr, "[audio] cannot open SDL audio device: %s\n", SDL_GetError());
        return 0;
    }
    SDL_PauseAudioDevice(audio_device, 0);
    return 1;
}

static int my_isflagsupported(uint8_t flag, uint8_t val)
{
    int supported = 0;
    if (flag == 0)
    {
        supported = val == 1 || val == 2 || val == 3 || val == 4 || val == 5 || val == 6 || val == 7 || val == 8 || val == 9 || val == 10 || val == 11 || val == 12;
    }
    else if (flag == 1)
    {
        supported = val == 1;
    }
    else if (flag == 2)
    {
        supported = audio_device && (val >= 1 && val <= 3);
    }

    DEBUG_PRINT("[debug] isflagsupported(%u, %u) -> %s\n",
                (unsigned)flag, (unsigned)val, supported ? "yes" : "no");
    return supported;
}

static int pump_events(void)
{
    SDL_Event e;
    while (SDL_PollEvent(&e))
    {
        if (e.type == SDL_QUIT)
        {
            DEBUG_PRINT("[debug] SDL quit event received\n");
            return 1;
        }
    }
    return 0;
}

static void print_hot_instructions(const UnilangVM *vm)
{
    uint32_t best_pc[5] = {0};
    uint32_t best_hits[5] = {0};
    for (uint32_t pc = 0; pc < (uint32_t)romsize; ++pc)
    {
        uint32_t hits = vm->instruction_hits[pc];
        for (size_t rank = 0; rank < 5; ++rank)
        {
            if (hits > best_hits[rank])
            {
                for (size_t move = 4; move > rank; --move)
                {
                    best_hits[move] = best_hits[move - 1];
                    best_pc[move] = best_pc[move - 1];
                }
                best_hits[rank] = hits;
                best_pc[rank] = pc;
                break;
            }
        }
    }

    for (size_t rank = 0; rank < 5 && best_hits[rank]; ++rank)
    {
        printf("[debug] hot PC %u: %u instructions; bytes:",
               (unsigned)best_pc[rank], (unsigned)best_hits[rank]);
        for (uint32_t offset = 0; offset < 8 && best_pc[rank] + offset < (uint32_t)romsize; ++offset)
            printf(" %02x", (unsigned)rom[best_pc[rank] + offset]);
        putchar('\n');
    }
    memset(vm->instruction_hits, 0, (size_t)romsize * sizeof(*vm->instruction_hits));
}

static int parse_window_size(const char *value, int *width, int *height)
{
    char *separator;
    char *end;
    long parsed_width;
    long parsed_height;

    errno = 0;
    parsed_width = strtol(value, &separator, 10);
    if (errno || separator == value || (*separator != 'x' && *separator != 'X'))
        return 0;

    const char *height_text = separator + 1;
    errno = 0;
    parsed_height = strtol(height_text, &end, 10);
    if (errno || end == height_text || *end != '\0' ||
        parsed_width < 64 || parsed_width > 16384 ||
        parsed_height < 64 || parsed_height > 16384)
        return 0;

    *width = (int)parsed_width;
    *height = (int)parsed_height;
    return 1;
}

static void print_usage(const char *program)
{
    fprintf(stderr,
            "Usage: %s <bytecode file> [-debug] [--net] [--window-size WIDTHxHEIGHT]\n",
            program);
}

int main(int argc, char **argv)
{
    const char *bytecode_path = NULL;
    int networking_enabled = ULVM_desktop_network_flag(argc, argv);
    for (int i = 1; i < argc; i++)
    {
        if (strcmp(argv[i], "-debug") == 0)
            debug_enabled = 1;
        else if (strcmp(argv[i], "--net") == 0) { }
        else if (strcmp(argv[i], "--window-size") == 0)
        {
            if (++i >= argc || !parse_window_size(argv[i],
                                                   &requested_window_width,
                                                   &requested_window_height))
            {
                fprintf(stderr, "Invalid window size; expected WIDTHxHEIGHT (64-16384).\n");
                print_usage(argv[0]);
                return 1;
            }
        }
        else if (strncmp(argv[i], "--window-size=", 14) == 0)
        {
            if (!parse_window_size(argv[i] + 14,
                                   &requested_window_width,
                                   &requested_window_height))
            {
                fprintf(stderr, "Invalid window size; expected WIDTHxHEIGHT (64-16384).\n");
                print_usage(argv[0]);
                return 1;
            }
        }
        else if (!bytecode_path)
            bytecode_path = argv[i];
        else
        {
            fprintf(stderr, "Unexpected argument: %s\n", argv[i]);
            print_usage(argv[0]);
            return 1;
        }
    }

    if (!bytecode_path)
    {
        print_usage(argv[0]);
        return 1;
    }

    FILE *f = fopen(bytecode_path, "rb");
    if (!f)
    {
        fprintf(stderr, "Could not open %s\n", bytecode_path);
        return 1;
    }
    if (fseek(f, 0, SEEK_END) != 0)
    {
        fprintf(stderr, "Could not seek in %s\n", bytecode_path);
        fclose(f);
        return 1;
    }
    romsize = ftell(f);
    if (romsize <= 0 || fseek(f, 0, SEEK_SET) != 0)
    {
        fprintf(stderr, "Invalid bytecode file: %s\n", bytecode_path);
        fclose(f);
        return 1;
    }
    rom = malloc((size_t)romsize);
    if (!rom)
    {
        fprintf(stderr, "Could not allocate %ld bytes for bytecode\n", romsize);
        fclose(f);
        return 1;
    }
    if (fread(rom, 1, (size_t)romsize, f) != (size_t)romsize)
    {
        fprintf(stderr, "Could not read bytecode file: %s\n", bytecode_path);
        free(rom);
        fclose(f);
        return 1;
    }
    fclose(f);
    DEBUG_PRINT("[debug] loaded bytecode %s (%ld bytes)\n", bytecode_path, romsize);

    save_file_path = my_save_path(bytecode_path);
    if (!save_file_path)
    {
        fprintf(stderr, "Could not allocate save-file path\n");
        free(rom);
        return 1;
    }
    uniaudio_init(&audio_engine);
#if defined(__APPLE__)
    signal(SIGPIPE, SIG_IGN);
#endif
    int net_ready = networking_enabled && ULVM_net_socket_init();
    if (SDL_Init(SDL_INIT_VIDEO) != 0)
    {
        printf("SDL_Init failed: %s\n", SDL_GetError());
        if (net_ready) ULVM_net_socket_quit();
        return 1;
    }
    my_open_audio();
    DEBUG_PRINT("[debug] SDL video subsystem initialized\n");
    DEBUG_PRINT("[debug] VM RAM configured: %u bytes\n", (unsigned)ULVM_MEM_SIZE);
    UnilangVM vm;
    ULVM_init(&vm, my_outputchar, my_readbyte);
    ULVMNet net;
    ULVM_net_init(&net);
    ULVMDesktopNetContext net_context;
    ULVM_desktop_net_context_init(&net_context);
    net_context.owner = &net;
    if (net_ready)
    {
        ULVM_net_set_ops(&net, &ULVM_DESKTOP_NET_OPS, &net_context);
        ULVM_set_net(&vm, &net);
    }
    if (debug_enabled)
    {
        vm.instruction_hits = calloc((size_t)romsize, sizeof(*vm.instruction_hits));
        if (!vm.instruction_hits)
        {
            fprintf(stderr, "Could not allocate VM instruction profiling data\n");
            my_disablegraphics();
            if (vm.net) ULVM_net_shutdown(vm.net);
            SDL_Quit();
            if (net_ready) ULVM_net_socket_quit();
            free(rom);
            return 1;
        }
    }
    ULVM_set_rom(&vm, rom, (uint32_t)romsize);  // fast instruction fetch, no callback per byte
    ULVM_set_graphics(&vm, my_setpixel, my_getpixel, my_refreshscreen, my_enablegraphics, my_disablegraphics, my_clearscreen);
    ULVM_set_graphics_fast(&vm, my_fillrect_fast, my_blitrow_fast);
    ULVM_set_keyboard(&vm, my_getkeyboard);
    ULVM_set_time(&vm, my_gettime, my_sleep);
    ULVM_set_flagsupport(&vm, my_isflagsupported);
    ULVM_set_palette(&vm, my_setpalette);
    ULVM_set_storage(&vm, my_save, my_load);
    ULVM_set_audio(&vm, my_beep, my_audio_command, my_audio_load);
    ULVM_set_pcm(&vm, my_pcm_play);
    ULVM_set_pcm_stream(&vm, my_pcm_stream, my_pcm_write);
    ULVM_set_pcm_buffer(&vm, my_pcm_alloc, my_pcm_unalloc);
    {
        // Filesystem (flag 3): the real filesystem. Paths go to the OS as written, relative ones
        // from the current directory. Pass a folder to unifs_init instead of NULL to confine it.
        unifs_init(&fs_context, NULL);
        ULVM_fs_set_ops(&vm_fs, &UNIFS_OPS, &fs_context);
        ULVM_set_fs(&vm, &vm_fs);
    }

    // Run in batches and handle window events between them: far cheaper than
    // polling SDL after every single instruction.
    DEBUG_PRINT("[debug] starting VM run\n");
    uint32_t last_status_time = SDL_GetTicks();
    uint64_t completed_batches = 0;
    while (!ULVM_run(&vm, 256))
    {
        completed_batches++;
        uint32_t now = SDL_GetTicks();
        if (debug_enabled && now - last_status_time >= 1000)
        {
            printf("[debug] VM active: pc=%u, batches=%llu\n",
                   (unsigned)vm.pc, (unsigned long long)completed_batches);
            print_hot_instructions(&vm);
            last_status_time = now;
        }
        if (pump_events())
            break;
    }
    if (vm.faulted)
    {
        if (vm.fault_opcode)
            DEBUG_ERROR("[debug] VM stopped on invalid opcode 0x%02x at bytecode offset %u\n",
                        (unsigned)vm.fault_opcode, (unsigned)vm.fault_pc);
        else
            DEBUG_ERROR("[debug] VM program counter left bytecode at offset %u\n",
                        (unsigned)vm.fault_pc);
    }
    else
    {
        DEBUG_PRINT("[debug] VM run finished at bytecode offset %u\n", (unsigned)vm.pc);
    }

    my_disablegraphics();
    if (vm.net) ULVM_net_shutdown(vm.net);
    my_pcm_unalloc();
    ULVM_fs_shutdown(&vm_fs);
    if (audio_device)
        SDL_CloseAudioDevice(audio_device);
    SDL_Quit();
    if (net_ready) ULVM_net_socket_quit();
    free(vm.instruction_hits);
    free(rom);
    free(save_file_path);
    return (int)vm.exit_code;
}
