# LightWM

[Русская версия](README.ru.md)

Out of the box Wayland desktop environment on **C++20** and **Qt 6 Quick (QML)** made by someone who misses Hyprland vibes but somehow ended up building a whole DE instead of just installing dotfiles.

Originally the whole thing was glued onto **River (0.5+)** so nobody had to write a Wayland compositor from scratch. Turned out River has no native rounded corners (so ugly wallpaper-sampling corner overlays had to be hacked in) no compositor blur behind windows and plenty of weird fullscreen quirks. So while the regular River session is still the default stable thing a modular custom compositor `lightwm-compositor` on **wlroots 0.20** + custom GLES2 shaders is actively being built right next to it.

## Compositor Migration Status

Regular login session still runs `river` + `lightwm-wm` for now, though `lightwm-compositor` already boots on its own (or nested inside a window with `WLR_BACKENDS=wayland`) and Stage 4 of 5 is done:

1. **Stage 1 (Done)**: minimal `wlroots 0.20` skeleton (`Server`, `OutputPipeline`, `InputController`, `xdg_shell`, `xdg_decoration_v1`, XKB layouts, `Super + LMB/RMB` move and resize).
2. **Stage 2 (Done)**: Dwindle BSP tiling (`LayoutEngine`), workspaces `1..9`, `wlr-layer-shell-v1`, `wlr-output-management-v1`, `wlr-screencopy-v1` and Unix IPC wired straight into `lightwm-shell` and `lightwm-settings`.
3. **Stage 3 (Done)**: own GLES2 offscreen-FBO renderer (`ShaderRenderer`) replacing stock `wlr_scene`, smooth SDF rounded corners and borders without weird artifacts plus configurable opacity for active windows, inactive windows and terminals.
4. **Stage 4 (Done)**: multi-pass Dual Kawase blur behind transparent windows and terminals (`BlurPipeline`), built-in `liquid_glass` (edge refraction + specular rim highlight) and `frosted` effects plus `inotify` hot-reload for custom `.frag` shaders in `~/.config/lightwm/shaders/`.
5. **Stage 5 (Planned)**: `ext-session-lock-v1`, XWayland, touchpad gestures and flipping `lightwm-session` off River onto `lightwm-compositor` completely.

## What Actually Works Here

- **WM & Tiling**:
  - Hyprland-style Dwindle BSP tiling, floating mode (`Super+V`), fullscreen (`Super+F`), directional focus (`Super+H/J/K/L`), mouse move/resize (`Super + LMB/RMB`), workspaces `1..9`.
  - Rounded window corners (`cornerRadius`): hacked onto River via `CornerDecorations` overlays sampling the wallpaper, and done properly in `lightwm-compositor` through GLES2 SDF shaders.
  - Window opacity & shaders in `lightwm-compositor`: separate sliders for active window, inactive windows and terminals (`kitty`, `foot`, `alacritty` and friends) plus behind-window Dual Kawase blur and live hot-reloaded `.frag` effects (`liquid_glass`, `frosted` or custom shaders in `~/.config/lightwm/shaders/`).
- **Shell (`lightwm-shell`, Qt6 Quick + `LayerShellQt`)**:
  - Top bar with workspaces, active window title, keyboard layout, SNI tray, Wi-Fi (NetworkManager), Bluetooth (BlueZ), volume (PipeWire/Pulse), brightness, battery and clock.
  - Frosted glass Gaussian Blur on panels and overlays (`ThemeSurface` via `zwlr_screencopy_manager_v1` + Qt `MultiEffect`).
  - App launcher (`Super+R`) with filtering and arrow keys.
  - Notification stack, audio/brightness OSD, region/screen screenshots (`grim` + `wl-copy`) and native `ext-session-lock-v1` lockscreen (PAM).
- **Settings App (`lightwm-settings`)**:
  - Pure Qt6 Quick without `QtWidgets`, 6 tabs: `Appearance`, `Qt & GTK`, `Tiling & Gaps`, `Input`, `Displays`, `Shortcuts`.
  - Fractional display scaling via `wlr-output-management-v1`.
  - Live switching for GTK3/GTK4, Qt5/Qt6 (`qt6ct`/`qt5ct`/`kdeglobals`), icon themes, cursor theme/size and `color-scheme` (`ToolkitTheme`).
  - Shortcut recorder, custom shell commands and default terminal picker.

## Built-in Themes

- **Pine (Dark)**: slate gray surfaces with pine green accents.
- **Cream (Light)**: warm cream (`#FFFDD0`) with butter yellow accents (`#FFEC8B`).
- Custom wallpaper images (`fill`, `fit`, `stretch`, `center`) or built-in theme gradient when no image is set.

## Default Keybinds

| Shortcut | Action |
| --- | --- |
| `Super + Q` | Terminal (pick whichever in settings) |
| `Super + R` | Toggle launcher |
| `Super + C` | Close focused window |
| `Super + V` | Toggle floating |
| `Super + F` | Fullscreen |
| `Super + H / J / K / L` | Focus left / down / up / right |
| `Super + 1..9` | Switch workspace |
| `Super + Shift + 1..9` | Move window to workspace |
| `Super + LMB / RMB` | Move / resize window |
| `Super + Shift + L` | Lock screen |
| `Print` | Screenshot overlay |

Main shortcuts and custom commands can be changed live in `lightwm-settings` or directly in `~/.config/lightwm/config.json`.

## Moving Parts Inside

- `lightwm-session` / `lightwm-init`: Wayland session entrypoint (`/usr/share/wayland-sessions/lightwm.desktop`).
- `lightwm_core`: config loader/saver (`~/.config/lightwm/config.json`), palettes (`Theme`), GTK/Qt sync (`ToolkitTheme`) and IPC socket paths.
- `lightwm-wm`: C++20 `river-window-management-v1` client keeping the River session alive for now.
- `lightwm-compositor`: modular `wlroots 0.20` + GLES2 compositor (`OutputPipeline`, `LayerShell`, `WorkspaceManager`, `InputController`, `ShaderRenderer` + `shaders/*.vert|*.frag`).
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
  wlroots-devel pixman-devel mesa-libGLES-devel mesa-libEGL-devel \
  qt6-qtbase-devel qt6-qtbase-private-devel qt6-qtdeclarative-devel qt6-qtwayland-devel \
  layer-shell-qt-devel wayland-devel wayland-protocols-devel libxkbcommon-devel \
  pulseaudio-libs-devel pam-devel libinput-devel systemd-devel grim wl-clipboard
# Plus river >= 0.5.0 and river-protocols-devel for the current River target
```

#### Arch Linux
```bash
# Build package directly:
cd packaging && makepkg -si

# Or pull deps manually:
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

### Build & Install

```bash
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr
cmake --build build
sudo cmake --install build
```

### Poke `lightwm-compositor` Nested

To test the `wlroots 0.20` compositor safely in a window inside an existing Wayland session:

```bash
WLR_BACKENDS=wayland ./build/src/compositor/lightwm-compositor -s "./build/src/shell/lightwm-shell"
```

## License

GNU General Public License v3.0 ([LICENSE](LICENSE)).
