# LightWM

[English](README.md)

LightWM это мое Wayland-окружение рабочего стола "из коробки" на **C++20** и **Qt 6 Quick (QML)**.

Я раньше сидел на Hyprland, а когда собирал это окружение, выбрал **River (0.5+)** как основу, чтобы не писать композитор с нуля. В итоге уперся в ограничения самого River: нативных скругленных углов окон нет (пришлось городить костыль с подстановкой обоев), блюра под прозрачными окнами нет, да и с фуллскрином/декорациями вылезали странные баги. Поэтому сейчас параллельно со стабильной сессией на River я поэтапно пилю свой модульный композитор `lightwm-compositor` на **wlroots 0.20** и кастомных GLES2-шейдерах.

## Текущий статус переезда на свой композитор

Обычная сессия пока запускается через `river` + `lightwm-wm`, но `lightwm-compositor` уже работает отдельно (и в окне через `WLR_BACKENDS=wayland`, и сам по себе). Сейчас готово 3 этапа из 5:

1. **Этап 1 (Готово)**: минимальный каркас на `wlroots 0.20` (`Server`, `OutputPipeline`, `InputController`, `xdg_shell`, `xdg_decoration_v1`, XKB-раскладки, перемещение и ресайз через `Super + ЛКМ/ПКМ`).
2. **Этап 2 (Готово)**: Dwindle BSP тайлинг (`LayoutEngine`), воркспейсы `1..9`, `wlr-layer-shell-v1`, `wlr-output-management-v1`, `wlr-screencopy-v1` и Unix IPC, совместимый с `lightwm-shell` и `lightwm-settings`.
3. **Этап 3 (Готово)**: свой рендер на GLES2 через offscreen FBO (`ShaderRenderer`) вместо стандартного `wlr_scene`, сглаженные SDF-скругления окон и рамок, а также настройка прозрачности для активного окна, неактивных окон и терминалов.
4. **Этап 4 (В планах)**: многопроходный Kawase blur под окнами и загрузка кастомных `.frag` шейдеров с hot-reload (например, эффект "жидкого стекла").
5. **Этап 5 (В планах)**: `ext-session-lock-v1`, XWayland, жесты тачпада и полный перевод `lightwm-session` с River на `lightwm-compositor`.

## Что уже реализовано

- **Оконный менеджер и тайлинг**:
  - Dwindle BSP тайлинг в стиле Hyprland, floating-режим (`Super+V`), fullscreen (`Super+F`), фокус по направлениям (`Super+H/J/K/L`), таскание/ресайз мышью (`Super + ЛКМ/ПКМ`), воркспейсы `1..9`.
  - Скругление углов окон (`cornerRadius`): в текущей сессии на River через оверлеи `CornerDecorations` с сэмплированием обоев, а в `lightwm-compositor` по-честному через GLES2 SDF-шейдеры.
  - Прозрачность окон в `lightwm-compositor`: раздельные ползунки для активного окна, неактивных окон и терминалов (`kitty`, `foot`, `alacritty` и др.).
- **Шелл (`lightwm-shell`, Qt6 Quick + `LayerShellQt`)**:
  - Верхняя панель с воркспейсами, заголовком активного окна, раскладкой клавиатуры, SNI-треем, Wi-Fi (NetworkManager), Bluetooth (BlueZ), громкостью (PipeWire/Pulse), яркостью, батареей и часами.
  - Матовое стекло (Gaussian Blur) на панелях и попапах (`ThemeSurface` поверх `zwlr_screencopy_manager_v1` и Qt `MultiEffect`).
  - Лаунчер приложений (`Super+R`) с поиском и навигацией стрелками.
  - Стек уведомлений, OSD громкости и яркости, скриншоты области и экрана (`grim` + `wl-copy`), нативный локскрин на `ext-session-lock-v1` + PAM.
