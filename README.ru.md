# LightWM

[English](README.md)

Wayland-окружение рабочего стола "из коробки" на **C++20**, собственном композиторе **wlroots 0.20 + GLES2** (`lightwm-compositor`) и **Qt 6 Quick (QML)** которое началось с желания получить вайб Hyprland без возни с дотфайлами а в итоге выросло в полноценный DE со своим композитором.

Изначально всё сидело поверх River чтобы не писать композитор с нуля но довольно быстро уперлось в ограничения (скруглений нет, блюра за окнами нет, странные приколы с фуллскрином). Все 5 этапов переезда теперь закрыты и обычная сессия полностью переехала на `lightwm-compositor` без River.

## Архитектура композитора (все 5 этапов готовы)

`lightwm-compositor` теперь тащит всю сессию (`lightwm-session` -> `lightwm-compositor -s lightwm-init` -> `lightwm-shell`):

1. **Этап 1 (Готово)**: каркас на `wlroots 0.20` (`Server`, `OutputPipeline`, `InputController`, `xdg_shell`, `xdg_decoration_v1`, XKB-раскладки, перетаскивание и ресайз через `Super + ЛКМ/ПКМ`).
2. **Этап 2 (Готово)**: Dwindle BSP тайлинг (`LayoutEngine`), воркспейсы `1..9`, `wlr-layer-shell-v1`, `wlr-output-management-v1`, `wlr-screencopy-v1` и Unix IPC для `lightwm-shell` и `lightwm-settings`.
3. **Этап 3 (Готово)**: свой рендер на GLES2 через offscreen FBO (`ShaderRenderer`) вместо стандартного `wlr_scene`, нормальные сглаженные SDF-скругления окон и рамок без костыльных накладок плюс настройка прозрачности для активного окна, неактивных окон и терминалов.
4. **Этап 4 (Готово)**: многопроходный Dual Kawase blur под прозрачными окнами и терминалами (`BlurPipeline`), встроенные эффекты `liquid_glass` (рефракция краев по SDF + блик) и `frosted` а еще авто-перезагрузка своих `.frag` шейдеров через `inotify` из `~/.config/lightwm/shaders/`.
5. **Этап 5 (Готово)**: нативный `ext-session-lock-v1` (`SessionLock` с полной изоляцией экрана на блокировке), ленивый `XWayland` (`XWaylandBridge` с тайлингом, рамками и шейдерами для X11 окон), настройки `libinput` и проброс `zwp_pointer_gestures_v1`, плавные свайпы рабочих столов 3 пальцами с анимацией слайда, и полный перевод сессии и пакетов с River на `lightwm-compositor`.

## Что уже есть

- **Композитор и тайлинг (`lightwm-compositor`)**:
  - Dwindle BSP тайлинг как в Hyprland, floating-режим (`Super+V`), fullscreen (`Super+F`), фокус по сторонам (`Super+H/J/K/L`), таскание/ресайз мышью (`Super + ЛКМ/ПКМ`), воркспейсы `1..9`.
  - Плавные анимации воркспейсов: интерактивный свайп 3 пальцами 1:1 за движением пальцев с упругим отбоем по краям плюс мягкий cubic-слайд при переключении с клавиатуры или панели.
  - Анимации открытия и закрытия окон по кривой Безье (по умолчанию `ease-in`: сначала медленно под конец быстро, длительность и пресеты крутятся в настройках или руками через `x1,y1,x2,y2` в `config.json`, при закрытии композитор держит GL-снимок окна чтобы оно не схлопывалось в пустоту).
  - Свои GLES2-шейдеры: честные SDF-скругления и рамки, отдельные ползунки прозрачности для активного окна, неактивных окон и терминалов (`kitty`, `foot`, `alacritty`, `xterm` и так далее), Dual Kawase блюр за окнами и кастомные `.frag` эффекты с hot-reload (`liquid_glass`, `frosted` или свои файлы в `~/.config/lightwm/shaders/`).
  - Ленивый XWayland для запуска старых X11 программ с теми же рамками, тайлингом и эффектами.
