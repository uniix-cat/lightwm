# AGENTS.md — Руководство для ИИ-агентов по LightWM

> **ОБЯЗАТЕЛЬНОЕ ПРАВИЛО ДЛЯ ИИ-АГЕНТОВ:**
> При **любом** изменении архитектуры, добавлении новой фичи, изменении IPC/конфига/протоколов, появлении нового костыля или закрытии старого — **обнови этот файл (`AGENTS.md`) в той же задаче** до коммита/пуша. Не оставляй документацию устаревшей.

---

## 1. Что это за проект

**LightWM** — лёгкое Wayland-окружение рабочего стола (DE) "из коробки", построенное поверх композитора **River (0.5+)**, на **C++20** и **Qt 6 Quick (QML)**.

- Репозиторий: `https://github.com/uniix-cat/lightwm`
- Fedora COPR: `uncat/lightwm` (ветки `fedora-45-x86_64`, `fedora-rawhide-x86_64`)
- Лицензия: GPL-3.0-or-later

---

## 2. Архитектура и структура репозитория

> **ВАЖНО ПО КОДОВОЙ БАЗЕ:** проект находится в управляемом переезде от связки `river + lightwm-wm` к собственному модульному композитору `src/compositor/` (`lightwm-compositor` на `wlroots 0.20` + кастомные GLES-шейдеры). Пока переезд не завершён до Этапа 5, текущая рабочая сессия (`src/wm/`) сохраняется нетронутой.
>
> **Правило для новых модулей `src/compositor/`:** строго **1 модуль = 1 ответственность (~150–450 строк на файл)**, никаких монолитов на 2000+ строк. C99-заголовки `wlroots` подключать только через `WlrCompat.hpp`.

Проект разделён на CMake-таргеты и скрипты сессии:

1. **`protocols/` (`lightwm_protocols`, static lib)**
   - Генерирует C-код и клиентские заголовки через `wayland-scanner` из системных XML (`/usr/share/river-protocols/stable/*`, `/usr/share/wayland-protocols/*`) и vendored XML в `protocols/`:
     - `protocols/wlr-output-management-unstable-v1.xml`
     - `protocols/wlr-screencopy-unstable-v1.xml`
     - `protocols/wlr-layer-shell-unstable-v1.xml` (также используется `lightwm-compositor` для `server-header`)
2. **`src/core/` (`lightwm_core`, static lib)**
   - `Config.hpp/.cpp` — структура `ConfigData` (включая `activeWindowOpacity`, `inactiveWindowOpacity`, `terminalOpacity`) и `ShortcutEntry`, чтение/сохранение `~/.config/lightwm/config.json`.
   - `Theme.hpp/.cpp` — палитры (`pine`, `cream`), `QFileSystemWatcher` за `config.json`, свойства темы/обоев/блюра для QML (`Theme`).
   - `ToolkitTheme.hpp/.cpp` — автопоиск и применение тем GTK3/GTK4 (`settings.ini` + `gsettings`), Qt5/Qt6 (`qt6ct.conf`, `qt5ct.conf`, `kdeglobals`), иконок, курсоров и переменных окружения (`QT_QPA_PLATFORMTHEME`, `QT_STYLE_OVERRIDE`, `XCURSOR_THEME`, `XCURSOR_SIZE`) с пробросом в `dbus-update-activation-environment` и `systemctl --user`.
   - `IpcProtocol.hpp` — путь к Unix-сокету `$XDG_RUNTIME_DIR/lightwm-$WAYLAND_DISPLAY.sock`.
