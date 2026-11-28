#include "compositor/ShaderWatcher.hpp"

#include <QDir>
#include <QFile>
#include <QStandardPaths>
#include <array>
#include <filesystem>
#include <sys/inotify.h>
#include <unistd.h>

namespace lightwm::comp {

namespace {

std::string executableDirPath() {
    char buf[4096]{};
    const ssize_t len = ::readlink("/proc/self/exe", buf, sizeof(buf) - 1);
    if (len <= 0) return {};
    buf[len] = '\0';
    return std::filesystem::path(buf).parent_path().string();
}

std::string readTextFile(const QString& path) {
    QFile f(path);
    if (!f.exists() || !f.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return {};
    }
    return f.readAll().toStdString();
}

} // namespace

ShaderWatcher::~ShaderWatcher() {
    shutdown();
}

std::string ShaderWatcher::userShadersDir() {
    const QString cfg = QStandardPaths::writableLocation(QStandardPaths::ConfigLocation);
    return (cfg + QStringLiteral("/lightwm/shaders")).toStdString();
}

void ShaderWatcher::init(ReloadFn onReload) {
    shutdown();
    m_onReload = std::move(onReload);

    const std::string userDir = userShadersDir();
    std::error_code ec;
    std::filesystem::create_directories(userDir, ec);

    m_inotifyFd = ::inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
    if (m_inotifyFd < 0) return;

    addWatchDir(userDir);
    const std::string exeDir = executableDirPath();
    if (!exeDir.empty()) {
        addWatchDir(exeDir + "/shaders");
        addWatchDir(exeDir + "/shaders/effects");
    }
    addWatchDir("/usr/share/lightwm/shaders");
    addWatchDir("/usr/share/lightwm/shaders/effects");
}

void ShaderWatcher::shutdown() {
    if (m_inotifyFd >= 0) {
        for (int wd : m_watchDescriptors) {
            ::inotify_rm_watch(m_inotifyFd, wd);
        }
        ::close(m_inotifyFd);
        m_inotifyFd = -1;
    }
    m_watchDescriptors.clear();
    m_onReload = nullptr;
}

void ShaderWatcher::addWatchDir(const std::string& path) {
    if (m_inotifyFd < 0 || path.empty()) return;
    std::error_code ec;
    if (!std::filesystem::exists(path, ec)) return;
    const uint32_t mask = IN_CLOSE_WRITE | IN_MOVED_TO | IN_CREATE | IN_DELETE;
    const int wd = ::inotify_add_watch(m_inotifyFd, path.c_str(), mask);
    if (wd >= 0) {
        m_watchDescriptors.push_back(wd);
    }
}

void ShaderWatcher::handleReadable() {
    if (m_inotifyFd < 0) return;
    char buf[4096] alignas(inotify_event);
    bool relevant = false;
    while (true) {
        const ssize_t n = ::read(m_inotifyFd, buf, sizeof(buf));
        if (n <= 0) break;
        ssize_t offset = 0;
        while (offset < n) {
            const auto* ev = reinterpret_cast<const inotify_event*>(buf + offset);
            if (ev->len > 0) {
                const QString name = QString::fromUtf8(ev->name);
                if (name.endsWith(QStringLiteral(".frag")) || name.endsWith(QStringLiteral(".vert"))) {
                    relevant = true;
                }
            }
            offset += static_cast<ssize_t>(sizeof(inotify_event) + ev->len);
        }
    }
    if (relevant && m_onReload) {
        m_onReload();
    }
}

std::string ShaderWatcher::loadBaseShader(const char* filename, const char* fallback) const {
    const QString exeDir = QString::fromStdString(executableDirPath());
    const std::array<QString, 3> candidates = {
        exeDir.isEmpty() ? QString() : (exeDir + QStringLiteral("/shaders/") + QLatin1String(filename)),
        QStringLiteral("/usr/share/lightwm/shaders/") + QLatin1String(filename),
        QStringLiteral("/home/ucat/lightwm/src/compositor/shaders/") + QLatin1String(filename),
    };
    for (const QString& p : candidates) {
        if (p.isEmpty()) continue;
        std::string txt = readTextFile(p);
        if (!txt.empty()) return txt;
    }
    return fallback ? std::string(fallback) : std::string();
}

std::string ShaderWatcher::loadEffectSnippet(const QString& effectName) const {
    QString clean = effectName.trimmed();
    if (clean.isEmpty()) clean = QStringLiteral("none");
    if (clean.endsWith(QStringLiteral(".frag"))) {
        clean.chop(5);
    }

    const QString exeDir = QString::fromStdString(executableDirPath());
    const QString userDir = QString::fromStdString(userShadersDir());
    const QString file = clean + QStringLiteral(".frag");

    const std::array<QString, 4> candidates = {
        userDir + QLatin1Char('/') + file,
        exeDir.isEmpty() ? QString() : (exeDir + QStringLiteral("/shaders/effects/") + file),
        QStringLiteral("/usr/share/lightwm/shaders/effects/") + file,
        QStringLiteral("/home/ucat/lightwm/src/compositor/shaders/effects/") + file,
    };
    for (const QString& p : candidates) {
        if (p.isEmpty()) continue;
        std::string txt = readTextFile(p);
        if (!txt.empty()) return txt;
    }
    return {};
}

std::string ShaderWatcher::buildSurfaceFragSource(
    const QString& effectName,
    const char* fallbackSurface) const {
    std::string base = loadBaseShader("surface.frag", fallbackSurface);
    std::string snippet = loadEffectSnippet(effectName);
    if (snippet.empty()) {
        return base;
    }

    const std::string hook = "// @EFFECT_HOOK";
    const size_t pos = base.find(hook);
    if (pos == std::string::npos) {
        return base;
    }

    std::string injected = "#define LIGHTWM_EFFECT_HOOK 1\n" + snippet + "\n";
    base.replace(pos, hook.size(), injected);
    return base;
}

} // namespace lightwm::comp
