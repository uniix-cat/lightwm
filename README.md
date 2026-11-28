# LightWM

[Русская версия](README.ru.md)

LightWM is my own "out of the box" Wayland desktop environment written in **C++20** and **Qt 6 Quick (QML)**.

I came from Hyprland and originally built LightWM on top of **River (0.5+)** so I wouldn't have to write a compositor from scratch. Over time I ran into River's limits (no native rounded window corners, no compositor-level blur behind windows, awkward client fullscreen/quirks), so alongside the stable River session I am building my own modular compositor (`lightwm-compositor`) on **wlroots 0.20** and custom GLES2 shaders.

## Current Status

Right now the regular desktop session still launches through `river` + `lightwm-wm`, while `lightwm-compositor` already runs standalone (nested via `WLR_BACKENDS=wayland` or directly) through Stage 3 of the migration:

1. **Stage 1 (Done)**: Minimal `wlroots 0.20` core (`Server`, `OutputPipeline`, `InputController`, `xdg_shell`, `xdg_decoration_v1`, XKB keyboard, `Super + LMB/RMB` move/resize).
2. **Stage 2 (Done)**: Dwindle BSP tiling (`LayoutEngine`), workspaces `1..9`, `wlr-layer-shell-v1`, `wlr-output-management-v1`, `wlr-screencopy-v1`, and Unix IPC compatible with `lightwm-shell` and `lightwm-settings`.
3. **Stage 3 (Done)**: Custom GLES2 offscreen-FBO renderer (`ShaderRenderer`) replacing stock `wlr_scene` rendering, anti-aliased SDF rounded corners and borders, plus configurable active/inactive window and terminal opacity.
4. **Stage 4 (Planned)**: Multi-pass Kawase blur behind windows and hot-reloaded custom `.frag` shaders (liquid glass refraction, etc.).
5. **Stage 5 (Planned)**: `ext-session-lock-v1`, XWayland, touchpad gestures, and switching `lightwm-session` over from River to `lightwm-compositor`.

## What Is Already Here

- **Tiling & Window Management**:
  - Hyprland-style Dwindle BSP tiling, floating mode (`Super+V`), fullscreen (`Super+F`), directional focus (`Super+H/J/K/L`), `Super + LMB/RMB` move/resize, workspaces `1..9`.
  - Smooth rounded window corners (`cornerRadius`): wallpaper-sampled corner overlays on River (`CornerDecorations`), and clean SDF shaders in `lightwm-compositor`.
  - Per-window opacity in `lightwm-compositor`: separate sliders for active window, inactive windows, and terminals.
- **Desktop Shell (`lightwm-shell`, Qt6 Quick + `LayerShellQt`)**:
  - Top bar with workspaces, active window title, keyboard layout indicator, SNI system tray, Wi-Fi (NetworkManager), Bluetooth (BlueZ), audio (PipeWire/Pulse), brightness, battery, and clock.
  - Frosted-glass Gaussian Blur on panels and overlays (`ThemeSurface` via `zwlr_screencopy_manager_v1` + Qt `MultiEffect`).
  - App launcher (`Super+R`) with search filtering and arrow-key navigation.
  - Notification stack, volume/brightness OSD, area/full screenshots (`grim` + `wl-copy`), and native `ext-session-lock-v1` lockscreen (PAM).
- **Live Settings App (`lightwm-settings`)**:
  - Pure Qt6 Quick UI with 6 tabs: `Appearance`, `Qt & GTK`, `Tiling & Gaps`, `Input`, `Displays`, `Shortcuts`.
  - Fractional display scaling via `wlr-output-management-v1`.
  - Live GTK3/GTK4, Qt5/Qt6 (`qt6ct`/`qt5ct`/`kdeglobals`), icon theme, cursor theme/size, and `color-scheme` switcher (`ToolkitTheme`).
  - Interactive shortcut recorder, custom command bindings, and default terminal selector.