3. **`src/wm/` (`lightwm-wm`, executable)**
   - Чистый C++20 Wayland-клиент (event loop на `poll()`: Wayland fd + `libinput` fd + Unix IPC socket fd, без `QApplication`).
   - `WindowManager.hpp/.cpp` — протоколы `river_window_manager_v1` (v6), `river_layer_shell_v1`, `river_xkb_bindings_v1`, `river_xkb_config_v1`, `river_input_management_v1`, `river_libinput_config_v1`, анимации открытия/закрытия окон, move/resize (`Super + LMB/RMB`), динамические XKB-шорткаты, курсор на `river_seat_v1`.
   - `LayoutEngine.hpp/.cpp` — рекурсивный Hyprland-style Dwindle BSP тайлинг.
   - `OutputScaleManager.hpp/.cpp` — управление дробным масштабированием мониторов через `zwlr_output_manager_v1` и передача списка выходов в IPC (`outputs`).
   - `TouchpadGestures.hpp/.cpp` — 3-пальцевые свайпы для переключения воркспейсов напрямую через `libinput` + `udev`.
   - `IpcServer.hpp/.cpp` — асинхронный newline-delimited JSON-сервер поверх `AF_UNIX`.
   - `CornerDecorations.hpp/.cpp` — сглаженные закруглённые углы и рамки окон через `river_decoration_v1` поверх окна с бесшовной подстановкой пикселей обоев/градиента (см. раздел «Костыли»).
4. **`src/shell/` (`lightwm-shell`, executable, Qt6 Quick + `LayerShellQt`)**
   - `WmClient.hpp/.cpp` — IPC-клиент к `lightwm-wm`.
   - `services/`:
     - `AppLauncherService` — парсер `.desktop` файлов и запуск приложений с актуальным `ToolkitTheme::childProcessEnvironment()`.
     - `BackdropBlurService` — захват экрана в память (`wl_shm`) через `zwlr_screencopy_manager_v1` и `BackdropImageProvider` (`image://backdrop/...`) для живого Gaussian blur.
     - `NetworkService` (D-Bus NetworkManager), `BluetoothService` (D-Bus BlueZ), `AudioService` (libpulse), `BatteryService` (`/sys/class/power_supply`), `BrightnessService` (`/sys/class/backlight` + `logind`), `NotificationService` (`org.freedesktop.Notifications`), `TrayService` (`org.kde.StatusNotifierWatcher`), `ScreenshotService` (`grim` + `wl-copy`), `SessionLockIntegration` + `LockscreenService` (`ext-session-lock-v1` + PAM).
   - `qml/`: `Main.qml`, `bar/` (`BarWindow`, `WorkspacesWidget`, `TrayWidget`, `StatusCluster`), `wallpaper/WallpaperWindow.qml`, `launcher/LauncherOverlay.qml`, `popovers/ControlCenterPopover.qml`, `notifications/` (`NotificationStack`, `OsdOverlay`), `screenshot/ScreenshotOverlay.qml`, `lockscreen/LockscreenOverlay.qml`, `components/ThemeSurface.qml` (матовое стекло на базе `QtQuick.Effects.MultiEffect`).
5. **`src/settings/` (`lightwm-settings`, executable, чистый Qt6 Quick)**
   - `SettingsBackend.hpp/.cpp` — чтение/сохранение `ConfigData`, отправка `reload_config` по IPC, получение `outputs` от WM, управление темами Qt/GTK и редактором шорткатов.
   - `qml/SettingsWindow.qml` — 6 вкладок: `Appearance`, `Qt & GTK`, `Tiling & Gaps`, `Input`, `Displays`, `Shortcuts`.
