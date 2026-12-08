#pragma once

#include <map>
#include <string>

namespace datn {

enum class LedColor {
    Red,
    Green,
};

inline std::string to_string(LedColor color) {
    return color == LedColor::Red ? "red" : "green";
}

class ButtonInterface {
public:
    virtual ~ButtonInterface() = default;
    virtual bool is_pressed() const = 0;
};

class LedInterface {
public:
    virtual ~LedInterface() = default;
    virtual void set_led(LedColor color, bool on) = 0;
    virtual bool get_led(LedColor color) const = 0;
    virtual std::map<LedColor, bool> get_all_leds() const = 0;

    virtual void all_off() {
        set_led(LedColor::Red, false);
        set_led(LedColor::Green, false);
    }
};

class HardwarePlatform {
public:
    virtual ~HardwarePlatform() = default;
    virtual ButtonInterface& button() = 0;
    virtual const ButtonInterface& button() const = 0;
    virtual LedInterface& leds() = 0;
    virtual const LedInterface& leds() const = 0;
    virtual void initialize() = 0;
    virtual void cleanup() = 0;
    virtual std::string describe() const = 0;
};

}  // namespace datn
