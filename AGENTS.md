# AGENTS.md — Руководство для ИИ-агентов по LightWM

> **ОБЯЗАТЕЛЬНОЕ ПРАВИЛО ДЛЯ ИИ-АГЕНТОВ:**
> 1. При **любом** изменении архитектуры, добавлении новой фичи, изменении IPC/конфига/протоколов, появлении нового костыля или закрытии старого — **обнови этот файл (`AGENTS.md`) в той же задаче** до коммита/пуша. Не оставляй документацию устаревшей.
> 2. После завершения любой задачи с изменениями в коде/пакетах и прохождения проверок **сразу коммить, пушь в GitHub (`origin main`) и запускай сборку в Fedora COPR** (`copr-cli build-package lightwm --name lightwm --nowait`), не дожидаясь отдельного напоминания от пользователя.

---

## 1. Что это за проект

**LightWM** — лёгкое Wayland-окружение рабочего стола (DE) "из коробки", построенное на **C++20**, собственном композиторе **`lightwm-compositor`** (`wlroots 0.20` + GLES2 шейдеры) и **Qt 6 Quick (QML)**.

- Репозиторий: `https://github.com/uniix-cat/lightwm`
- Fedora COPR: `uncat/lightwm` (ветки `fedora-45-x86_64`, `fedora-rawhide-x86_64`)
- Лицензия: GPL-3.0-or-later

---

## 2. Архитектура и структура репозитория

> **Правило для модулей `src/compositor/`:** 1 модуль = 1 ответственность (целевой размер ~150–450 строк на файл; `WorkspaceManager.cpp` и `ShaderRenderer.cpp` уже переросли ~1000 строк после Этапа 5 и анимаций, поэтому новые фичи выносить в отдельные модули). C99-заголовки `wlroots` подключать только через `WlrCompat.hpp`.

Проект разделён на CMake-таргеты и скрипты сессии:

1. **`protocols/` (`lightwm_protocols`, static lib)**
   - Генерирует C-код и клиентские заголовки через `wayland-scanner` из системных XML (`/usr/share/wayland-protocols/*`: `ext-session-lock-v1`, `fractional-scale-v1`, `viewporter`, `xdg-shell`) и vendored XML в `protocols/`:
     - `protocols/wlr-output-management-unstable-v1.xml`
     - `protocols/wlr-screencopy-unstable-v1.xml`
     - `protocols/wlr-layer-shell-unstable-v1.xml` (используется `lightwm-compositor` для `server-header`)
