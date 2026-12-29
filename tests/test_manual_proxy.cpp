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
    Network::apply();
    check(net::get_network_settings().proxy.empty() && notices == 0, "no saved proxy");

    for (const char* address : {"127.0.0.1:1", "localhost:65535", "[::1]:7890", "HTTP://host:80",
                                "https://[2001:db8::1]:443", "socks5h://localhost:1080"}) {
        Network::setManualProxy(address);
        check(Network::manualProxy() == address && net::effective_proxy() == address, address);
    }
    Network::setManualProxy("  SoCkS5://[::1]:1080/ \t");
    check(Network::manualProxy() == "SoCkS5://[::1]:1080", "normalize without changing scheme case");
    check(net::effective_proxy() == "socks5h://[::1]:1080", "resolve SOCKS5 hostnames via proxy");
    check(notices == 0, "valid addresses");

    for (const char* address : {"host", "http://host", ":8080", "host:0", "host:65536", "host:abc", "ftp://host:80",
                                "host:80/path", "host:80//", "a b:80", "a\vb:80", "[::1]", "::1:80", "[::1:80",
                                "[host]:80", "[a:b]:80", "[:::]:80", "http://[::1]:80?x"}) {
        int before = saves;
        int previous = notices;
        Network::setManualProxy(address);
        check(notices == previous + 1 && saves == before, address);
    }
    Network::setManualProxy("http://user@localhost:8080");
    check(lastNotice == I18n::tr("ui.settings.launcher.manual_proxy_auth"), "explain unsupported authentication");
    check(net::effective_proxy() == "socks5h://[::1]:1080", "retain previous proxy");

    Config::data()["manualProxy"] = "  http://localhost:8080/ ";
    Network::apply();
    int before = saves;
    Network::setManualProxy("http://localhost:8080");
    check(saves == before && net::effective_proxy() == "http://localhost:8080", "skip equivalent edit");
    Network::setSystemProxy(true);
    check(net::get_network_settings().proxy.empty(), "system proxy takes precedence");
    Network::setSystemProxy(false);
    check(net::effective_proxy() == "http://localhost:8080", "restore manual proxy");

    Network::setSystemProxy(true);
    int previous = notices;
    Config::data()["manualProxy"] = "invalid";
    Network::apply();
    check(notices == previous, "ignore inactive manual proxy");
    Network::setSystemProxy(false);
    check(Network::manualProxy().empty() && net::effective_proxy().empty(), "invalid saved proxy uses direct mode");
    check(notices == previous + 1 && lastNotice == I18n::tr("ui.settings.launcher.manual_proxy_ignored"),
          "warn only when applying invalid settings");
    Config::data()["manualProxy"] = 80;
    Network::apply();
    check(notices == previous + 2 && net::effective_proxy().empty(), "invalid setting type");
    Network::setManualProxy("localhost:8080");
    previous = notices;
    Network::setManualProxy(" \t ");
    check(net::effective_proxy().empty() && notices == previous, "blank explicitly selects direct mode");
    return failures ? 1 : 0;
}