6. **`src/compositor/` (`lightwm-compositor`, целевой композитор на `wlroots 0.20` + GLES)**
   - Разрабатывается поэтапно параллельно с `src/wm/` (проверяется вложенно через `WLR_BACKENDS=wayland ./build/src/compositor/lightwm-compositor`, без поломки живой сессии River).
   - Целевая модульная структура:
     - `WlrCompat.hpp` — C99/C++20 прослойка для заголовков `wlroots` (`class`/`namespace`-гварды, обёртки `wl_listener`).
     - `Server.hpp/.cpp` — жизненный цикл `wl_display`, `wlr_backend`, `wlr_renderer` (GLES2), `wlr_allocator`, регистрация Wayland-протоколов (`xdg_shell`, `wlr_layer_shell_v1`, `wlr_screencopy_manager_v1`, `ext_session_lock_v1`, позже `wlr_xwayland`) и `IpcServer` на `wl_event_loop`.
     - `OutputPipeline.hpp/.cpp` — мониторы (`wlr_output`), дробный scale (`wlr_output_manager_v1`, `wlr_xdg_output_manager_v1`, `wlr_fractional_scale_manager_v1`), фоны, цикл кадра и расчёт `usableBox`.
     - `LayerShell.hpp/.cpp` — `wlr-layer-shell-v1` (4 слоя сцены: `bg`/`bottom`/`top`/`overlay`), расчёт `usableBox` через `wlr_scene_layer_surface_v1_configure`, popup'ы и эксклюзивный фокус клавиатуры (лаунчер/локскрин).
     - `WorkspaceManager.hpp/.cpp` — модель окон (`ToplevelView`: tiled / floating / fullscreen + рамки сцены), воркспейсы `1..9`, фокус, move/resize + переиспользование `LayoutEngine.cpp`.
     - `InputController.hpp/.cpp` — `wlr_seat`, XKB-раскладки и шорткаты из `ConfigData`, курсор (`wlr_xcursor_manager`), `Super+LMB/RMB` move/resize, маршрутизация указателя между слоями, далее `libinput`-настройки и жесты тачпада.
     - `BlurPipeline.hpp/.cpp` — (Этап 4 ГОТОВ) пирамида FBO для многопроходного Dual Kawase blur (`kawase_down.frag` / `kawase_up.frag`) + full-res снимок `snapshot.tex` для исключения FBO feedback loop.
     - `ShaderWatcher.hpp/.cpp` — (Этап 4 ГОТОВ) поиск системных/пользовательских `.frag` эффектов (`~/.config/lightwm/shaders/`, `/usr/share/lightwm/shaders/effects/`) и `inotify`-наблюдение на `wl_event_loop` для живого hot reload.
     - `ShaderRenderer.hpp/.cpp` + `shaders/*.vert|*.frag` (`quad.vert`, `surface.frag`, `border.frag`, `blit.frag`, `effects/{none,liquid_glass,frosted}.frag`) — (Этапы 3–4 ГОТОВЫ) собственный GLES2-пайплайн с offscreen FBO (`sceneTarget.tex`), поддержкой `GL_TEXTURE_2D` + `GL_TEXTURE_EXTERNAL_OES`, SDF-скруглениями окон и рамок, прозрачностью активных/неактивных окон и терминалов, Kawase-блюром за полупрозрачными/плавающими окнами и инжекцией `applyWindowEffect(...)` из `.frag` с безопасным откатом при ошибках компиляции GLSL.
7. **`packaging/` и `.copr/`**
   - `lightwm-session`, `lightwm-init`, `.desktop`-файлы, udev-правило для тачпада, `PKGBUILD`, `packaging/lightwm.spec` и `.copr/Makefile` (метод `make_srpm` для COPR).

---

## 3. Что уже сделано