## Built-in Themes & Wallpapers

- **Pine (Dark)**: Slate gray surfaces with pine-green accents.
- **Cream (Light)**: Warm cream (`#FFFDD0`) with butter-yellow accents (`#FFEC8B`).
- Custom wallpaper image support (`fill`, `fit`, `stretch`, `center`) with theme gradient fallback.

## Default Shortcuts

| Shortcut | Action |
| --- | --- |
| `Super + Q` | Open terminal (configurable) |
| `Super + R` | Toggle app launcher |
| `Super + C` | Close focused window |
| `Super + V` | Toggle floating mode |
| `Super + F` | Toggle fullscreen |
| `Super + H / J / K / L` | Focus left / down / up / right |
| `Super + 1..9` | Switch workspace |
| `Super + Shift + 1..9` | Move window to workspace |
| `Super + LMB / RMB` | Move / resize window |
| `Super + Shift + L` | Lock screen |
| `Print` | Screenshot overlay |

All main shortcuts (and custom commands) can be edited live in `lightwm-settings` or `~/.config/lightwm/config.json`.

## Architecture

- `lightwm-session` / `lightwm-init`: Wayland session entrypoint (`/usr/share/wayland-sessions/lightwm.desktop`).
- `lightwm_core`: Config store (`~/.config/lightwm/config.json`), palettes (`Theme`), toolkit theme sync (`ToolkitTheme`), and IPC socket definitions.
- `lightwm-wm`: C++20 `river-window-management-v1` WM client for the current River session.
- `lightwm-compositor`: Modular `wlroots 0.20` + GLES2 compositor (`OutputPipeline`, `LayerShell`, `WorkspaceManager`, `InputController`, `ShaderRenderer` + `shaders/*.vert|*.frag`).
- `lightwm-shell`: Unified Qt6 Quick + `LayerShellQt` desktop shell.
- `lightwm-settings`: Pure Qt6 Quick settings app.

## Install / Build

### Fedora (COPR)

```bash
sudo dnf copr enable uncat/lightwm
sudo dnf install lightwm
```

### Build Dependencies

#### Fedora
```bash
sudo dnf install cmake ninja-build gcc-c++ pkgconf-pkg-config \
  wlroots-devel pixman-devel mesa-libGLES-devel mesa-libEGL-devel \
  qt6-qtbase-devel qt6-qtbase-private-devel qt6-qtdeclarative-devel qt6-qtwayland-devel \
  layer-shell-qt-devel wayland-devel wayland-protocols-devel libxkbcommon-devel \
  pulseaudio-libs-devel pam-devel libinput-devel systemd-devel grim wl-clipboard
# Plus river >= 0.5.0 and river-protocols-devel for the current River session target
```

#### Arch Linux
```bash
# Package build:
cd packaging && makepkg -si

# Or dependencies manually:
sudo pacman -S --needed cmake ninja river qt6-base qt6-declarative qt6-wayland \
  layer-shell-qt wayland wayland-protocols wlroots pixman mesa libxkbcommon \
  libpulse pam libinput grim wl-clipboard
```

#### Void Linux
```bash
sudo xbps-install -S cmake ninja pkg-config river qt6-base-devel qt6-declarative-devel \
  qt6-wayland-devel layer-shell-qt-devel wayland-devel wayland-protocols wlroots-devel \
  pixman-devel MesaLib-devel libxkbcommon-devel pulseaudio-devel pam-devel \
  libinput-devel eudev-libudev-devel grim wl-clipboard
```

### Compile & Install

```bash
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr
cmake --build build
sudo cmake --install build
```

### Testing `lightwm-compositor` Nested

You can test the new `wlroots 0.20` compositor safely inside an existing Wayland session:

```bash
WLR_BACKENDS=wayland ./build/src/compositor/lightwm-compositor -s "./build/src/shell/lightwm-shell"
```

## License

GNU General Public License v3.0 ([LICENSE](LICENSE)).
