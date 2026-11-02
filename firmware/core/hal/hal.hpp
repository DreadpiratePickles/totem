#pragma once
// Hardware abstraction layer: pure interfaces, no bus dependency, standard library only.
#include <cstdint>
#include <optional>

namespace totem {

// Screen-space point. Shared by ITouch here and by UiEvent (Task 8); defined only here.
struct Point {
    int x;
    int y;
};

namespace hal {

class IClock {
public:
    virtual ~IClock() = default;
    virtual uint64_t now_ms() = 0;
};

class IDisplay {
public:
    virtual ~IDisplay() = default;
    virtual int width() = 0;
    virtual int height() = 0;
    // Copy an RGB565 rectangle (w*h pixels, row-major) to the panel at (x, y).
    virtual void flush(const uint16_t* px, int x, int y, int w, int h) = 0;
};

class ITouch {
public:
    virtual ~ITouch() = default;
    virtual std::optional<Point> poll() = 0;
};

class ICrown {
public:
    virtual ~ICrown() = default;
    // Rotation accumulated since the last call; resets to 0.
    virtual int takeDelta() = 0;
    // True if a press occurred since the last call; clears it.
    virtual bool takePressed() = 0;
};

class IHaptics {
public:
    virtual ~IHaptics() = default;
    virtual void buzz(uint8_t effect) = 0;
};

class IBoard {
public:
    virtual ~IBoard() = default;
    virtual IClock& clock() = 0;
    virtual IDisplay& display() = 0;
    virtual ITouch& touch() = 0;
    virtual ICrown& crown() = 0;
    virtual IHaptics& haptics() = 0;
};

}  // namespace hal
}  // namespace totem
