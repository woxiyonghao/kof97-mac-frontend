# 拳王97 C++ Mac 原生启动器 (Libretro 前端)

这是一个基于 Libretro 和 SDL2 编写的极简 C++ 前端，专门用于在 Mac Apple Silicon 芯片上原生运行街机游戏，如《拳王97》。

## 环境依赖
由于项目使用 CMake 和 SDL2 库构建，请确保你已经安装了它们：
```bash
brew install sdl2 cmake
```

## 编译方法
```bash
mkdir build
cd build
cmake ..
make
```
编译成功后会生成 `kof97_app` 可执行文件。

## 如何运行游戏

你需要自己准备以下文件：
1. **模拟器核心**: 需要一个支持 Neo Geo 的 Libretro Core (如 FinalBurn Neo)。
   - 你可以从 RetroArch 安装，或者下载编译好的 `fbneo_libretro.dylib` 放在本目录下。
2. **游戏 ROM**:
   - `neogeo.zip` (Neo Geo BIOS 文件)
   - `kof97.zip` (拳王97 游戏 ROM)
   - 将它们放在同一目录下。

**运行命令:**
```bash
./build/kof97_app ./fbneo_libretro.dylib ./kof97.zip
```

## 默认键位映射
- **方向**: 键盘上、下、左、右箭头 (Up, Down, Left, Right)
- **A 键 (轻拳)**: 键盘 A
- **B 键 (轻脚)**: 键盘 S
- **C 键 (重拳)**: 键盘 W
- **D 键 (重脚)**: 键盘 Q
- **投币 (Coin)**: 空格键 (Space)
- **开始 (Start)**: 回车键 (Enter/Return)
- **退出**: Esc 键

## 已知局限
当前版本是一个极简的演示版本，未实现高级功能如：存档、金手指、画面滤镜等，主要用于演示如何在 C++ 进程中直接调用街机内核并使用原生 SDL2 渲染。
