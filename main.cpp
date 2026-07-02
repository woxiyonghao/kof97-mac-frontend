#include <iostream>
#include <string>
#include <vector>
#include <dlfcn.h>
#include <SDL.h>
#include "libretro.h"

// =========================================================================
// 第一部分：Libretro 核心函数指针定义
// =========================================================================
// 这些函数指针就像是“接口”。我们将使用 dlopen 加载模拟器核心 (dylib) 后，
// 把 dylib 里面的真实函数地址绑定到这些指针上，从而能够用 C++ 去控制核心。
void (*core_retro_init)(void);
void (*core_retro_deinit)(void);
unsigned (*core_retro_api_version)(void);
void (*core_retro_get_system_info)(struct retro_system_info *info);
void (*core_retro_get_system_av_info)(struct retro_system_av_info *info);
void (*core_retro_set_environment)(retro_environment_t);
void (*core_retro_set_video_refresh)(retro_video_refresh_t);
void (*core_retro_set_audio_sample)(retro_audio_sample_t);
void (*core_retro_set_audio_sample_batch)(retro_audio_sample_batch_t);
void (*core_retro_set_input_poll)(retro_input_poll_t);
void (*core_retro_set_input_state)(retro_input_state_t);
bool (*core_retro_load_game)(const struct retro_game_info *game);
void (*core_retro_unload_game)(void);
void (*core_retro_run)(void);

// =========================================================================
// 第二部分：SDL2 前端状态与配置变量
// =========================================================================
// 这些变量用于记录我们在 Mac 原生系统上的窗口、渲染器和纹理对象
SDL_Window* window = nullptr;
SDL_Renderer* renderer = nullptr;
SDL_Texture* texture = nullptr;

// 记录核心期望的视频分辨率和颜色格式。核心每帧传来的像素就是这种格式。
int video_width = 320;
int video_height = 240;
int video_pitch = 0;
retro_pixel_format pixel_format = RETRO_PIXEL_FORMAT_0RGB1555; // 默认颜色格式

// SDL 音频设备 ID
SDL_AudioDeviceID audio_dev;

// 记录键盘状态。数组下标对应的是 Libretro 的标准按键 ID (如 RETRO_DEVICE_ID_JOYPAD_A)
// 1 表示按下，0 表示松开
uint16_t input_state[16] = {0};

// =========================================================================
// 第三部分：注册给核心的“回调函数” (Callbacks)
// =========================================================================
// 这些函数不是我们主动调用的，而是我们“交”给核心的。核心在需要的时候会调用它们。

// 日志回调：当核心运行中需要打印调试信息时，会调用这个函数
static void core_log_callback(enum retro_log_level level, const char *fmt, ...) {
    va_list args;
    va_start(args, fmt);
    vprintf(fmt, args);
    va_end(args);
}

// 环境回调：核心通过这个函数向我们（前端）询问环境信息，或者请求更改设置
// 比如：核心问前端“你支持什么颜色格式？”，或者“游戏的存档目录在哪里？”
bool core_environment_callback(unsigned cmd, void *data) {
    switch(cmd) {
        case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT: {
            // 核心告诉我们需要改变颜色像素格式
            const auto *fmt = (const enum retro_pixel_format *)data;
            pixel_format = *fmt;
            return true;
        }
        case RETRO_ENVIRONMENT_GET_LOG_INTERFACE: {
            // 核心向前端要一个写日志的方法
            auto *cb = (struct retro_log_callback *)data;
            cb->log = core_log_callback;
            return true;
        }
        case RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY:
        case RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY: {
            // 核心询问系统 BIOS 文件（比如 neogeo.zip）和存档放在哪个目录
            // 这里我们为了简单，告诉它就在当前目录 (".")
            const char **dir = (const char**)data;
            *dir = "."; 
            return true;
        }
        default:
            return false;
    }
}

// 视频回调 (最重要)：核心每渲染完一帧画面，就会调用这个函数把画面交给我们
// data 参数就是存放着这一帧画面所有像素点颜色的内存块 (RGB 数据)
void core_video_refresh_callback(const void *data, unsigned width, unsigned height, size_t pitch) {
    if (!data) return;

    // 如果画面的宽高发生了变化，我们需要重新在 Mac 上创建一个新的纹理画布
    if (width != video_width || height != video_height || pitch != video_pitch) {
        if (texture) {
            SDL_DestroyTexture(texture);
        }
        
        // 把核心的颜色格式映射为 SDL2 能理解的格式
        Uint32 sdl_format = SDL_PIXELFORMAT_RGB555;
        if (pixel_format == RETRO_PIXEL_FORMAT_XRGB8888) {
            sdl_format = SDL_PIXELFORMAT_ARGB8888;
        } else if (pixel_format == RETRO_PIXEL_FORMAT_RGB565) {
            sdl_format = SDL_PIXELFORMAT_RGB565;
        }

        // 创建纹理画布
        texture = SDL_CreateTexture(renderer, sdl_format, SDL_TEXTUREACCESS_STREAMING, width, height);
        video_width = width;
        video_height = height;
        video_pitch = pitch;
    }

    // 利用 SDL2 把核心传来的像素数据 (data) 刷到 Mac 窗口上
    SDL_UpdateTexture(texture, nullptr, data, pitch);
    SDL_RenderClear(renderer);
    SDL_RenderCopy(renderer, texture, nullptr, nullptr);
    SDL_RenderPresent(renderer);
}

