# Space Engine Studio

Cross-platform C++20 / Qt 6 3D & 2D/2.5D Animation Studio with a pure C ABI core library (`space_engine_core`), native Deep Black desktop UI, Project Hub, deterministic HTML5/Canvas Web Animation Studio (`SpaceAnim` SDK v2.1), 48 kHz audio/lip-sync pipeline, headless CLI, and local Model Context Protocol (MCP) server.

## Architecture

- **`Engine/` & `src/` (`space_engine_core`)** — Pure C++20 engine core exported through a stable `extern "C"` ABI (`Engine/API/SpaceEngineCAPI.h`):
  - 3D scene graph (`Workspace`, `Baseplate`, `Lighting`, `ReplicatedStorage`, `Players`, UUIDs), physics simulation, PCF 5x5 shadow mapping + ACES tone mapping.
  - Strictly validated JSON project & template manager (`ProjectManager`).
  - 48 kHz stereo audio mixing, speech clarity chain, RMS verification, spectral WAV lip-sync, subtitle timing, and voice-priority breath ducking (`AudioPipeline`).
- **Native Qt 6 Widgets Frontend (`SpaceEngine`)** — Deep Black (`#050505` / `#0B0B0B`) HiDPI-ready desktop studio with Project Hub (3D Scene PC, 3D Mobile, 2D Game, 2D/2.5D Video & Simulation, Scene Showcase, 2D/2.5D Web Animation Studio), Explorer, Properties, embedded WebView2/WebViewport, Asset Library browser, and optional Dear ImGui debug overlay.
- **Headless CLI (`space_engine_cli`)** — Project scaffolding, voiced audio & lip-sync builds, deterministic frame QA capture with labeled 3x2 contact sheets, and multi-worker 60 FPS H.264/AAC MP4 export.
- **`assets/web_studio/sdk/space_anim.js` (`SpaceAnim` SDK v2.1)** — Deterministic 2D/2.5D animation runtime:
  - `CharacterRig` v2 with 2-Pass Rigid Tapered Limbs, analytical 2-bone IK, 6 stylized hand poses, 2-handed `WeaponMount` IK, strict `bodyPart` bone anchors, semantic acting API (`lookAt`, `pointAt`, `holdProp`, `setPosture`, `setTimeline`), and contextual `sceneMood`.
  - `DirectorCamera` (`wide`, `closeUp`, `twoShot`, `trackProjectile`, `setDirectorPlan`, damped `punch`).
  - `StageMap` parallax environments (outdoor + 5 architectural interiors/streets), `WORLD_SCALE` physical scale table, and multi-stage deterministic `VFX` (`explosion`, `projectile`, `smokePlume`).
  - Reusable `.model.json` Asset Library (`SpaceAnim.loadModel` / `listModels`).
- **`mcp_server/`** — Local JSON-RPC 2.0 MCP server (`stdio` and optional HTTP) linked directly to `space_engine_core`.

## Prerequisites

- **C++20 compiler** (MSVC 2022 / Clang / GCC) and **CMake >= 3.22**
- **Qt 6** (`Core`, `Gui`, `Widgets`, `Network`, `OpenGL`, `OpenGLWidgets`, `Svg`)
- **Python 3.10+** with `playwright`, `pillow`, `imageio-ffmpeg` (or system `ffmpeg`), and optional `edge-tts` / local Piper / Silero / F5-TTS models for Web Animation Studio audio & MP4 export.

## Build

```powershell
cmake -S . -B build-qt -DCMAKE_BUILD_TYPE=Release
cmake --build build-qt --config Release --parallel
```

Outputs in `build-qt/`:
- `SpaceEngine.exe` — Desktop Studio UI
- `space_engine_cli.exe` — Headless CLI
- `space_engine_core.dll` — Core C ABI shared library

## CLI Quick Start

```powershell
# Create a 60 FPS Web Animation Studio project
.\build-qt\space_engine_cli.exe create-web MyScene demo_projects --width 1920 --height 1080 --fps 60

# Synthesize dialogue, SFX, lip-sync & 48 kHz master mix
.\build-qt\space_engine_cli.exe build-audio demo_projects\MyScene --fps 60 --provider auto

# Run deterministic QA audit & labeled 3x2 contact sheets
.\build-qt\space_engine_cli.exe qa-capture demo_projects\MyScene --step 5 --contact-sheet

# Export 1920x1080 60 FPS H.264/AAC MP4
.\build-qt\space_engine_cli.exe export-mp4 demo_projects\MyScene demo_projects\MyScene\output.mp4 --width 1920 --height 1080 --fps 60 --workers 0
```

## License

MIT License — see [LICENSE](LICENSE).
