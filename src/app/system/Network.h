#pragma once

#include <array>
#include <string>

namespace Network {

    enum class ProxyMode {
        None,
        System,
        Custom,
    };

    enum class ProxyProtocol {
        Http,
        Socks5,
    };

    struct ProxyModeOption {
        ProxyMode value;
        const char* key;
        const char* label;
    };

    struct ProxyProtocolOption {
        ProxyProtocol value;
        const char* key;
        const char* label;
    };

    inline constexpr std::array<ProxyModeOption, 3> PROXY_MODES = {{
            {ProxyMode::None, "none", "ui.settings.launcher.proxy_mode_none"},
            {ProxyMode::System, "system", "ui.settings.launcher.proxy_mode_system"},
            {ProxyMode::Custom, "custom", "ui.settings.launcher.proxy_mode_custom"},
    }};

    inline constexpr std::array<ProxyProtocolOption, 2> PROXY_PROTOCOLS = {{
            {ProxyProtocol::Http, "http", "ui.settings.launcher.proxy_protocol_http"},
            {ProxyProtocol::Socks5, "socks5", "ui.settings.launcher.proxy_protocol_socks5"},
    }};

    ProxyMode proxyMode();
    void setProxyMode(ProxyMode mode);
    ProxyProtocol proxyProtocol();
    void setProxyProtocol(ProxyProtocol protocol);
    std::string proxyAddress();
    void setProxyAddress(const std::string& value);
    std::string proxyUsername();
    void setProxyUsername(const std::string& value);
    std::string proxyPassword();
    void setProxyPassword(const std::string& value);
    bool offlineLaunch();
    void setOfflineLaunch(bool on);
    void apply();
}
