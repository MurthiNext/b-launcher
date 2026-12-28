#pragma once

#include <string>

namespace Network {

    bool systemProxy();
    void setSystemProxy(bool on);
    std::string manualProxy();
    void setManualProxy(const std::string& value);
    bool offlineLaunch();
    void setOfflineLaunch(bool on);
    void apply();
}
