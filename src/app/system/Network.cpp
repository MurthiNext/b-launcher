#include "app/system/Network.h"
#include "app/system/Config.h"
#include "app/system/Notices.h"

#include <core/base/i18n.hpp>
#include <core/base/json.hpp>
#include <core/base/strings.hpp>
#include <core/network/http_client.hpp>
#include <core/network/server_ping.hpp>

#include <algorithm>
#include <optional>
#include <string_view>

namespace Network {

    namespace {
        const char* const MODE_KEY = "proxyMode";
        const char* const PROTOCOL_KEY = "proxyProtocol";
        const char* const ADDRESS_KEY = "proxyAddress";
        const char* const USERNAME_KEY = "proxyUsername";
        const char* const PASSWORD_KEY = "proxyPassword";
        const char* const LEGACY_SYSTEM_KEY = "systemProxy";
        const char* const LEGACY_MANUAL_KEY = "manualProxy";
        const char* const OFFLINE_KEY = "offlineLaunch";

        struct ParsedProxy {
            std::optional<ProxyProtocol> protocol;
            std::string address;
        };

        const char* modeKey(ProxyMode mode) {
            for (const ProxyModeOption& option : PROXY_MODES) {
                if (option.value == mode) return option.key;
            }
            return "none";
        }

        std::optional<ProxyMode> parseMode(std::string_view key) {
            for (const ProxyModeOption& option : PROXY_MODES) {
                if (b_launcher_base::iequals(key, option.key)) return option.value;
            }
            return std::nullopt;
        }

        const char* protocolKey(ProxyProtocol protocol) {
            for (const ProxyProtocolOption& option : PROXY_PROTOCOLS) {
                if (option.value == protocol) return option.key;
            }
            return "http";
        }

        std::optional<ProxyProtocol> parseProtocol(std::string_view key) {
            for (const ProxyProtocolOption& option : PROXY_PROTOCOLS) {
                if (b_launcher_base::iequals(key, option.key)) return option.value;
            }
            return std::nullopt;
        }

        std::string normalizeRaw(std::string_view value) {
            value = b_launcher_base::trim(value);
            if (value.size() > 1 && value.back() == '/') value.remove_suffix(1);
            return std::string(value);
        }

        std::optional<ParsedProxy> parseProxy(std::string_view raw) {
            std::string normalized = normalizeRaw(raw);
            std::string_view view(normalized);
            if (view.empty()) return ParsedProxy{std::nullopt, std::string()};

            std::optional<ProxyProtocol> protocol;
            if (size_t sep = view.find("://"); sep != std::string_view::npos) {
                std::string scheme = b_launcher_base::to_lower(view.substr(0, sep));
                if (scheme == "http") {
                    protocol = ProxyProtocol::Http;
                } else if (scheme == "socks5" || scheme == "socks5h") {
                    protocol = ProxyProtocol::Socks5;
                } else {
                    return std::nullopt;
                }
                view.remove_prefix(sep + 3);
            }
            if (view.find_first_of("/\\@?#") != std::string_view::npos ||
                std::any_of(view.begin(), view.end(), [](unsigned char c) { return c <= 32 || c == 127; })) {
                return std::nullopt;
            }
            auto server = b_launcher_base::net::parse_server_address(view);
            if (!server || !server->explicit_port || server->host.find_first_of("[]") != std::string::npos) {
                return std::nullopt;
            }
            if (view.starts_with('[') && !b_launcher_base::net::ipv6_literal(server->host)) {
                return std::nullopt;
            }
            return ParsedProxy{protocol, std::string(view)};
        }

        // An empty address leaves custom mode direct until the user fills one in.
        // A malformed saved setting returns nullopt so apply() can warn the user.
        std::optional<ParsedProxy> savedProxy() {
            const auto& config = Config::data();
            auto it = config.find(ADDRESS_KEY);
            if (it == config.end()) {
                it = config.find(LEGACY_MANUAL_KEY);
                if (it == config.end()) return ParsedProxy{std::nullopt, std::string()};
            }
            const auto* value = it->get_ptr<const std::string*>();
            if (!value) return std::nullopt;
            return parseProxy(*value);
        }
    }

    ProxyMode proxyMode() {
        const auto& config = Config::data();
        if (auto it = config.find(MODE_KEY); it != config.end()) {
            if (const auto* value = it->get_ptr<const std::string*>()) {
                if (auto mode = parseMode(*value)) return *mode;
            }
        }
        if (b_launcher_base::json_bool(config, LEGACY_SYSTEM_KEY)) return ProxyMode::System;
        if (auto it = config.find(LEGACY_MANUAL_KEY); it != config.end()) {
            if (const auto* value = it->get_ptr<const std::string*>();
                value && !b_launcher_base::trim(*value).empty()) {
                return ProxyMode::Custom;
            }
        }
        return ProxyMode::None;
    }