- **Настройки (`lightwm-settings`)**:
  - Чистый Qt6 Quick без `QtWidgets`, 6 вкладок: `Appearance`, `Qt & GTK`, `Tiling & Gaps`, `Input`, `Displays`, `Shortcuts`.
  - Дробный скейлинг мониторов через `wlr-output-management-v1`.
  - Переключение тем GTK3/GTK4, Qt5/Qt6 (`qt6ct`/`qt5ct`/`kdeglobals`), иконок, курсора и `color-scheme` прямо из настроек (`ToolkitTheme`).
  - Редактор хоткеев с записью комбинаций, добавлением своих команд и выбором терминала по умолчанию.

## Встроенные темы и обои

- **Pine (Темная)**: серо-графитовые поверхности с хвойно-зелеными акцентами.
- **Cream (Светлая)**: теплый кремовый фон (`#FFFDD0`) с мягким желтым акцентом (`#FFEC8B`).
- Поддержка любых картинок на рабочий стол (`fill`, `fit`, `stretch`, `center`), либо встроенный градиент темы.

## Горячие клавиши по умолчанию

| Комбинация | Действие |
| --- | --- |
| `Super + Q` | Открыть терминал (выбирается в настройках) |
| `Super + R` | Открыть / закрыть лаунчер |
| `Super + C` | Закрыть активное окно |
| `Super + V` | Переключить floating-режим |
| `Super + F` | Развернуть на весь экран (fullscreen) |
| `Super + H / J / K / L` | Фокус влево / вниз / вверх / вправо |
| `Super + 1..9` | Переключить воркспейс |
| `Super + Shift + 1..9` | Перенести окно на воркспейс |
| `Super + ЛКМ / ПКМ` | Переместить / изменить размер окна |
| `Super + Shift + L` | Заблокировать экран |
| `Print` | Сделать скриншот |

Все основные хоткеи и кастомные команды можно поменять в `lightwm-settings` или вручную в `~/.config/lightwm/config.json`.

## Архитектура

- `lightwm-session` / `lightwm-init`: точка входа Wayland-сессии (`/usr/share/wayland-sessions/lightwm.desktop`).
- `lightwm_core`: чтение/сохранение `~/.config/lightwm/config.json`, палитры (`Theme`), применение тем GTK/Qt (`ToolkitTheme`) и описание IPC-сокета.
- `lightwm-wm`: клиент `river-window-management-v1` на C++20 для текущей сессии на River.
- `lightwm-compositor`: собственный модульный композитор на `wlroots 0.20` и GLES2 (`OutputPipeline`, `LayerShell`, `WorkspaceManager`, `InputController`, `ShaderRenderer` + `shaders/*.vert|*.frag`).
- `lightwm-shell`: единый Qt6 Quick + `LayerShellQt` шелл.
- `lightwm-settings`: приложение настроек на Qt6 Quick.

## Установка и сборка

### Fedora (COPR)

```bash
sudo dnf copr enable uncat/lightwm
sudo dnf install lightwm
```

### Зависимости для сборки

#### Fedora
```bash
sudo dnf install cmake ninja-build gcc-c++ pkgconf-pkg-config \
  wlroots-devel pixman-devel mesa-libGLES-devel mesa-libEGL-devel \
  qt6-qtbase-devel qt6-qtbase-private-devel qt6-qtdeclarative-devel qt6-qtwayland-devel \
  layer-shell-qt-devel wayland-devel wayland-protocols-devel libxkbcommon-devel \
  pulseaudio-libs-devel pam-devel libinput-devel systemd-devel grim wl-clipboard
# Плюс river >= 0.5.0 и river-protocols-devel для текущей сессии на River
```

#### Arch Linux
```bash
# Собрать и поставить пакет:
cd packaging && makepkg -si

# Либо зависимости вручную:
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

### Сборка и установка

```bash
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr
cmake --build build
sudo cmake --install build
```

### Как пощупать `lightwm-compositor` в окне

Новый композитор можно запустить вложенно прямо внутри текущей Wayland-сессии:

```bash
WLR_BACKENDS=wayland ./build/src/compositor/lightwm-compositor -s "./build/src/shell/lightwm-shell"
```

## Лицензия

GNU General Public License v3.0 ([LICENSE](LICENSE)).