- Сессия Wayland на базе `river` (`lightwm-session` -> `lightwm-init` -> `lightwm-wm` + `lightwm-shell`).
- Dwindle BSP тайлинг, floating mode (`Super+V`), интерактивное перемещение/ресайз (`Super+LMB/RMB`), фокус по направлениям (`Super+H/J/K/L`), анимации окон.
- Закругление углов окон (`cornerRadius` через `CornerDecorations` + `river_decoration_v1`) с сэмплированием активных обоев/градиента по координате угла для тайловых и неперекрывающих floating-окон.
- Полноэкранный режим (`Super+F` и `fullscreen_requested`) с корректными `river_window_v1_inform_fullscreen` / `inform_not_fullscreen` и поднятием окна наверх (`place_top`).
- Дробное масштабирование мониторов (`zwlr_output_manager_v1` + `OutputScaleManager` + `PassThrough` DPI в Qt6 + пресеты/слайдер в `Settings -> Displays`).
- Управление темами **Qt и GTK** (`colorScheme`, `gtkTheme`, `qtPlatformTheme`, `qtStyle`, `iconTheme`, `cursorTheme`, `cursorSize`) с живым применением через `gsettings`, INI-файлы (`gtk-3.0`, `gtk-4.0`, `qt6ct`, `qt5ct`, `kdeglobals`, `~/.icons/default/index.theme`), `river_seat_v1_set_xcursor_theme` и обновлением окружения запускаемых приложений.
- Редактор шорткатов с живой записью комбинаций, добавлением кастомных команд и перебиндиванием без перезапуска сессии; выбор терминала по умолчанию.
- Frosted-glass **Gaussian Blur** в `lightwm-shell` (`ThemeSurface.qml` на `MultiEffect` + `ShaderEffectSource`, живой захват экрана через `BackdropBlurService`, настройки радиуса и прозрачности в `Appearance`).
- Навигация стрелками (`↑`/`↓` + `Enter`) и фильтрация в `LauncherOverlay.qml`.
- Панель задач, воркспейсы, SNI-трей, Wi-Fi/BT/звук/яркость/батарея, уведомления, OSD, скриншоты области/экрана, нативный `ext-session-lock-v1` lockscreen.
- Сборка под Fedora COPR (`packaging/lightwm.spec` + `.copr/Makefile`).
- **Этап 1 `lightwm-compositor` (`src/compositor/`)**: модульный каркас на `wlroots 0.20` (`WlrCompat.hpp`, `Server`, `OutputPipeline`, `InputController`, `xdg_shell` + `xdg_decoration_v1`), протестирован вложенно (`WLR_BACKENDS=wayland`) с запуском `kitty`, фокусом, XKB-вводом, `Super+LMB/RMB` move/resize и чистым завершением (`exit 0`).
- **Этап 2 `lightwm-compositor` (`src/compositor/`)**: добавлены `WorkspaceManager` (Dwindle BSP через `LayoutEngine`, воркспейсы `1..9`, фокус H/J/K/L, floating/fullscreen, рамки), `LayerShell` (`wlr-layer-shell-v1`, расчёт `usableBox`, popup'ы, эксклюзивный фокус), `wlr_output_manager_v1` + `wlr_xdg_output_manager_v1` + `wlr_screencopy_manager_v1`, `IpcServer` на `wl_event_loop` (`FdWatchCallback`) и шорткаты; проверен вложенно с одновременным запуском `lightwm-shell`, `lightwm-settings`, 2×`kitty` и IPC-переключением воркспейсов (`exit 0`).
- **Этап 3 `lightwm-compositor` (`src/compositor/`)**: добавлены `ShaderRenderer.hpp/.cpp` и шейдеры `src/compositor/shaders/{quad.vert,surface.frag,border.frag,blit.frag}`, настройки прозрачности `activeWindowOpacity` / `inactiveWindowOpacity` / `terminalOpacity` в `Config` и `SettingsWindow.qml`; переключён кадр `OutputPipeline` на offscreen FBO GLES2 рендер с `GL_TEXTURE_2D` + `GL_TEXTURE_EXTERNAL_OES`, SDF-скруглением окон и рамок, прозрачностью неактивных окон и терминалов и `wlr_output_add_software_cursors_to_render_pass`; проверено вложенно со скриншотом через `grim` (`lightwm-shell` + `kitty` + `lightwm-settings`, `exit 0`).
- **Этап 4 `lightwm-compositor` (`src/compositor/`)**: добавлены `BlurPipeline.hpp/.cpp` (`kawase_down.frag`, `kawase_up.frag`), `ShaderWatcher.hpp/.cpp` (`inotify` на `wl_event_loop` за `~/.config/lightwm/shaders/`), эффекты `shaders/effects/{none,liquid_glass,frosted}.frag`, настройки `windowBlurEnabled` / `windowBlurPasses` / `customShaderName` / `liquidGlassStrength` в `Config`, `SettingsBackend` и `SettingsWindow.qml`; проверен рендер Dual Kawase + `liquid_glass` через `grim` и горячая перезагрузка с откатом при синтаксической ошибке GLSL (`exit 0`).
- Обновлены `README.md` и добавлен русский `README.ru.md` (установлен в `%doc` в `packaging/lightwm.spec`).

---

## 4. План миграции на собственный композитор (`src/compositor/`) и дорожная карта

### Этапы разработки `lightwm-compositor` (`wlroots 0.20`)
- **Этап 1 — Минимальный каркас `wlroots 0.20` (ГОТОВО)**: `WlrCompat.hpp`, `Server`, базовые `OutputPipeline` и `InputController`, `xdg_shell`, запуск в окне `WLR_BACKENDS=wayland`, фон, открытие `kitty`, фокус/клавиатура/мышь.
- **Этап 2 — Тайлинг, воркспейсы и `lightwm-shell` (ГОТОВО)**: перенос `LayoutEngine` + `IpcServer`, `WorkspaceManager`, `LayerShell` (`wlr-layer-shell-v1`), `wlr-output-manager-v1`, `wlr_screencopy_manager_v1`, воркспейсы `1..9`, запуск `lightwm-shell` и `lightwm-settings` внутри вложенного композитора.
- **Этап 3 — Собственный GLES-рендер, скругления и прозрачность (ГОТОВО)**: свой GLES FBO проход вместо штатного `wlr_scene`, SDF-скругления без артефактов, сглаженные рамки, прозрачность активных/неактивных окон и терминалов.
- **Этап 4 — Kawase Blur и кастомные `.frag` шейдеры («жидкое стекло») (ГОТОВО)**: пирамида FBO для Dual Kawase blur, загрузка/hot-reload пользовательских `.frag` эффектов (UV-рефракция по SDF-градиенту + блик), настройки в `SettingsWindow.qml`.
- **Этап 5 — Системная обвязка и переезд сессии**: `ext-session-lock-v1`, `wlr-screencopy-manager-v1`, XWayland, жесты тачпада, замена `river` на `lightwm-compositor` в `packaging/lightwm-session` и `lightwm.spec`, удаление `src/wm/`.

### Остальные задачи (DE / Shell / Надёжность)

- **Полноценная мультимониторность**:
  - `WindowManager` во многих местах (`onActionSwitchWorkspace`, `ensureValidFocusOnOutput`, `broadcastIpcState`, жесты) завязан на `primaryOutput()`. Нужна модель фокусируемого активного монитора (по курсору/фокусу).
  - `LauncherOverlay`, `ControlCenterPopover`, `NotificationStack`, `OsdOverlay` привязаны к `Qt.application.screens[0]`, а не к текущему активному монитору.
  - `ScreenshotOverlay.qml` не прибавляет глобальные координаты `screen.x` / `screen.y` для `grim -g` на нескольких экранах.
  - В `Displays` настройках пока есть только scale; нет настройки позиции мониторов (`x, y`), разрешения/частоты (`mode`), поворота (`transform`) и отключения выходов.
- **Лаунчер и системный трей**:
  - В `LauncherOverlay.qml` не отображаются иконки приложений (`modelData.icon` парсится в `AppLauncherService`, но не рендерится в QML).
  - `TrayWidget.qml` рисует первые 2 буквы названия сервиса вместо реальной иконки (`IconName` / `IconPixmap` из SNI), нет контекстного меню (`DBusMenu`).
- **Оконный менеджер и правила окон**:
  - Нет правил окон (`window rules`: авто-floating для диалогов/pavucontrol/etc., привязка к воркспейсу).
  - Нельзя редактировать шорткаты переключения/переноса воркспейсов `1..9` и модификатор перетаскивания из UI (`setupSeatBindings` пока прибивает `Super+1..9` и `Super+LMB/RMB`).
  - Отсутствует ресайз/свап мастер-зоны с клавиатуры (`dwindleSplitRatio` не меняется хоткеями) и циклирование фокуса (`Alt+Tab` / `next`/`prev`).
  - Не реализованы мультимониторные шорткаты (`focus_output`, `move_to_output`).
- **Надёжность и безопасность сервисов**:
  - `WindowManager.cpp::spawnDetached` не собирает дочерние процессы (`SIGCHLD` / double-fork), при долгой работе копятся zombie-процессы.
  - `NetworkService.cpp` и `BluetoothService.cpp` выполняют синхронные `QDBusInterface::call(...)` в UI-потоке (особенно `findSavedConnectionForSsid` в цикле при сканировании Wi-Fi).
  - `IpcServer.cpp::broadcastState` не имеет буфера доотправки при частичном `send()` / `EAGAIN`.
  - `LockscreenService.cpp` хардкодит PAM-сервис `"system-auth"` и не зануляет `passBytes` после `pam_authenticate`.
  - `Theme.cpp` использует `QFileSystemWatcher` без дебаунса — быстрая перезапись `config.json` может читаться в момент неполной записи.
- **Тесты и упаковка**:
  - Нет автоматических unit/integration-тестов в CMake (`CTest`).
  - В `packaging/PKGBUILD` указан устаревший `url="https://github.com/fred/lightwm"`.

---

## 5. Костыли, известные грабли и ограничения

1. **Ограничения River 0.5.1 (композитор)**:
   - В River 0.5.1 **нет** протокола композиторного блюра под сторонними окнами (`ext_background_effect` и т.п. отсутствуют). Поэтому Gaussian blur реализован **только для панелей/оверлеев `lightwm-shell`** (через `zwlr_screencopy_manager_v1` + `MultiEffect`), а не под прозрачными окнами Kitty/Firefox.
   - В River 0.5.1 **нет** шейдерного скругления углов клиентских окон (`wlr_scene` рисует прямоугольники). Закругление в `CornerDecorations` реализовано как костыль через 4 клик-прозрачных оверлея `river_decoration_v1` (`get_decoration_above`) с обрезкой/скруглением рамки и **попиксельной подстановкой обоев** (кэш `QImage` на каждый выход в `CornerDecorations::ensureOutputWallpaper`, с поддержкой `fill`/`fit`/`stretch`/`center` и фолбэк-градиента). Чтобы углы не рисовали куски обоев поверх чужих окон при наложении, для floating-окон с пересечением любого нижележащего окна накладки автоматически отключаются (`floatingOverlapsLower`). Буферы освобождаются безопасно через `wl_buffer.release` (`CornerBufferSlot`).
   - River `river_window_v1_fullscreen` **не** сообщает приложению о полноэкранном режиме сам по себе — **обязательно** вызывать пару `river_window_v1_fullscreen` + `river_window_v1_inform_fullscreen` (и `exit_fullscreen` + `inform_not_fullscreen`), иначе терминалы (`kitty`/`foot`) подгоняют размер под ячейки и оставляют чёрные полосы снизу и справа.
2. **Qt 6 Quick `MultiEffect` + `Image` (`ThemeSurface.qml`)**:
   - Нельзя скрывать `backdropLayer` с динамическим `Image` через `visible: false; layer.enabled: true` — Qt Quick не обновляет/не рендерит динамически активируемый `Image` внутри невидимого дерева, и вместо блюра остаётся только полупрозрачная заливка.
   - Обязателен паттерн: `backdropLayer { visible: root.blurActive }` + `ShaderEffectSource { hideSource: true; live: true; visible: false }` + явное упоминание `Backdrop.revision` в биндинге `hasLiveBackdrop`.
3. **Заголовок `river-xkb-bindings-v1`**:
   - В `river-xkb-bindings-v1.xml` аргумент события называется `new`, что конфликтует с C++. В `WindowManager.cpp` вокруг `#include "river-xkb-bindings-v1-client-protocol.h"` используется `#define new river_new_modifiers` / `#undef new`.
4. **Workaround запуска River (`packaging/lightwm-session`)**:
   - В начале `lightwm-session` делается `unset XDG_ACTIVATION_TOKEN XKB_DEFAULT_LAYOUT ... QT_WAYLAND_RECONNECT` из-за краша `std.os.environ` в River 0.5.x при сбросе переменных DM/wlroots.
5. **Жесты тачпада (`TouchpadGestures.cpp`)**:
   - Открывает `/dev/input/event*` напрямую через `libinput` (требует udev-правила `packaging/71-lightwm-touchpad.rules` / прав `input`), хотя в River 0.5.1 уже появился нативный протокол `river_touch_gestures_v1`.
6. **`.desktop` файлы и RPM `%check`**:
   - `packaging/lightwm.desktop` использует `DesktopNames=lightwm`, а `lightwm-settings.desktop` — `OnlyShowIn=lightwm;`, на что `desktop-file-validate` ругается. Не добавлять `desktop-file-validate` в `%check` `lightwm.spec` без правки самих `.desktop`.
7. **COPR `make_srpm` chroot**:
   - В минимальном chroot для `make_srpm` **нет `git`**. В `.copr/Makefile` обязателен фолбэк на `tar` и `Source0: %{name}-%{version}.tar.gz` в `lightwm.spec`, чтобы `rpmbuild -bs` не пытался качать несуществующий тег с GitHub.
8. **`wlroots 0.20` + C++20 (`src/compositor/WlrCompat.hpp`)**:
   - `wlr/render/color.h` и `wlr/types/wlr_scene.h` используют C99 синтаксис `[static N]` в параметрах (и `color.h` транзитивно подтягивается через `wlr_output.h`). Поэтому в `WlrCompat.hpp` `color.h` подключается первым с `#define static` / `#undef static` сразу после `<stdbool.h>/<stdint.h>/<sys/types.h>`, а `wlr_scene.h` оборачивается тем же паттерном.
   - `wlr_xdg_toplevel_decoration_v1_set_mode` и `wlr_xdg_toplevel_set_*` нельзя вызывать до `base->initialized` (первого коммита клиента), иначе срабатывает assert `surface->initialized` внутри `wlroots`.
   - При разрушении клиента (`wl_client_destroy`) Wayland удаляет ресурсы `wl_surface` и role-объектов (`xdg_toplevel`, `layer_surface_v1`, `xdg_popup`) в произвольном порядке. Поэтому любые `WlrListener` на `wlr_surface->events.*` (`map`/`unmap`/`commit`) обязаны также отцепляться в `surface->events.destroy`, иначе `destroy` роли обратится к уже освобождённому `wl_list`. Кроме того, `WlrListener::notify` копирует `callback` перед вызовом, чтобы `detach()` или удаление владельца изнутри коллбэка не портило захваченные переменные.
   - В `ShaderRenderer`: DMA-BUF текстуры Wayland-клиентов часто приходят как `GL_TEXTURE_EXTERNAL_OES` (`wlr_gles2_texture_attribs.target`), а XRGB-буферы имеют `has_alpha == false` с мусором в альфа-канале — нужен отдельный OES-вариант `surface.frag` (`samplerExternalOES`) и `uForceOpaque` при `!attribs.has_alpha`. Также без `wlr_scene_output_commit` композитор должен сам вызывать `wlr_output_schedule_frame` на коммитах/ресайзах и отправлять `enter`/`fractional_scale`/`frame_done` видимым поверхностям. Шейдеры ищутся рядом с бинарём через `readlink("/proc/self/exe")` (так как в `lightwm-compositor` нет `QCoreApplication`), затем в `/usr/share/lightwm/shaders/`.
9. **Мусор в старом `wm.log` / коде**:
   - В `WindowManager.cpp` и `wm.log` встречаются рудименты от первичной генерации (например, вызов `ag_unlocker` в старых логах запуска). Не ориентироваться на старые логи как на часть архитектуры.

---

## 6. Что трогать НЕ надо

- **Не завершай `lightwm-wm` в живой пользовательской сессии** (например, при тестировании): в `packaging/lightwm-init` `wait "$WM_PID"` тут же завершит всю Wayland-сессию и выкинет пользователя на экран входа.
- **Не возвращай** однотонные непрозрачные накладки `CornerDecorations` поверх окон (внешняя маска должна сэмплировать обои / фон, а перекрывающие floating-окна — пропускать маскировку).
- **Не удаляй** `unset ...` в `packaging/lightwm-session`.
- **Не удаляй** vendored протоколы из `protocols/` (`wlr-output-management-unstable-v1.xml`, `wlr-screencopy-unstable-v1.xml`) — они избавляют сборку от внешней зависимости `wlr-protocols`.
- **Не перезаписывай целиком** `~/.config/gtk-3.0/settings.ini`, `~/.config/gtk-4.0/settings.ini`, `~/.config/kdeglobals`, `qt6ct.conf` — используй точечное обновление ключей `updateIniKeys` в `ToolkitTheme.cpp`.
- **Не меняй** архитектуру и чужой код целиком без явной просьбы пользователя — вноси минимальные локальные изменения.

---

## 7. Сборка, проверка и публикация

- **Локальная сборка:**
  ```bash
  cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr
  cmake --build build
  ```
- **Установка в систему (после сборки, если пользователь тестирует на этой машине):**
  ```bash
  sudo cmake --install build
  ```
- **Публикация в GitHub и Fedora COPR:**
  - Пушить в `origin main` (`https://github.com/uniix-cat/lightwm.git`).
  - Запуск сборки COPR: `copr-cli build-package lightwm --name lightwm --nowait`.
