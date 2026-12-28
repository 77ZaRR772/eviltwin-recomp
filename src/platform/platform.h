#pragma once
#include <SDL.h>

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include "core/mixer.h"
#include "core/settings.h"

namespace et {
struct InputFrame {
    float moveX = 0, moveY = 0;   // right, forward
    float mouseX = 0, mouseY = 0, lookX = 0, lookY = 0;
    bool jumpPressed = false, dropPressed = false;  // edges since last frame
    bool jumpHeld = false, grabHeld = false, aimHeld = false, fireHeld = false;
    bool lockPressed = false, savePressed = false;
    bool transformPressed = false, chargeHeld = false;
    int weapon = 0;             // -1 previous, 1 next kind of ammunition
    bool notebookPressed = false;
    bool inventoryPressed = false, mapPressed = false;
    bool menuPressed = false;   // opens and closes the menu
    int menuMove = 0;           // -1 up, 1 down
    bool menuAccept = false, menuBack = false;
    bool pointerMoved = false;  // while the mouse is free: its place in pixels
    float pointerX = 0, pointerY = 0;
    bool reload = false, quit = false;
    int changeLevel = 0;     // -1 previous, 1 next
    bool nextSpawn = false;  // to the next starting point of the level
};

class Platform {
public:
    Platform(const VideoSettings& v, bool hidden);
    ~Platform();
    Platform(const Platform&) = delete;
    Platform& operator=(const Platform&) = delete;

    // `menu`: the mouse points instead of turning the camera.
    InputFrame poll(const CameraSettings& c, bool menu);
    void rumble(float strength, float seconds);
    SDL_Window* window() const { return window_; }
    void drawableSize(int& w, int& h) const;
    void setVideo(const VideoSettings& v);  // window or full screen, and its size
    // The sizes the screen can show, from 1280 x 720 on, the smallest first.
    std::vector<std::pair<int, int>> resolutions() const;

private:
    void toggleFullscreen();
    void captureMouse(bool on);
    void openPad();
    SDL_Window* window_ = nullptr;
    SDL_GameController* pad_ = nullptr;
    bool captured_ = false;
    bool stickMoved_ = false;
    bool travelled_ = false;  // View was used together with the D-pad
};

// Lets the player point out a folder; empty when cancelled.
std::filesystem::path askFolder(const wchar_t* title);

// Sends what the mixer makes to the sound card. Without one, or when `offline`,
// advance() keeps the sounds going, so that what waits for them goes on.
class Audio {
public:
    explicit Audio(const Settings& s, bool offline = false);
    ~Audio();
    Audio(const Audio&) = delete;
    Audio& operator=(const Audio&) = delete;
    Mixer& mixer() { return mixer_; }
    void applySettings(const Settings& s);
    void advance(double seconds);                          // call every frame
    void record() { recording_ = true; }                   // keep what advance() mixes
    bool saveRecording(const std::filesystem::path& file) const;  // as WAV
    bool hasDevice() const { return device_ != 0; }

private:
    static void SDLCALL callback(void* self, Uint8* out, int bytes);
    Mixer mixer_;
    SDL_AudioDeviceID device_ = 0;
    double due_ = 0;
    bool recording_ = false;
    std::vector<float> buffer_, recorded_;
};
}  // namespace et
