#include "Scaling.h"

namespace {
    Scaling::Mode g_mode = Scaling::Mode::Pixel;

    // Reference window size that "100% scale" was designed around.
    // Proportional mode scales relative to this baseline.
    const int REFERENCE_WIDTH = 1920;
    const int REFERENCE_HEIGHT = 1080;
}

namespace Scaling {

    void setMode(Mode mode) {
        g_mode = mode;
    }

    Mode getMode() {
        return g_mode;
    }

    void toggleMode() {
        g_mode = (g_mode == Mode::Pixel) ? Mode::Proportional : Mode::Pixel;
    }

    float getScaleFactor(int windowWidth, int windowHeight) {
        if (g_mode == Mode::Pixel) {
            return 1.0f;
        }

        // Proportional: scale relative to how the current window compares
        // to the reference resolution. Using the smaller of the two axes
        // keeps aspect ratio consistent instead of stretching entities.
        float scaleX = (float)windowWidth / (float)REFERENCE_WIDTH;
        float scaleY = (float)windowHeight / (float)REFERENCE_HEIGHT;
        return (scaleX < scaleY) ? scaleX : scaleY;
    }

}