2. **`src/core/` (`lightwm_core`, static lib)**
   - `Config.hpp/.cpp` — структура `ConfigData` (включая `themeName` с поддержкой `"adaptive"`, `adaptiveThemeTone`, `adaptiveSource` (`"native"`/`"pywal"`), `m3Variant` (`"expressive"`/`"tonal_spot"`/`"fidelity"`/`"monochrome"`), `pywalExportEnabled`, `adaptiveCustomSample`/`adaptiveSampleX`/`adaptiveSampleY`, `barFloating`, `activeWindowOpacity`, `inactiveWindowOpacity`, `terminalOpacity`, `windowBlurEnabled`, `windowBlurPasses`, `preferIntegerScaling` (рендер клиентов в целочисленном масштабе `ceil(scale)` с последующим даунскейлом для чёткого текста на дробных скейлах, по умолчанию `true`), `customShaderName`, `liquidGlassStrength`, `windowAnimationsEnabled`, `windowAnimDurationMs`, `windowAnimCurve`, `focusFollowsMouse`, `cursorFollowsFocus`, а также отдельные настройки трекпоинта `trackpointSpeed`, `trackpointAccelProfile`, `trackpointNaturalScroll`, `trackpointMiddleButtonScroll`) и `ShortcutEntry` (включая `cycle_focus` / `cycle_focus_prev` с автоподстановкой отсутствующих встроенных биндов при загрузке), чтение/сохранение `~/.config/lightwm/config.json`.
   - `Theme.hpp/.cpp` — палитры (`pine`, `cream`, `adaptive` через `paletteForConfig` и `effectiveColorScheme`), полные роли Material 3 Expressive (`primaryContainer`, `secondary`, `tertiary`, `surfaceContainerLowest..Highest`, `outline`, `outlineVariant`, `errorContainer`), `QFileSystemWatcher` за `config.json` с 40 мс дебаунсом, свойства темы/обоев/блюра для QML (`Theme`).
   - `Material3Palette.hpp/.cpp` — перцептивный генератор тональных палитр OKLCh/OKLab для Material 3 Expressive (`generateMaterial3Palette`), импорт `~/.cache/wal/colors.json` (`loadPywalPalette`), экспорт `pywal`-файлов (`colors.json`, `colors.sh`, `colors.css`, `sequences`) + живая перекраска открытых терминалов через OSC-последовательности на `/dev/pts/*` и рендер пользовательских шаблонов из `~/.config/lightwm/templates/`.
   - `WallpaperPalette.hpp/.cpp` — извлечение перцептивной яркости и доминирующих акцентных/фоновых цветов из обоев (`QImageReader` с даунскейлом до `96×96`, RAM-кэшем миниатюр для живой пипетки и дисковым кэшем `~/.cache/lightwm/wallpaper-palette.json`) или выборка вокруг пользовательской точки (`sampleWallpaperPoint`), генерация M3-палитры через `generateMaterial3Palette` и маппинг ближайшего `accent-color` для GNOME/libadwaita (`nearestGnomeAccentName`).
   - `ToolkitTheme.hpp/.cpp` — автопоиск и применение тем GTK3/GTK4 (`settings.ini`, генерация `lightwm-m3.css` + `@import` в `gtk.css`, `gsettings` `color-scheme` и `accent-color`), Qt5/Qt6 (`qt6ct.conf`/`qt5ct.conf` + генерация `LightWM.conf`, `LightWM.colors`, `kdeglobals` включая `[Colors:*]` и `[General] AccentColor`), экспорт `pywal` и пользовательских шаблонов, проброс переменных окружения в `dbus-update-activation-environment` и `systemctl --user`.
   - `IpcProtocol.hpp` — путь к Unix-сокету `$XDG_RUNTIME_DIR/lightwm-$WAYLAND_DISPLAY.sock`.