- **Шелл (`lightwm-shell`, Qt6 Quick + `LayerShellQt`)**:
  - Верхняя панель: воркспейсы, заголовок активного окна, текущая раскладка, SNI-трей, Wi-Fi (NetworkManager), Bluetooth (BlueZ), звук (PipeWire/Pulse), яркость, батарея и часы.
  - Матовое стекло (Gaussian Blur) на панелях и оверлеях (`ThemeSurface` через `zwlr_screencopy_manager_v1` + Qt `MultiEffect`).
  - Лаунчер приложений (`Super+R`) с поиском и навигацией стрелками.
  - Уведомления, OSD громкости и яркости, скриншоты области/экрана (`grim` + `wl-copy`), нативный локскрин на `ext-session-lock-v1` + PAM.
- **Настройки (`lightwm-settings`)**:
  - Чистый Qt6 Quick без `QtWidgets`, 6 вкладок: `Appearance`, `Qt & GTK`, `Tiling & Gaps`, `Input`, `Displays`, `Shortcuts`.
  - Дробное масштабирование экранов через `wlr-output-management-v1`.
  - Живое переключение тем GTK3/GTK4, Qt5/Qt6 (`qt6ct`/`qt5ct`/`kdeglobals`), иконок, курсора и `color-scheme` прямо из интерфейса (`ToolkitTheme`).
  - Редактор хоткеев с записью комбинаций, своими командами, настройками шейдеров/прозрачности и выбором терминала по умолчанию.

## Встроенные темы и обои

- **Pine (Темная)**: серо-графитовая палитра с хвойно-зеленым акцентом.
- **Cream (Светлая)**: теплый кремовый фон (`#FFFDD0`) и мягкий желтый акцент (`#FFEC8B`).
- Свои обои (`fill`, `fit`, `stretch`, `center`) либо встроенный градиент темы если картинка не выбрана.

## Горячие клавиши и жесты по умолчанию

| Комбинация / Жест | Что делает |
| --- | --- |
| `Свайп 3 пальцами влево/вправо` | Плавное переключение воркспейса за пальцами |
| `Super + Q` | Открыть терминал (выбирается в настройках) |
| `Super + R` | Лаунчер |
| `Super + C` | Закрыть активное окно |
| `Super + V` | Плавающее окно туда-сюда |
| `Super + F` | Фуллскрин |
| `Super + H / J / K / L` | Фокус влево / вниз / вверх / вправо |
| `Super + 1..9` | Переключить воркспейс (с анимацией) |
| `Super + Shift + 1..9` | Перекинуть окно на воркспейс |
| `Super + ЛКМ / ПКМ` | Таскать / ресайзить окно |
| `Super + Shift + L` | Локскрин |
| `Print` | Скриншот |

Все основные комбинации и кастомные команды крутятся на лету в `lightwm-settings` или руками в `~/.config/lightwm/config.json`.

## Из чего состоит

- `lightwm-session` / `lightwm-init`: запуск Wayland-сессии (`/usr/share/wayland-sessions/lightwm.desktop`).
- `lightwm_core`: конфиг (`~/.config/lightwm/config.json`), палитры (`Theme`), синхронизация тем GTK/Qt (`ToolkitTheme`) и пути IPC-сокета.
- `lightwm-compositor`: модульный композитор на `wlroots 0.20` и GLES2 (`OutputPipeline`, `LayerShell`, `SessionLock`, `XWaylandBridge`, `WorkspaceManager`, `InputController`, `ShaderRenderer`, `BlurPipeline`, `ShaderWatcher`).
- `lightwm-shell`: Qt6 Quick + `LayerShellQt` панель, лаунчер, локскрин и всё остальное.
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
  wlroots-devel pixman-devel mesa-libGLES-devel mesa-libEGL-devel libxcb-devel \
  qt6-qtbase-devel qt6-qtbase-private-devel qt6-qtdeclarative-devel qt6-qtwayland-devel \
  layer-shell-qt-devel wayland-devel wayland-protocols-devel libxkbcommon-devel \
  pulseaudio-libs-devel pam-devel libinput-devel xorg-x11-server-Xwayland grim wl-clipboard
```

#### Arch Linux
```bash
# Собрать и поставить пакет:
cd packaging && makepkg -si

# Либо зависимости руками:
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

### Сборка и установка

```bash
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr
cmake --build build
sudo cmake --install build
```

### Запустить `lightwm-compositor` в окне

Можно потыкать композитор прямо внутри текущей Wayland-сессии ничего не ломая:

```bash
WLR_BACKENDS=wayland ./build/src/compositor/lightwm-compositor -s "./build/src/shell/lightwm-shell"
```

## Лицензия

GNU General Public License v3.0 ([LICENSE](LICENSE)).
