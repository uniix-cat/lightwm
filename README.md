# LightWM

[Русская версия](README.ru.md)

Out of the box Wayland desktop environment on **C++20**, a custom **wlroots 0.20 + GLES2** compositor (`lightwm-compositor`) and **Qt 6 Quick (QML)** made because someone wanted Hyprland vibes and somehow ended up writing a whole DE plus compositor instead of installing dotfiles.

Originally everything sat on top of River so nobody had to build a compositor from scratch, then it hit River walls (no native rounded corners, no blur behind windows, awkward fullscreen hacks) so all 5 migration stages are done now and the session runs straight on `lightwm-compositor`.

## Compositor Architecture (All 5 Stages Done)

`lightwm-compositor` now powers the full desktop session (`lightwm-session` -> `lightwm-compositor -s lightwm-init` -> `lightwm-shell`):

1. **Stage 1 (Done)**: `wlroots 0.20` core (`Server`, `OutputPipeline`, `InputController`, `xdg_shell`, `xdg_decoration_v1`, XKB layouts, `Super + LMB/RMB` move and resize).
2. **Stage 2 (Done)**: Dwindle BSP tiling (`LayoutEngine`), workspaces `1..9`, `wlr-layer-shell-v1`, `wlr-output-management-v1`, `wlr-screencopy-v1` and Unix IPC feeding `lightwm-shell` and `lightwm-settings`.
3. **Stage 3 (Done)**: custom GLES2 offscreen-FBO renderer (`ShaderRenderer`) replacing stock `wlr_scene`, smooth SDF rounded corners and borders without corner hacks plus configurable opacity for active windows, inactive windows and terminals.
4. **Stage 4 (Done)**: multi-pass Dual Kawase blur behind transparent windows and terminals (`BlurPipeline`), built-in `liquid_glass` (SDF edge refraction + specular rim highlight) and `frosted` effects plus `inotify` hot-reload for custom `.frag` shaders in `~/.config/lightwm/shaders/`.
5. **Stage 5 (Done)**: `ext-session-lock-v1` (`SessionLock` keeping locked screens isolated), lazy `XWayland` (`XWaylandBridge` with tiling, borders and shaders for X11 apps + override-redirect popups), `libinput` pointer config + `zwp_pointer_gestures_v1`, live 3-finger workspace swipe animations with cubic ease-out, and full session switch away from River.

## What Works Here

- **Compositor & Tiling (`lightwm-compositor`)**:
  - Hyprland-style Dwindle BSP tiling, floating mode (`Super+V`), fullscreen (`Super+F`), directional focus (`Super+H/J/K/L`), mouse move/resize (`Super + LMB/RMB`), workspaces `1..9`.
  - Smooth workspace transitions: 1:1 interactive 3-finger touchpad swipe switching with elastic edge resistance plus cubic-eased slide animation on hotkeys and IPC switches.
  - Window open & close animations along a cubic Bezier curve (defaults to `ease-in`: slow start, fast snap at the end, tweakable duration and presets in settings or `x1,y1,x2,y2` in `config.json`, keeping a GL snapshot of closed windows so the animation never turns into a black box).
  - Real GLES2 shaders: SDF rounded corners/borders, separate opacity sliders for active windows, inactive windows and terminals (`kitty`, `foot`, `alacritty`, `xterm` and friends), Dual Kawase behind-window blur and live hot-reloaded `.frag` presets (`liquid_glass`, `frosted` or user shaders in `~/.config/lightwm/shaders/`).
  - Lazy XWayland support so legacy X11 windows tile, blur and round nicely alongside Wayland apps.
- **Shell (`lightwm-shell`, Qt6 Quick + `LayerShellQt`)**:
  - Top bar with workspaces, active window title, keyboard layout, SNI tray, Wi-Fi (NetworkManager), Bluetooth (BlueZ), volume (PipeWire/Pulse), brightness, battery and clock.
  - Frosted glass Gaussian Blur on panels and overlays (`ThemeSurface` via `zwlr_screencopy_manager_v1` + Qt `MultiEffect`).
  - App launcher (`Super+R`) with filtering and arrow keys.
  - Notification stack, audio/brightness OSD, region/screen screenshots (`grim` + `wl-copy`) and native `ext-session-lock-v1` lockscreen (PAM).