3. **`src/compositor/` (`lightwm-compositor`, executable, `wlroots 0.20` + GLES2)**
   - `WlrCompat.hpp` — C99/C++20 прослойка для заголовков `wlroots`/`xwayland` (`class`/`static`/`namespace`-гварды, обёртки `WlrListener`).
   - `Server.hpp/.cpp` — жизненный цикл `wl_display`, `wlr_backend`, `wlr_renderer` (GLES2), `wlr_allocator`, 7 слоёв сцены (`bg`/`bottom`/`window`/`unmanaged`/`top`/`overlay`/`lock`), регистрация протоколов (`xdg_shell`, `wlr_layer_shell_v1`, `wlr_screencopy_manager_v1`, `ext_session_lock_v1`, `wlr_xwayland`), `IpcServer` и `ShaderWatcher` на `wl_event_loop`, запуск дочерних команд через double-fork.
   - `LayoutEngine.hpp/.cpp` — рекурсивный Hyprland-style Dwindle BSP тайлинг.
   - `IpcServer.hpp/.cpp` — асинхронный newline-delimited JSON-сервер поверх `AF_UNIX` с коллбэком подписки на `wl_event_loop`.
   - `OutputPipeline.hpp/.cpp` — мониторы (`wlr_output`), дробный scale (`wlr_output_manager_v1`, `wlr_xdg_output_manager_v1`, `wlr_fractional_scale_manager_v1`), режим `preferIntegerScaling` (клиентам через `wp_fractional_scale_v1` сообщается целочисленный `ceil(scale)` вместо дробного, чтобы Qt/Telegram/NekoBox рендерили текст на целой пиксельной сетке, а компоновщик затем уменьшал буфер), фоны, цикл кадра и расчёт `usableBox`.
   - `LayerShell.hpp/.cpp` — `wlr-layer-shell-v1` (4 слоя сцены), расчёт `usableBox` через `wlr_scene_layer_surface_v1_configure`, popup'ы, эксклюзивный фокус клавиатуры и по-мониторное скрытие `LAYER_TOP` (`setOutputFullscreen`) при активном fullscreen-окне.
   - `SessionLock.hpp/.cpp` — нативный `ext-session-lock-v1`, изоляция рендера (при активной блокировке рисуется только `m_lockLayer` поверх фона), перехват фокуса клавиатуры/указателя и реконфигурация мониторов.
   - `XWaylandBridge.hpp/.cpp` — ленивый `wlr_xwayland_create(..., lazy=true)`, проброс `DISPLAY`, маршрутизация обычных X11-окон в `WorkspaceManager` и отрисовка `override_redirect` окон/меню в `m_unmanagedLayer`.
   - `WorkspaceManager.hpp/.cpp` — единая модель окон `ToplevelView` (Wayland + XWayland, tiled / floating / fullscreen), воркспейсы `1..9`, фокус, `Super+LMB/RMB` move/resize, плавные анимации переключения воркспейсов (`easeOutCubic`), интерактивный 1:1 свайп-слайд и анимации открытия/закрытия окон по кривой Безье (`evaluateAnimCurve`, по умолчанию `"ease-in"` — медленный старт и быстрый финиш), а также анимация самой перестройки BSP-раскладки (`geomAnimActive`): уже отображённые тайловые окна плавно переезжают/ресайзятся к новой геометрии, когда рядом открывается или закрывается сосед.
   - `InputController.hpp/.cpp` — `wlr_seat`, XKB-раскладки и шорткаты из `ConfigData` (включая `ISO_Left_Tab -> Tab` для `Shift+Tab`), `libinput`-настройки (`tapToClick`, `naturalScroll`, `pointerSpeed`) и отдельная конфигурация трекпоинта через `ID_INPUT_POINTINGSTICK` / `libudev` (`trackpointSpeed`, `trackpointAccelProfile`, `trackpointNaturalScroll`, `trackpointMiddleButtonScroll`), `focusFollowsMouse` и `cursorFollowsFocus` (`warpCursorToFocused`), `wlr_pointer_gestures_v1`, 3-пальцевый свайп воркспейсов, блокировка ввода/хоткеев при lockscreen и маршрутизация курсора (`refreshPointerFocus` при смене видимости `topLayer`).
   - `BlurPipeline.hpp/.cpp` — пирамида FBO для многопроходного Dual Kawase blur (`kawase_down.frag` / `kawase_up.frag`) + full-res снимок `snapshot.tex` для исключения FBO feedback loop.
   - `ShaderWatcher.hpp/.cpp` — поиск системных/пользовательских `.frag` эффектов (`~/.config/lightwm/shaders/`, `/usr/share/lightwm/shaders/effects/`) и `inotify`-наблюдение на `wl_event_loop` для живого hot reload.
   - `ShaderRenderer.hpp/.cpp` + `shaders/*.vert|*.frag` (`quad.vert`, `surface.frag`, `border.frag`, `blit.frag`, `effects/{none,liquid_glass,frosted}.frag`) — собственный GLES2-пайплайн с offscreen FBO (`sceneTarget.tex`), поддержкой `GL_TEXTURE_2D` + `GL_TEXTURE_EXTERNAL_OES`, SDF-скруглениями окон и рамок, прозрачностью активных/неактивных окон и терминалов (`uOpacity`), отдельным каналом затухания анимаций (`uAnimAlpha`), Kawase-блюром за окнами, сдвигом окон при свайпе/анимации воркспейсов, FBO-кэшем снимков (`m_windowSnapshots`) для анимированного закрытия окон, неоднородным масштабом содержимого по осям (`geomScaleX/Y` в `drawSceneBuffer`) для плавного ресайза при перестройке тайлинга и инжекцией `applyWindowEffect(...)` из `.frag` с безопасным откатом при ошибках компиляции GLSL.
