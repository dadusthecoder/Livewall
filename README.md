# LiveWall

A lightweight **native C++ live wallpaper** system for Windows.

LiveWall consists of two executables:

* **`livewall.exe`** — Command-line controller
* **`livewall_daemon.exe`** — Background wallpaper renderer

No external runtime dependencies—only the Windows SDK included with Visual Studio.

---

## Requirements

* Windows 10/11
* Visual Studio 2019/2022 (Desktop development with C++)
* CMake
* Ninja
* LLVM (`clang-cl`) or MSVC

Build the project:

```bat
build.bat
```

The binaries are generated in:

```text
bin/
├── livewall.exe
└── livewall_daemon.exe
```

---

## Usage

```bat
livewall mode particles
livewall mode aurora
livewall mode matrix
livewall mode gif "file.gif"
livewall mode mp4 "video.mp4"

livewall fps 30
livewall start
livewall stop
livewall status
livewall quit
```

---

## Built-in Modes

* **Particles** — Floating glowing particles
* **Aurora** — Animated northern lights
* **Matrix** — Digital rain effect
* **GIF** — Animated GIF wallpaper
* **MP4** — Looping video wallpaper

---

## Startup

Run LiveWall automatically by adding:

```bat
livewall mode particles
```

to your **Startup** folder or **Task Scheduler**.

---

## Troubleshooting

* Ensure both executables are in the same folder.
* If the wallpaper is black, run as a normal user.
* Lower CPU usage with:

```bat
livewall fps 15
```

---

## IPC

Communication is handled through a Win32 named pipe:

```text
\\.\pipe\LiveWallPipe
```

The CLI sends commands to the daemon, making it easy to control LiveWall from C++, Python, PowerShell, Rust, or any language that supports Win32 named pipes.