// 音频回调：核心生成了声音波形样本时，通过这个交给我们播放
void core_audio_sample_callback(int16_t left, int16_t right) {
    int16_t buf[2] = {left, right};
    SDL_QueueAudio(audio_dev, buf, sizeof(buf));
}

// 音频回调 (批量版)：一次性塞入一大段声音波形，提升效率
size_t core_audio_sample_batch_callback(const int16_t *data, size_t frames) {
    SDL_QueueAudio(audio_dev, data, frames * sizeof(int16_t) * 2);
    return frames;
}

// 输入轮询回调：核心每帧都会调用这个，要求我们更新一下键盘最新状态
void core_input_poll_callback() {
    SDL_Event event;
    // 使用 SDL2 捕获 Mac 系统的所有按键事件
    while (SDL_PollEvent(&event)) {
        if (event.type == SDL_QUIT) {
            exit(0); // 监听用户点击了窗口的红叉
        }
        if (event.type == SDL_KEYDOWN || event.type == SDL_KEYUP) {
            bool down = (event.type == SDL_KEYDOWN); // 判断是按下还是松开
            // 将 Mac 键盘的真实按键映射到我们定义的 input_state 数组里
            switch (event.key.keysym.sym) {
                case SDLK_UP:    input_state[RETRO_DEVICE_ID_JOYPAD_UP] = down; break;
                case SDLK_DOWN:  input_state[RETRO_DEVICE_ID_JOYPAD_DOWN] = down; break;
                case SDLK_LEFT:  input_state[RETRO_DEVICE_ID_JOYPAD_LEFT] = down; break;
                case SDLK_RIGHT: input_state[RETRO_DEVICE_ID_JOYPAD_RIGHT] = down; break;
                case SDLK_a:     input_state[RETRO_DEVICE_ID_JOYPAD_A] = down; break; // A键
                case SDLK_s:     input_state[RETRO_DEVICE_ID_JOYPAD_B] = down; break; // B键
                case SDLK_q:     input_state[RETRO_DEVICE_ID_JOYPAD_X] = down; break; // X键
                case SDLK_w:     input_state[RETRO_DEVICE_ID_JOYPAD_Y] = down; break; // Y键
                case SDLK_SPACE: input_state[RETRO_DEVICE_ID_JOYPAD_SELECT] = down; break; // 投币
                case SDLK_RETURN:input_state[RETRO_DEVICE_ID_JOYPAD_START] = down; break; // 开始
                case SDLK_ESCAPE: exit(0); break;
            }
        }
    }
}

// 输入状态查询回调：核心通过这个函数来问我们：“玩家现在按下了 A 键吗？”
int16_t core_input_state_callback(unsigned port, unsigned device, unsigned index, unsigned id) {
    // port 是玩家几 (0是1P)，device 是设备类型 (手柄)
    if (port == 0 && device == RETRO_DEVICE_JOYPAD && index == 0) {
        return input_state[id]; // 我们把刚才轮询保存的按键状态返回给核心
    }
    return 0;
}

// =========================================================================
// 第四部分：宏定义与主函数 (程序的真正入口)
// =========================================================================

