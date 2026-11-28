Name:           lightwm
Version:        0.1.0
Release:        1%{?dist}
Summary:        Out-of-the-box Wayland desktop environment powered by wlroots and Qt6 Quick
License:        GPL-3.0-or-later
URL:            https://github.com/uniix-cat/lightwm
Source0:        %{name}-%{version}.tar.gz

BuildRequires:  cmake >= 3.24
BuildRequires:  gcc-c++
BuildRequires:  ninja-build
BuildRequires:  pkgconf-pkg-config
BuildRequires:  layer-shell-qt-devel
BuildRequires:  libinput-devel
BuildRequires:  libxkbcommon-devel
BuildRequires:  pam-devel
BuildRequires:  pkgconfig(egl)
BuildRequires:  pkgconfig(glesv2)
BuildRequires:  pkgconfig(pixman-1)
BuildRequires:  pkgconfig(wlroots-0.20)
BuildRequires:  pkgconfig(xcb)
BuildRequires:  pulseaudio-libs-devel
BuildRequires:  qt6-qtbase-devel
BuildRequires:  qt6-qtbase-private-devel
BuildRequires:  qt6-qtdeclarative-devel
BuildRequires:  qt6-qtwayland-devel
BuildRequires:  wayland-devel
BuildRequires:  wayland-protocols-devel

Requires:       grim
Requires:       wl-clipboard
Requires:       qt6-qtwayland
Requires:       layer-shell-qt
Requires:       NetworkManager
Requires:       bluez
Recommends:     xorg-x11-server-Xwayland
Recommends:     foot

%description
LightWM is an out-of-the-box Wayland desktop environment powered by its own
wlroots 0.20 GLES2 shader compositor (lightwm-compositor) and Qt 6 Quick (QML),
featuring Dwindle BSP tiling, Dual Kawase blur and custom GLSL window shaders,
3-finger workspace swipe animations, XWayland support, a unified LayerShellQt
desktop shell, native ext-session-lock lockscreen, and a Qt Quick settings app.

%prep
%autosetup -n %{name}-%{version}

%build
%cmake -G Ninja \
    -DCMAKE_BUILD_TYPE=Release
%cmake_build

%install
%cmake_install

%files
%license LICENSE
%doc README.md README.ru.md
%{_bindir}/lightwm-compositor
%{_bindir}/lightwm-shell
%{_bindir}/lightwm-settings
%{_bindir}/lightwm-session
%{_bindir}/lightwm-init
%{_datadir}/lightwm
%{_datadir}/wayland-sessions/lightwm.desktop
%{_datadir}/applications/lightwm-settings.desktop
%{_prefix}/lib/udev/rules.d/71-lightwm-touchpad.rules

%changelog
* Sat Nov 28 2026 uniix-cat <uniix-cat@users.noreply.github.com> - 0.1.0-1
- Switch session to native wlroots 0.20 shader compositor with XWayland and workspace swipe animations