4. **`src/shell/` (`lightwm-shell`, executable, Qt6 Quick + `LayerShellQt`)**
   - `WmClient.hpp/.cpp` — IPC-клиент к `lightwm-compositor`.
   - `services/`:
     - `AppLauncherService` — парсер `.desktop` файлов и запуск приложений с актуальным `ToolkitTheme::childProcessEnvironment()`.
     - `BackdropBlurService` — захват экрана в память (`wl_shm`) через `zwlr_screencopy_manager_v1` и `BackdropImageProvider` (`image://backdrop/...`) для живого Gaussian blur.
     - `NetworkService` (D-Bus NetworkManager), `BluetoothService` (D-Bus BlueZ), `AudioService` (libpulse), `BatteryService` (`/sys/class/power_supply`), `BrightnessService` (`/sys/class/backlight` + `logind`), `NotificationService` (`org.freedesktop.Notifications`), `TrayService` (`org.kde.StatusNotifierWatcher`), `ScreenshotService` (`grim` + `wl-copy`), `SessionLockIntegration` + `LockscreenService` (`ext-session-lock-v1` + PAM).
   - `qml/`: `Main.qml`, `bar/` (`BarWindow`, `WorkspacesWidget`, `TrayWidget`, `StatusCluster`), `wallpaper/WallpaperWindow.qml`, `launcher/LauncherOverlay.qml`, `popovers/ControlCenterPopover.qml`, `notifications/` (`NotificationStack`, `OsdOverlay`), `screenshot/ScreenshotOverlay.qml`, `lockscreen/LockscreenOverlay.qml`, `components/ThemeSurface.qml` (матовое стекло на базе `QtQuick.Effects.MultiEffect`).
5. **`src/settings/` (`lightwm-settings`, executable, чистый Qt6 Quick)**
   - `SettingsBackend.hpp/.cpp` — чтение/сохранение `ConfigData`, отправка `reload_config` по IPC, получение `outputs` и списка доступных шейдеров, превью и выбор точки выборки цвета на обоях (`previewAdaptiveSamplePoint` / `commitAdaptiveSamplePoint` / `resetAdaptiveSamplePoint`), управление темами Qt/GTK и редактором шорткатов.
   - `qml/SettingsWindow.qml` — 6 вкладок: `Appearance` (включая пресет `Adaptive (Wallpaper)`, выбор тона `Auto`/`Dark`/`Light`, интерактивную пипетку на превью обоев и тумблер в секции обоев), `Qt & GTK`, `Tiling & Gaps` (включая секцию `Window Focus`: `Focus Follows Mouse` и `Cursor Follows Focus`), `Input`, `Displays`, `Shortcuts` (включая `Focus Window Left/Down/Up/Right` и `Focus Next/Previous Window`).
6. **`packaging/` и `.copr/`**
   - `lightwm-session` (`exec lightwm-compositor -s "lightwm-init"`), `lightwm-init` (проброс `WAYLAND_DISPLAY` + `DISPLAY` в D-Bus/systemd, polkit-агент, `exec lightwm-shell`), `.desktop`-файлы, udev-правило, `PKGBUILD`, `packaging/lightwm.spec` и `.copr/Makefile` (метод `make_srpm` для COPR).

---

## 3. Что уже сделано