// 这是一个用来从动态链接库 (dylib) 中提取函数地址的便利宏
#define LOAD_SYM(lib, name) \
    core_##name = (decltype(core_##name))dlsym(lib, #name); \
    if (!core_##name) { std::cerr << "Failed to load symbol: " << #name << "\n"; exit(1); }

int main(int argc, char* argv[]) {
    std::string core_path;
    std::string rom_path;

    // 1. 决定资源路径：
    // 如果是通过终端传了参数，就用终端的参数。
    // 如果是双击 Mac .app 打开，就去 .app 内部的 Resources 文件夹里找核心和游戏。
    if (argc >= 3) {
        core_path = argv[1];
        rom_path = argv[2];
    } else {
        if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO) < 0) {
            std::cerr << "SDL_Init failed: " << SDL_GetError() << "\n";
            return 1;
        }
        char* base_path = SDL_GetBasePath(); // 获取 .app/Contents/Resources/ 路径
        if (base_path) {
            core_path = std::string(base_path) + "fbneo_libretro.dylib";
            rom_path = std::string(base_path) + "kof97.zip";
            SDL_free(base_path);
        } else {
            std::cerr << "Usage: " << argv[0] << " <core.dylib> <rom.zip>\n";
            return 1;
        }
    }

    // 2. 加载“瞎眼又聋耳的天才演员” (模拟器核心 dylib)
    void* lib = dlopen(core_path.c_str(), RTLD_LAZY);
    if (!lib) {
        std::cerr << "Failed to load core: " << dlerror() << " at path: " << core_path << "\n";
        return 1;
    }

    // 3. 把核心里面的大脑神经（函数）一根根接到我们定义的指针上
    LOAD_SYM(lib, retro_init);
    LOAD_SYM(lib, retro_deinit);
    LOAD_SYM(lib, retro_api_version);
    LOAD_SYM(lib, retro_get_system_info);
    LOAD_SYM(lib, retro_get_system_av_info);
    LOAD_SYM(lib, retro_set_environment);
    LOAD_SYM(lib, retro_set_video_refresh);
    LOAD_SYM(lib, retro_set_audio_sample);
    LOAD_SYM(lib, retro_set_audio_sample_batch);
    LOAD_SYM(lib, retro_set_input_poll);
    LOAD_SYM(lib, retro_set_input_state);
    LOAD_SYM(lib, retro_load_game);
    LOAD_SYM(lib, retro_unload_game);
    LOAD_SYM(lib, retro_run);

    // 4. 正式签合同（注册各种回调函数，让核心在需要的时候调用前端）
    core_retro_set_environment(core_environment_callback);
    core_retro_init(); // 初始化核心
    core_retro_set_video_refresh(core_video_refresh_callback);
    core_retro_set_audio_sample(core_audio_sample_callback);
    core_retro_set_audio_sample_batch(core_audio_sample_batch_callback);
    core_retro_set_input_poll(core_input_poll_callback);
    core_retro_set_input_state(core_input_state_callback);

    // 5. 初始化“舞台经理” (SDL2库)，准备搭台子
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO) < 0) {
        std::cerr << "SDL_Init failed: " << SDL_GetError() << "\n";
        return 1;
    }

    // 6. 把拳王97的 ROM 卡带文件读到内存里，准备喂给核心
    FILE* file = fopen(rom_path.c_str(), "rb");
    if (!file) {
        std::cerr << "Failed to open ROM file: " << rom_path << "\n";
        return 1;
    }
    fseek(file, 0, SEEK_END);
    size_t size = ftell(file);
    fseek(file, 0, SEEK_SET);
    void* data = malloc(size);
    fread(data, 1, size, file);
    fclose(file);

    // 把卡带塞给核心，让它加载游戏
    retro_game_info game_info = {0};
    game_info.path = rom_path.c_str();
    game_info.data = data;
    game_info.size = size;
    if (!core_retro_load_game(&game_info)) {
        std::cerr << "Failed to load game!\n";
        return 1;
    }
    free(data);

    // 7. 问核心：“你这个游戏需要多大的舞台？多高的帧率？”
    retro_system_av_info av_info;
    core_retro_get_system_av_info(&av_info);

    // 8. 根据核心的需求，用 SDL2 在 Mac 上创建一个合适大小的窗口和声卡设备
    window = SDL_CreateWindow("KOF97 Emulator (Libretro Frontend)", 
        SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, 
        av_info.geometry.base_width * 2, av_info.geometry.base_height * 2, // 窗口放大两倍显示
        SDL_WINDOW_SHOWN);
    
    renderer = SDL_CreateRenderer(window, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);

    SDL_AudioSpec audio_spec = {0};
    audio_spec.freq = av_info.timing.sample_rate;
    audio_spec.format = AUDIO_S16SYS;
    audio_spec.channels = 2;
    audio_spec.samples = 1024;
    audio_dev = SDL_OpenAudioDevice(nullptr, 0, &audio_spec, nullptr, 0);
    SDL_PauseAudioDevice(audio_dev, 0); // 开始播放声音

    // 9. 舞台搭好了，大戏开场！(主循环 Main Loop)
    double frame_time = 1.0 / av_info.timing.fps; // 计算每帧应该耗时多少秒
    Uint64 start_time = SDL_GetPerformanceCounter();

    while (true) {
        // 命令核心：“执行下一帧的逻辑！”
        // 就在这简单的一句代码里，核心内部模拟了老式CPU、生成了声音和画面，
        // 并且自动触发了我们在上面写好的各种回调函数 (Callbacks) 来把声音和画面交给我们。
        core_retro_run(); 

        // 简易的帧率控制 (锁帧)：如果核心跑得太快了，我们就让它睡一小会儿，保证游戏速度正常
        Uint64 end_time = SDL_GetPerformanceCounter();
        double elapsed = (double)(end_time - start_time) / SDL_GetPerformanceFrequency();
        if (elapsed < frame_time) {
            SDL_Delay((Uint32)((frame_time - elapsed) * 1000));
        }
        start_time = SDL_GetPerformanceCounter();
    }

    // =========================================================================
    // 收尾工作 (虽然由于是无限循环，下面的代码通常在按 ESC 直接 exit(0) 时不会被走到，
    // 但作为良好的 C++ 习惯，应该保留释放资源的代码)
    // =========================================================================
    core_retro_unload_game();
    core_retro_deinit();
    dlclose(lib);

    if (texture) SDL_DestroyTexture(texture);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();

    return 0;
}
