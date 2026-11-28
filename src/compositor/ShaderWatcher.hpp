#pragma once

#include <QString>
#include <functional>
#include <string>
#include <vector>

namespace lightwm::comp {

// Resolves base/effect GLSL shaders from ~/.config/lightwm/shaders/,
// executable shaders/, or /usr/share/lightwm/shaders/, and watches them via inotify.
class ShaderWatcher {
public:
    using ReloadFn = std::function<void()>;

    ShaderWatcher() = default;
    ~ShaderWatcher();

    void init(ReloadFn onReload);
    void shutdown();

    int watchFd() const { return m_inotifyFd; }
    void handleReadable();

    std::string loadBaseShader(const char* filename, const char* fallback) const;
    std::string loadEffectSnippet(const QString& effectName) const;
    std::string buildSurfaceFragSource(const QString& effectName, const char* fallbackSurface) const;

    static std::string userShadersDir();

private:
    void addWatchDir(const std::string& path);

    int m_inotifyFd = -1;
    std::vector<int> m_watchDescriptors;
    ReloadFn m_onReload;
};

} // namespace lightwm::comp