- **Этапы 1–5 миграции на собственный композитор (`lightwm-compositor`) полностью завершены**:
  - **Этап 1**: минимальный каркас на `wlroots 0.20` (`WlrCompat.hpp`, `Server`, `OutputPipeline`, `InputController`, `xdg_shell`, `xdg_decoration_v1`).
  - **Этап 2**: Dwindle BSP тайлинг (`LayoutEngine`), воркспейсы `1..9`, `LayerShell` (`wlr-layer-shell-v1`), `wlr_output_manager_v1` + `wlr_xdg_output_manager_v1` + `wlr_screencopy_manager_v1`, `IpcServer`.
  - **Этап 3**: собственный GLES2 offscreen-FBO рендер (`ShaderRenderer`), SDF-скругления и рамки, прозрачность активных/неактивных окон и терминалов (`activeWindowOpacity` / `inactiveWindowOpacity` / `terminalOpacity`).
  - **Этап 4**: Dual Kawase blur за окнами (`BlurPipeline`), эффекты `liquid_glass` / `frosted` / `none`, hot-reload пользовательских `.frag` шейдеров через `inotify` (`ShaderWatcher`) с откатом при ошибке GLSL, настройки в `SettingsWindow.qml`.
  - **Этап 5 + анимация свайпа**: `SessionLock` (`ext-session-lock-v1`), `XWaylandBridge` (ленивый `wlr_xwayland` + тайлинг/рамки/шейдеры для X11 окон и `override_redirect`), настройки `libinput` в `InputController`, `wlr_pointer_gestures_v1`, 3-пальцевые свайпы и плавная анимация переключения воркспейсов (`WorkspaceManager` + `ShaderRenderer`), перевод `lightwm-session`, `lightwm-init`, `lightwm.spec`, `PKGBUILD` с River на `lightwm-compositor`, удаление `src/wm/` и `river-protocols`.
- **Анимации открытия и закрытия окон по кривой Безье**: кубический солвер `WorkspaceManager::evaluateAnimCurve` (по умолчанию `"ease-in"` — медленный старт и быстрое ускорение в конце, плюс пресеты `"ease-in-quint"`, `"ease-out"`, `"ease-in-out"`, `"linear"` и строка `"x1,y1,x2,y2"`), GL FBO-кэш снимков `m_windowSnapshots` в `ShaderRenderer` для плавного схлопывания закрытых окон поверх перетайленных соседей и настройки во вкладке `Appearance` (`SettingsWindow.qml`).
- **Анимация перестройки тайлинга**: при открытии/закрытии окна соседние тайловые окна не перескакивают в новую геометрию мгновенно — `WorkspaceManager` запускает для каждого из них `geomAnimActive` (интерполяция от текущего видимого прямоугольника к новой `tiledRect` по той же кривой/длительности, что и open/close-анимации), а `ShaderRenderer::drawSceneBuffer` растягивает живое содержимое окна под промежуточный прямоугольник (`geomScaleX/Y`), поэтому и позиция, и размер окна меняются плавно.
- **Чёткий текст на дробном масштабе**: при `preferIntegerScaling: true` (по умолчанию) клиентам через `wp_fractional_scale_v1` сообщается `ceil(scale)` (например, `2.0` при 125%) и `wl_surface.preferred_buffer_scale`, поэтому они рендерят буферы в целочисленном масштабе с подсказками шрифта на пиксельной сетке, а компоновщик уменьшает их до фактического масштаба. Отключается тумблером «Prefer integer scaling» во вкладке `Displays` (`SettingsWindow.qml`); при отключении клиенты получают нативный дробный scale (например, `1.25`), что экономит память/GPU, но даёт более мягкие глифы.
- **Адаптивная тема под обои**: режим `theme: "adaptive"` (`WallpaperPalette`), извлечение палитры из обоев с кэшированием (и возможностью выбора конкретной точки пипеткой прямо на превью обоев в настройках), автопереключение светлого/тёмного тона (`adaptiveThemeTone`: `auto`/`dark`/`light`), синхронизация палитры композитора (`Server`/`OutputPipeline`/`WorkspaceManager`), оболочки (`Theme`), GTK/libadwaita (`color-scheme`, `accent-color`) и Qt/KDE (`kdeglobals` `AccentColor`).
- **Минималистичная верхняя панель (`bar/`)**: сплошной фон в цвет `Theme.background` (~95% непрозрачности) с нижней границей 1px `Theme.borderInactive` (или парящий режим `barFloating` с отступами, скруглением и тонкой рамкой без размытия фона), 3 чистые зоны единой высоты/скругления (`Apps` + воркспейсы 1–9 без кружков/колец, центрированный заголовок активного окна без подложки, единая капсула трея и статусов с моноширинными цифрами и тултипом SSID у Wi-Fi).
- Frosted-glass Gaussian Blur в `lightwm-shell`, дробное масштабирование мониторов, живые темы Qt/GTK, редактор шорткатов, лаунчер, трей, уведомления, OSD, скриншоты, lockscreen (`ext-session-lock-v1` + PAM), сборка Fedora COPR (`uncat/lightwm`).