- **Settings App (`lightwm-settings`)**:
  - Pure Qt6 Quick without `QtWidgets`, 6 tabs: `Appearance`, `Qt & GTK`, `Tiling & Gaps`, `Input`, `Displays`, `Shortcuts`.
  - Fractional display scaling via `wlr-output-management-v1`.
  - Live switching for GTK3/GTK4, Qt5/Qt6 (`qt6ct`/`qt5ct`/`kdeglobals`), icon themes, cursor theme/size and `color-scheme` (`ToolkitTheme`).
  - Shortcut recorder, custom shell commands, shader/opacity controls and default terminal picker.

## Built-in Themes

- **Pine (Dark)**: slate gray surfaces with pine green accents.
- **Cream (Light)**: warm cream (`#FFFDD0`) with butter yellow accents (`#FFEC8B`).
- Custom wallpaper images (`fill`, `fit`, `stretch`, `center`) or built-in theme gradient when no image is set.

## Default Keybinds & Gestures

| Shortcut / Gesture | Action |
| --- | --- |
| `3-finger swipe L/R` | Interactive animated workspace switch |
| `Super + Q` | Terminal (pick whichever in settings) |
| `Super + R` | Toggle launcher |
| `Super + C` | Close focused window |
| `Super + V` | Toggle floating |
| `Super + F` | Fullscreen |
| `Super + H / J / K / L` | Focus left / down / up / right |
| `Super + 1..9` | Switch workspace (animated) |
| `Super + Shift + 1..9` | Move window to workspace |
| `Super + LMB / RMB` | Move / resize window |
| `Super + Shift + L` | Lock screen |
| `Print` | Screenshot overlay |

Main shortcuts and custom commands can be changed live in `lightwm-settings` or directly in `~/.config/lightwm/config.json`.

## Moving Parts Inside

- `lightwm-session` / `lightwm-init`: Wayland session entrypoint (`/usr/share/wayland-sessions/lightwm.desktop`).
- `lightwm_core`: config loader/saver (`~/.config/lightwm/config.json`), palettes (`Theme`), GTK/Qt sync (`ToolkitTheme`) and IPC socket paths.
- `lightwm-compositor`: modular `wlroots 0.20` + GLES2 compositor (`OutputPipeline`, `LayerShell`, `SessionLock`, `XWaylandBridge`, `WorkspaceManager`, `InputController`, `ShaderRenderer`, `BlurPipeline`, `ShaderWatcher`).
- `lightwm-shell`: Qt6 Quick + `LayerShellQt` desktop shell.
- `lightwm-settings`: Qt6 Quick settings app.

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
  wlroots-devel pixman-devel mesa-libGLES-devel mesa-libEGL-devel libxcb-devel \
  qt6-qtbase-devel qt6-qtbase-private-devel qt6-qtdeclarative-devel qt6-qtwayland-devel \
  layer-shell-qt-devel wayland-devel wayland-protocols-devel libxkbcommon-devel \
  pulseaudio-libs-devel pam-devel libinput-devel xorg-x11-server-Xwayland grim wl-clipboard
```

#### Arch Linux
```bash
# Build package directly:
cd packaging && makepkg -si

# Or pull deps manually:
sudo pacman -S --needed cmake ninja wlroots0.20 qt6-base qt6-declarative qt6-wayland \
  layer-shell-qt wayland wayland-protocols pixman mesa libxcb libxkbcommon \
  libpulse pam libinput xorg-xwayland grim wl-clipboard
```

#### Void Linux
```bash
sudo xbps-install -S cmake ninja pkg-config qt6-base-devel qt6-declarative-devel \
  qt6-wayland-devel layer-shell-qt-devel wayland-devel wayland-protocols wlroots-devel \
  pixman-devel MesaLib-devel libxcb-devel libxkbcommon-devel pulseaudio-devel pam-devel \
  libinput-devel xorg-server-xwayland grim wl-clipboard
```

### Build & Install

```bash
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr
cmake --build build
sudo cmake --install build
```

### Test Nested in a Window

```bash
WLR_BACKENDS=wayland ./build/src/compositor/lightwm-compositor -s "./build/src/shell/lightwm-shell"
```

## License

GNU General Public License v3.0 ([LICENSE](LICENSE)).
