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
        const char* const KEY = "systemProxy";
        const char* const MANUAL_KEY = "manualProxy";
        const char* const OFFLINE_KEY = "offlineLaunch";

        std::string normalizeProxy(std::string_view value) {
            value = b_launcher_base::trim(value);
            if (value.size() > 1 && value.back() == '/') value.remove_suffix(1);
            return std::string(value);
        }

        bool validProxy(std::string_view address) {
            if (address.empty()) return true;
            size_t sep = address.find("://");
            if (sep != std::string_view::npos) {
                std::string scheme = b_launcher_base::to_lower(address.substr(0, sep));
                if (scheme != "http" && scheme != "https" && scheme != "socks5" && scheme != "socks5h") return false;
                address.remove_prefix(sep + 3);
            }
            if (address.find_first_of("/\\@?#") != std::string_view::npos ||
                std::any_of(address.begin(), address.end(), [](unsigned char c) { return c <= 32 || c == 127; }))
                return false;
            auto server = b_launcher_base::net::parse_server_address(address);
            if (!server || !server->explicit_port || server->host.find_first_of("[]") != std::string::npos)
                return false;
            return !address.starts_with('[') || b_launcher_base::net::ipv6_literal(server->host);
        }

        // An empty address selects a direct connection. A malformed setting needs a warning.
        std::optional<std::string> savedProxy() {
            const auto& config = Config::data();
            auto it = config.find(MANUAL_KEY);
            if (it == config.end()) return std::string();
            const auto* value = it->get_ptr<const std::string*>();
            if (!value) return std::nullopt;
            std::string address = normalizeProxy(*value);
            if (!validProxy(address)) return std::nullopt;
            return address;
        }
    }

    bool systemProxy() {
        return b_launcher_base::json_bool(Config::data(), KEY);
    }

    void setSystemProxy(bool on) {
        Config::data()[KEY] = on;
        Config::save();
        apply();
    }

    std::string manualProxy() {
        return savedProxy().value_or("");
    }

    void setManualProxy(const std::string& value) {
        std::string address = normalizeProxy(value);
        if (!validProxy(address)) {
            auto message = address.find('@') != std::string::npos
                    ? I18n::tr("ui.settings.launcher.manual_proxy_auth")
                    : I18n::tr("ui.settings.launcher.manual_proxy_invalid");
            Notices::add(Notices::Kind::Failed, std::string(message), 4000);
            return;
        }
        if (address == savedProxy()) return;
        Config::data()[MANUAL_KEY] = address;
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
        settings.use_system_proxy = systemProxy();
        settings.proxy.clear();
        if (!settings.use_system_proxy) {
            if (auto address = savedProxy()) {
                settings.proxy = *address;
            } else {
                Notices::add(Notices::Kind::Failed, std::string(I18n::tr("ui.settings.launcher.manual_proxy_ignored")),
                             5000);
            }
        }
        // Let the proxy resolve hostnames, as for system SOCKS proxies.
        constexpr std::string_view socks5 = "socks5://";
        if (b_launcher_base::iequals(std::string_view(settings.proxy).substr(0, socks5.size()), socks5)) {
            settings.proxy.replace(0, socks5.size(), "socks5h://");
        }
        b_launcher_base::net::set_network_settings(settings);
    }
}