---

## 4. Оставшиеся задачи (DE / Shell / Надёжность)

- **Полноценная мультимониторность**:
  - `WorkspaceManager::switchWorkspace` всё ещё ориентируется на `primaryOutput()` при хоткеях/IPC вместо монитора под курсором/фокусом.
  - `LauncherOverlay`, `ControlCenterPopover`, `NotificationStack`, `OsdOverlay` привязаны к `Qt.application.screens[0]`, а не к текущему активному монитору.
  - `ScreenshotOverlay.qml` не прибавляет глобальные координаты `screen.x` / `screen.y` для `grim -g` на нескольких экранах.
  - В `Displays` настройках пока есть только scale; нет настройки позиции мониторов (`x, y`), разрешения/частоты (`mode`), поворота (`transform`) и отключения выходов.
- **Лаунчер и системный трей**:
  - В `LauncherOverlay.qml` не отображаются иконки приложений (`modelData.icon` парсится в `AppLauncherService`, но не рендерится в QML).
  - `TrayWidget.qml` рисует первые 2 буквы названия сервиса вместо реальной иконки (`IconName` / `IconPixmap` из SNI), нет контекстного меню (`DBusMenu`).
- **Оконный менеджер и правила окон**:
  - Нет правил окон (`window rules`: авто-floating для диалогов/pavucontrol/etc., привязка к воркспейсу).
  - Нельзя редактировать шорткаты переключения/переноса воркспейсов `1..9` и модификатор перетаскивания из UI.
  - Отсутствует ресайз/свап мастер-зоны с клавиатуры (`dwindleSplitRatio` не меняется хоткеями) и мультимониторные шорткаты (`focus_output`, `move_to_output`).
- **Надёжность и безопасность сервисов**:
  - `NetworkService.cpp` и `BluetoothService.cpp` выполняют синхронные `QDBusInterface::call(...)` в UI-потоке.
  - `IpcServer.cpp::broadcastState` не имеет буфера доотправки при частичном `send()` / `EAGAIN`.
  - `LockscreenService.cpp` хардкодит PAM-сервис `"system-auth"` и не зануляет `passBytes` после `pam_authenticate`.
- **Тесты**:
  - Нет автоматических unit/integration-тестов в CMake (`CTest`).

---

## 5. Костыли, известные грабли и ограничения

1. **Qt 6 Quick `MultiEffect` + `Image` (`ThemeSurface.qml`)**:
   - Нельзя скрывать `backdropLayer` с динамическим `Image` через `visible: false; layer.enabled: true` — Qt Quick не обновляет/не рендерит динамически активируемый `Image` внутри невидимого дерева, и вместо блюра остаётся только полупрозрачная заливка.
   - Обязателен паттерн: `backdropLayer { visible: root.blurActive }` + `ShaderEffectSource { hideSource: true; live: true; visible: false }` + явное упоминание `Backdrop.revision` в биндинге `hasLiveBackdrop`.
2. **`.desktop` файлы и RPM `%check`**:
   - `packaging/lightwm.desktop` использует `DesktopNames=lightwm`, а `lightwm-settings.desktop` — `OnlyShowIn=lightwm;`, на что `desktop-file-validate` ругается. Не добавлять `desktop-file-validate` в `%check` `lightwm.spec` без правки самих `.desktop`.
3. **COPR `make_srpm` chroot**:
   - В минимальном chroot для `make_srpm` **нет `git`**. В `.copr/Makefile` обязателен фолбэк на `tar` и `Source0: %{name}-%{version}.tar.gz` в `lightwm.spec`, чтобы `rpmbuild -bs` не пытался качать несуществующий тег с GitHub.
