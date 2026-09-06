#pragma once

// (581-required) Handles the two rendering scale modes:
//   - Pixel:      entities always draw at their exact width/height, in pixels,
//                 regardless of window size.
//   - Proportional: entities draw at a percentage of the current window size,
//                 so they appear to "scale" as the window is resized.
namespace Scaling {

    enum class Mode {
        Pixel,
        Proportional
    };

    // Switches to the given mode.
    void setMode(Mode mode);

    // Returns the currently active mode.
    Mode getMode();

    // Flips between Pixel and Proportional. Call this from a key-press check
    // in the input system (see main.cpp for the Tab-key example).
    void toggleMode();

    // Given an entity's base pixel width/height and the current window size,
    // returns the scale factor that should be applied when rendering.
    //   - In Pixel mode, this is always 1.0 (draw at exact size).
    //   - In Proportional mode, this scales relative to a reference window
    //     size, so entities appear as a consistent percentage of the window.
    float getScaleFactor(int windowWidth, int windowHeight);

}
