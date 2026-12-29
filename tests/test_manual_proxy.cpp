#include "app/system/Config.h"
#include "app/system/Network.h"
#include "app/system/Notices.h"

#include <core/base/i18n.hpp>
#include <core/network/http_client.hpp>

#include <cstdio>
#include <string>

namespace {
    namespace net = b_launcher_base::net;

    int failures = 0, saves = 0, notices = 0;
    std::string lastNotice;

    void check(bool ok, const char* label) {
        if (!ok) {
            std::fprintf(stderr, "FAIL [%s]\n", label);
            ++failures;
        }
    }

    void notice(Notices::Kind, const std::string& text, long long) {
        ++notices;
        lastNotice = text;
    }

    void resetConfig() {
        Config::data() = nlohmann::json::object();
        Network::apply();
    }
}

// Use in-memory settings so the test never reads or changes the user's proxy.
namespace Config {
    nlohmann::json& data() {
        static auto settings = nlohmann::json::object();
        return settings;
    }

    bool save() {
        ++saves;
        return true;
    }
}

int main() {
    I18n::set_locale("en-US");
    Notices::show({notice, {}, {}});

    resetConfig();
    check(Network::proxyMode() == Network::ProxyMode::None, "default mode is none");
    check(Network::proxyProtocol() == Network::ProxyProtocol::Http, "default protocol is http");
    check(!net::get_network_settings().use_system_proxy && net::get_network_settings().proxy.empty() && notices == 0,
          "default direct connection");

    // Switching to custom mode with an empty address stays direct without warning.
    Network::setProxyMode(Network::ProxyMode::Custom);
    check(Network::proxyMode() == Network::ProxyMode::Custom, "custom mode selected");
    check(net::effective_proxy().empty() && notices == 0, "empty custom address stays direct quietly");

    for (const char* address : {"127.0.0.1:1", "localhost:65535", "[::1]:7890", "[2001:db8::1]:443"}) {
        Network::setProxyAddress(address);
        check(Network::proxyAddress() == address && net::effective_proxy() == std::string("http://") + address,
              address);
    }

    // Switching protocol toggles between http:// and socks5h://.
    Network::setProxyProtocol(Network::ProxyProtocol::Socks5);
    check(Network::proxyProtocol() == Network::ProxyProtocol::Socks5, "switch to socks5");
    check(net::effective_proxy() == "socks5h://[2001:db8::1]:443", "socks5 uses remote DNS resolution");

    // Pasting a full scheme-prefixed URL automatically updates protocol and strips scheme.
    Network::setProxyAddress("  HTTP://127.0.0.1:7890/ \t");
    check(Network::proxyProtocol() == Network::ProxyProtocol::Http, "http:// prefix updates protocol");
    check(Network::proxyAddress() == "127.0.0.1:7890", "strip http:// scheme and trailing slash");
    check(net::effective_proxy() == "http://127.0.0.1:7890", "effective http proxy");

    Network::setProxyAddress("  SoCkS5://[::1]:1080/ \t");
    check(Network::proxyProtocol() == Network::ProxyProtocol::Socks5, "socks5:// prefix updates protocol");
    check(Network::proxyAddress() == "[::1]:1080", "strip socks5:// scheme");
    check(net::effective_proxy() == "socks5h://[::1]:1080", "resolve SOCKS5 hostnames via proxy");

    // Same host:port with a different scheme still updates protocol and saves.
    int before = saves;
    Network::setProxyAddress("http://[::1]:1080");
    check(saves == before + 1 && Network::proxyProtocol() == Network::ProxyProtocol::Http &&
                  net::effective_proxy() == "http://[::1]:1080",
          "scheme change with same address saves");
    Network::setProxyAddress("socks5h://[::1]:1080");
    check(Network::proxyProtocol() == Network::ProxyProtocol::Socks5 &&
                  net::effective_proxy() == "socks5h://[::1]:1080",
          "socks5h:// prefix maps to socks5");
    check(notices == 0, "valid addresses emit no notices");

    // Invalid addresses are rejected without saving.
    for (const char* address : {"host", "http://host", ":8080", "host:0", "host:65536", "host:abc", "ftp://host:80",
                                "https://host:443", "host:80/path", "host:80//", "a b:80", "a\vb:80", "[::1]",
                                "::1:80", "[::1:80", "[host]:80", "[a:b]:80", "[:::]:80", "http://[::1]:80?x"}) {
        int savesBefore = saves;
        int noticesBefore = notices;
        Network::setProxyAddress(address);
        check(notices == noticesBefore + 1 && saves == savesBefore, address);
    }
    Network::setProxyAddress("http://user@localhost:8080");
    check(lastNotice == I18n::tr("ui.settings.launcher.proxy_auth_in_address"), "guide user to credential fields");
    Network::setProxyAddress("user:pass@127.0.0.1:7890");
    check(lastNotice == I18n::tr("ui.settings.launcher.proxy_auth_in_address"), "reject bare userinfo in address");
    check(net::effective_proxy() == "socks5h://[::1]:1080", "retain previous proxy");

    // Optional proxy username & password (preserved across mode switches, not exposed in effective_proxy).
    Network::setProxyUsername("  alice  ");
    Network::setProxyPassword(" p@ss:word ");
    check(Network::proxyUsername() == "alice", "trim proxy username");
    check(Network::proxyPassword() == " p@ss:word ", "preserve spaces and special chars in proxy password");
    {
        auto applied = net::get_network_settings();
        check(applied.proxy == "socks5h://[::1]:1080" && applied.proxy_username == "alice" &&
                      applied.proxy_password == " p@ss:word ",
              "apply proxy credentials separately from URL");
        check(net::effective_proxy().find("alice") == std::string::npos &&
                      net::effective_proxy().find("p@ss") == std::string::npos,
              "credentials never appear in effective_proxy");
    }
    int authSaves = saves;
    Network::setProxyUsername("alice");
    Network::setProxyPassword(" p@ss:word ");
    check(saves == authSaves, "skip equivalent credential edits");

    Network::setProxyMode(Network::ProxyMode::System);
    {
        auto applied = net::get_network_settings();
        check(applied.proxy_username.empty() && applied.proxy_password.empty(),
              "system proxy never receives custom credentials");
    }
    Network::setProxyMode(Network::ProxyMode::Custom);
    {
        auto applied = net::get_network_settings();
        check(applied.proxy_username == "alice" && applied.proxy_password == " p@ss:word ",
              "restore custom credentials when returning to custom mode");
    }
    Network::setProxyUsername("   ");
    Network::setProxyPassword("");
    check(Network::proxyUsername().empty() && Network::proxyPassword().empty() &&
                  !Config::data().contains("proxyUsername") && !Config::data().contains("proxyPassword"),
          "clearing credentials removes config keys");
    {
        auto applied = net::get_network_settings();
        check(applied.proxy_username.empty() && applied.proxy_password.empty(), "cleared credentials applied");
    }

    // Skip equivalent edit.
    Config::data()["proxyAddress"] = "  localhost:8080/ ";
    Network::setProxyProtocol(Network::ProxyProtocol::Http);
    before = saves;
    Network::setProxyAddress("localhost:8080");
    check(saves == before && net::effective_proxy() == "http://localhost:8080", "skip equivalent edit");

    // Switching modes preserves custom proxy configuration.
    Network::setProxyMode(Network::ProxyMode::None);
    check(!net::get_network_settings().use_system_proxy && net::effective_proxy().empty(), "none mode connects direct");
    Network::setProxyMode(Network::ProxyMode::System);
    check(net::get_network_settings().use_system_proxy && net::get_network_settings().proxy.empty(),
          "system proxy takes precedence");
    Network::setProxyMode(Network::ProxyMode::Custom);
    check(!net::get_network_settings().use_system_proxy && net::effective_proxy() == "http://localhost:8080",
          "restore custom proxy");

    // Malformed saved address warns only when custom mode is active.
    Network::setProxyMode(Network::ProxyMode::System);
    int previous = notices;
    Config::data()["proxyAddress"] = "invalid";
    Network::apply();
    check(notices == previous, "ignore inactive malformed custom proxy");
    Network::setProxyMode(Network::ProxyMode::Custom);
    check(Network::proxyAddress().empty() && net::effective_proxy().empty(), "invalid saved proxy uses direct mode");
    check(notices == previous + 1 && lastNotice == I18n::tr("ui.settings.launcher.proxy_saved_invalid"),
          "warn when applying invalid custom address");
    Config::data()["proxyAddress"] = 80;
    Network::apply();
    check(notices == previous + 2 && net::effective_proxy().empty(), "invalid setting type");

    // Blank address clears custom proxy cleanly.
    Network::setProxyAddress("localhost:8080");
    previous = notices;
    Network::setProxyAddress(" \t ");
    check(Network::proxyAddress().empty() && net::effective_proxy().empty() && notices == previous,
          "blank clears custom proxy without error");

    // Legacy config migration (v0.8.1 systemProxy / manualProxy).
    resetConfig();
    Config::data()["systemProxy"] = true;
    Network::apply();
    check(Network::proxyMode() == Network::ProxyMode::System && net::get_network_settings().use_system_proxy,
          "migrate legacy systemProxy=true");

    resetConfig();
    Config::data()["systemProxy"] = false;
    Config::data()["manualProxy"] = "socks5://127.0.0.1:1080";
    Network::apply();
    check(Network::proxyMode() == Network::ProxyMode::Custom, "migrate legacy manualProxy to custom mode");
    check(Network::proxyProtocol() == Network::ProxyProtocol::Socks5, "infer socks5 from legacy manualProxy");
    check(Network::proxyAddress() == "127.0.0.1:1080", "strip scheme from legacy manualProxy");
    check(net::effective_proxy() == "socks5h://127.0.0.1:1080", "apply migrated legacy socks5 proxy");

    Network::setProxyProtocol(Network::ProxyProtocol::Http);
    check(Network::proxyProtocol() == Network::ProxyProtocol::Http &&
                  net::effective_proxy() == "http://127.0.0.1:1080",
          "changing protocol overrides migrated legacy scheme");

    return failures ? 1 : 0;
}