4. **`wlroots 0.20` + C++20 (`src/compositor/WlrCompat.hpp`)**:
   - `wlr/render/color.h` и `wlr/types/wlr_scene.h` используют `[static N]`, `wlr_layer_shell_v1.h` использует `namespace`, а `wlr/xwayland/xwayland.h` использует поле `char *class;` (`wlr_class` после прослойки). При этом `<xcb/xcb.h>` транзитивно тянет `<pthread.h>`, в котором в C++ есть `class __pthread_cleanup_class`. Поэтому в `WlrCompat.hpp` `<xcb/xcb*.h>` подключаются **до** `#define class wlr_class`, а `#include <wlr/xwayland.h>`, `wlr_scene.h` и `wlr_layer_shell_v1.h` идут в самом конце внутри гвардов с `#undef` сразу после.
   - `wlr_xdg_toplevel_decoration_v1_set_mode` и `wlr_xdg_toplevel_set_*` нельзя вызывать до `base->initialized` (первого коммита клиента), иначе срабатывает assert `surface->initialized` внутри `wlroots`.
   - При разрушении клиента (`wl_client_destroy`) `wl_surface` может разрушиться раньше `role` (`xdg_toplevel`, `layer_surface_v1`, `xdg_popup`, `xwayland_surface`, `session_lock_surface_v1`). А `wlr_scene_subsurface_tree_create` сам цепляет `surface->events.destroy` и уничтожает созданный `wlr_scene_tree`. Поэтому все view на `wlr_scene_subsurface_tree_create` обязаны слушать `sceneTree->node.events.destroy`, чтобы занулять указатель и не получить double-free в `dissociate`/`destroy`.
   - **Никогда не ставь `SIGCHLD = SIG_IGN` (`SA_NOCLDWAIT`)** в процессе композитора: `SIG_IGN` наследуется через `execve()` в `Xwayland`, из-за чего `xkbcomp` исчезает до `waitpid()` и `Xwayland` падает с `XKB: Failed to compile keymap`. `Server::spawnCommand` использует double-fork для предотвращения зомби без порчи `SIGCHLD`.
   - В `ShaderRenderer`: DMA-BUF текстуры приходят как `GL_TEXTURE_EXTERNAL_OES`, а XRGB-буферы имеют `has_alpha == false` с мусором в альфа-канале — нужен отдельный OES-вариант `surface.frag` (`samplerExternalOES`) и `uForceOpaque` при `!attribs.has_alpha`. Также при сэмплировании `sceneTarget.tex` сначала делается копия в `BlurPipeline::snapshot` во избежание GL feedback loop. Альфа анимаций (`uAnimAlpha`) передаётся отдельно от `uOpacity`, так как эффекты (`liquid_glass`, `frosted`, `surface.frag`) заполняют `1.0 - fg.a` фоновым блюром (`alpha = 1.0`). Шейдеры ищутся рядом с бинарём через `readlink("/proc/self/exe")` (в композиторе нет `QCoreApplication`), затем в `/usr/share/lightwm/shaders/`.

---

## 6. Что трогать НЕ надо

- **Не завершай активный оконный менеджер/композитор живой пользовательской сессии** во время вложенных тестов (`WLR_BACKENDS=wayland` всегда должен запускаться на свободный вложенный дисплей, не трогая рабочий сокет пользователя).
- **Не ставь `SIGCHLD = SIG_IGN`** в `Server.cpp` (сломает `Xwayland`).
- **Не удаляй** vendored протоколы из `protocols/` (`wlr-output-management-unstable-v1.xml`, `wlr-screencopy-unstable-v1.xml`, `wlr-layer-shell-unstable-v1.xml`) — они избавляют сборку от внешней зависимости `wlr-protocols`.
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
- **Вложенный тест композитора:**
  ```bash
  WLR_BACKENDS=wayland ./build/src/compositor/lightwm-compositor -s "./build/src/shell/lightwm-shell"
  ```
- **Публикация в GitHub и Fedora COPR (обязательно после каждой задачи с кодом):**
  - Закоммитить изменения вместе с обновлённым `AGENTS.md` и запушить в `origin main` (`https://github.com/uniix-cat/lightwm.git`).
  - Сразу запустить сборку COPR: `copr-cli build-package lightwm --name lightwm --nowait`.