    void setProxyMode(ProxyMode mode) {
        auto& config = Config::data();
        if (config.contains(MODE_KEY) && mode == proxyMode()) return;
        config[MODE_KEY] = modeKey(mode);
        config[LEGACY_SYSTEM_KEY] = (mode == ProxyMode::System);
        Config::save();
        apply();
    }

    ProxyProtocol proxyProtocol() {
        const auto& config = Config::data();
        if (auto it = config.find(PROTOCOL_KEY); it != config.end()) {
            if (const auto* value = it->get_ptr<const std::string*>()) {
                if (auto protocol = parseProtocol(*value)) return *protocol;
            }
        }
        if (auto saved = savedProxy(); saved && saved->protocol) return *saved->protocol;
        return ProxyProtocol::Http;
    }

    void setProxyProtocol(ProxyProtocol protocol) {
        auto& config = Config::data();
        if (config.contains(PROTOCOL_KEY) && protocol == proxyProtocol()) return;
        const ProxyMode mode = proxyMode();
        config[PROTOCOL_KEY] = protocolKey(protocol);
        if (!config.contains(ADDRESS_KEY)) {
            if (auto saved = savedProxy(); saved && !saved->address.empty()) {
                if (!config.contains(MODE_KEY) && mode == ProxyMode::Custom) {
                    config[MODE_KEY] = modeKey(mode);
                }
                config[ADDRESS_KEY] = saved->address;
                config.erase(LEGACY_MANUAL_KEY);
            }
        }
        Config::save();
        apply();
    }

    std::string proxyAddress() {
        auto saved = savedProxy();
        return saved ? saved->address : std::string();
    }

    void setProxyAddress(const std::string& value) {
        auto parsed = parseProxy(value);
        if (!parsed) {
            auto message = value.find('@') != std::string::npos
                    ? I18n::tr("ui.settings.launcher.proxy_auth_in_address")
                    : I18n::tr("ui.settings.launcher.proxy_address_invalid");
            Notices::add(Notices::Kind::Failed, std::string(message), 4000);
            return;
        }
        const bool protocolChanged = parsed->protocol && *parsed->protocol != proxyProtocol();
        auto current = savedProxy();
        if (current && current->address == parsed->address && !protocolChanged) return;

        auto& config = Config::data();
        const ProxyMode mode = proxyMode();
        if (!config.contains(MODE_KEY) && mode == ProxyMode::Custom) {
            config[MODE_KEY] = modeKey(mode);
        }
        config[ADDRESS_KEY] = parsed->address;
        config.erase(LEGACY_MANUAL_KEY);
        if (parsed->protocol) {
            config[PROTOCOL_KEY] = protocolKey(*parsed->protocol);
        }
        Config::save();
        apply();
    }

    std::string proxyUsername() {
        return std::string(b_launcher_base::trim(b_launcher_base::json_text(Config::data(), USERNAME_KEY)));
    }

    void setProxyUsername(const std::string& value) {
        std::string next(b_launcher_base::trim(value));
        auto& config = Config::data();
        const bool hadKey = config.contains(USERNAME_KEY);
        if (next == proxyUsername() && (hadKey || next.empty())) return;
        if (next.empty()) {
            config.erase(USERNAME_KEY);
        } else {
            config[USERNAME_KEY] = next;
        }
        Config::save();
        apply();
    }

    std::string proxyPassword() {
        return b_launcher_base::json_text(Config::data(), PASSWORD_KEY);
    }

    void setProxyPassword(const std::string& value) {
        auto& config = Config::data();
        const bool hadKey = config.contains(PASSWORD_KEY);
        if (value == proxyPassword() && (hadKey || value.empty())) return;
        if (value.empty()) {
            config.erase(PASSWORD_KEY);
        } else {
            config[PASSWORD_KEY] = value;
        }
        Config::save();
        apply();
    }

    bool offlineLaunch() {
        return b_launcher_base::json_bool(Config::data(), OFFLINE_KEY);
    }

    void setOfflineLaunch(bool on) {
        Config::data()[OFFLINE_KEY] = on;
        Config::save();
    }

    void apply() {
        b_launcher_base::net::network_settings settings = b_launcher_base::net::get_network_settings();
        const ProxyMode mode = proxyMode();
        settings.use_system_proxy = (mode == ProxyMode::System);
        settings.proxy.clear();
        settings.proxy_username.clear();
        settings.proxy_password.clear();
        if (mode == ProxyMode::Custom) {
            if (auto saved = savedProxy()) {
                if (!saved->address.empty()) {
                    // Use socks5h:// so the proxy resolves hostnames, matching system SOCKS proxies.
                    const char* scheme = proxyProtocol() == ProxyProtocol::Socks5 ? "socks5h://" : "http://";
                    settings.proxy = scheme + saved->address;
                    settings.proxy_username = proxyUsername();
                    settings.proxy_password = proxyPassword();
                }
            } else {
                Notices::add(Notices::Kind::Failed, std::string(I18n::tr("ui.settings.launcher.proxy_saved_invalid")),
                             5000);
            }
        }
        b_launcher_base::net::set_network_settings(settings);
    }
}
