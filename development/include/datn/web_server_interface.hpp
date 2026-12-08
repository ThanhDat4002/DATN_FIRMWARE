#pragma once

#include <optional>
#include <string>

namespace datn {

class WebServerInterface {
public:
    virtual ~WebServerInterface() = default;
    virtual void start() = 0;
    virtual void stop() = 0;
    virtual bool is_running() const = 0;
    virtual std::optional<std::string> bound_url() const = 0;
};

}  // namespace datn
