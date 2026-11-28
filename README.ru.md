# LightWM

[English](README.md)

Wayland-окружение рабочего стола "из коробки" на **C++20** и **Qt 6 Quick (QML)** которое началось с желания получить вайб Hyprland без возни с дотфайлами а в итоге выросло в полноценный DE и собственный композитор.

Изначально всё сидело поверх **River (0.5+)** потому что писать композитор с нуля звучало как лишняя головная боль. Оказалось что River сам подкидывает веселья: скругленных углов у окон нет (пришлось городить дикий костыль с оверлеями которые сэмплируют обои под каждым углом), блюра под прозрачными окнами тоже нет плюс странные приколы с фуллскрином и декорациями. Поэтому пока обычная сессия продолжает жить на River рядом с ней потихоньку пишется свой модульный композитор `lightwm-compositor` на **wlroots 0.20** и кастомных GLES2-шейдерах.

## Как там переезд на свой композитор

Обычный вход в систему пока запускает `river` + `lightwm-wm`, но `lightwm-compositor` уже работает сам по себе (и вложенно в окне через `WLR_BACKENDS=wayland`). Из 5 этапов сейчас готовы 4:

1. **Этап 1 (Готово)**: базовый каркас на `wlroots 0.20` (`Server`, `OutputPipeline`, `InputController`, `xdg_shell`, `xdg_decoration_v1`, XKB-раскладки, перетаскивание и ресайз через `Super + ЛКМ/ПКМ`).
2. **Этап 2 (Готово)**: Dwindle BSP тайлинг (`LayoutEngine`), воркспейсы `1..9`, `wlr-layer-shell-v1`, `wlr-output-management-v1`, `wlr-screencopy-v1` и тот же Unix IPC сокет для `lightwm-shell` и `lightwm-settings`.
3. **Этап 3 (Готово)**: свой рендер на GLES2 через offscreen FBO (`ShaderRenderer`) вместо стандартного `wlr_scene`, нормальные сглаженные SDF-скругления окон и рамок без черных дыр по углам плюс настройка прозрачности для активного окна, неактивных окон и терминалов.
4. **Этап 4 (Готово)**: многопроходный Dual Kawase blur под прозрачными окнами и терминалами (`BlurPipeline`), встроенный эффект `liquid_glass` (рефракция краев по SDF + блик) и `frosted` а еще авто-перезагрузка своих `.frag` шейдеров через `inotify` из `~/.config/lightwm/shaders/`.
5. **Этап 5 (В планах)**: `ext-session-lock-v1`, XWayland, жесты тачпада и полный перевод `lightwm-session` с River на `lightwm-compositor`.

## Что уже есть

- **Оконный менеджер и тайлинг**:
  - Dwindle BSP тайлинг как в Hyprland, floating-режим (`Super+V`), fullscreen (`Super+F`), фокус по сторонам (`Super+H/J/K/L`), таскание/ресайз мышью (`Super + ЛКМ/ПКМ`), воркспейсы `1..9`.
  - Скругление углов (`cornerRadius`): на текущей сессии под River через накладки `CornerDecorations` с подстановкой обоев, а в новом `lightwm-compositor` честно и красиво через GLES2 SDF-шейдеры.
  - Прозрачность окон и шейдеры в `lightwm-compositor`: отдельные ползунки для активного окна, неактивных окон и терминалов (`kitty`, `foot`, `alacritty` и так далее) плюс Dual Kawase блюр за окнами и кастомные `.frag` эффекты с hot-reload (`liquid_glass`, `frosted` или свои файлы в `~/.config/lightwm/shaders/`).
- **Шелл (`lightwm-shell`, Qt6 Quick + `LayerShellQt`)**:
  - Верхняя панель: воркспейсы, заголовок активного окна, текущая раскладка, SNI-трей, Wi-Fi (NetworkManager), Bluetooth (BlueZ), звук (PipeWire/Pulse), яркость, батарея и часы.
  - Матовое стекло (Gaussian Blur) на панелях и оверлеях (`ThemeSurface` через `zwlr_screencopy_manager_v1` + Qt `MultiEffect`).
  - Лаунчер приложений (`Super+R`) с поиском и навигацией стрелками.
  - Уведомления, OSD громкости и яркости, скриншоты области/экрана (`grim` + `wl-copy`), нативный локскрин на `ext-session-lock-v1` + PAM.
- **Настройки (`lightwm-settings`)**:
  - Чистый Qt6 Quick без `QtWidgets`, 6 вкладок: `Appearance`, `Qt & GTK`, `Tiling & Gaps`, `Input`, `Displays`, `Shortcuts`.
  - Дробное масштабирование экранов через `wlr-output-management-v1`.
  - Живое переключение тем GTK3/GTK4, Qt5/Qt6 (`qt6ct`/`qt5ct`/`kdeglobals`), иконок, курсора и `color-scheme` прямо из интерфейса (`ToolkitTheme`).
  - Редактор хоткеев с записью комбинаций, своими командами и выбором терминала по умолчанию.

## Встроенные темы и обои

- **Pine (Темная)**: серо-графитовая палитра с хвойно-зеленым акцентом.
- **Cream (Светлая)**: теплый кремовый фон (`#FFFDD0`) и мягкий желтый акцент (`#FFEC8B`).
- Свои обои (`fill`, `fit`, `stretch`, `center`) либо встроенный градиент темы если картинка не выбрана.

## Горячие клавиши по умолчанию

| Комбинация | Что делает |
| --- | --- |
| `Super + Q` | Открыть терминал (выбирается в настройках) |
| `Super + R` | Лаунчер |
| `Super + C` | Закрыть активное окно |
| `Super + V` | Плавающее окно туда-сюда |
| `Super + F` | Фуллскрин |
| `Super + H / J / K / L` | Фокус влево / вниз / вверх / вправо |
| `Super + 1..9` | Переключить воркспейс |
| `Super + Shift + 1..9` | Перекинуть окно на воркспейс |
| `Super + ЛКМ / ПКМ` | Таскать / ресайзить окно |
| `Super + Shift + L` | Локскрин |
| `Print` | Скриншот |

Все основные комбинации и кастомные команды крутятся на лету в `lightwm-settings` или руками в `~/.config/lightwm/config.json`.

## Из чего состоит

- `lightwm-session` / `lightwm-init`: запуск Wayland-сессии (`/usr/share/wayland-sessions/lightwm.desktop`).
- `lightwm_core`: конфиг (`~/.config/lightwm/config.json`), палитры (`Theme`), синхронизация тем GTK/Qt (`ToolkitTheme`) и пути IPC-сокета.
- `lightwm-wm`: клиент `river-window-management-v1` на C++20 для текущей сессии на River.
- `lightwm-compositor`: новый модульный композитор на `wlroots 0.20` и GLES2 (`OutputPipeline`, `LayerShell`, `WorkspaceManager`, `InputController`, `ShaderRenderer` + `shaders/*.vert|*.frag`).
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

# Либо зависимости руками:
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

### Запустить `lightwm-compositor` в окне

Можно потыкать новый композитор прямо внутри текущей Wayland-сессии ничего не ломая:

```bash
WLR_BACKENDS=wayland ./build/src/compositor/lightwm-compositor -s "./build/src/shell/lightwm-shell"
```

## Лицензия

GNU General Public License v3.0 ([LICENSE](LICENSE)).
