#include "platform/platform.h"

#include <shobjidl.h>

#include <algorithm>
#include <fstream>
#include <cmath>
#include <stdexcept>
#include <utility>

#include "game/camera.h"

namespace et {
Platform::Platform(const VideoSettings& v, bool hidden) {
    SDL_SetHint(SDL_HINT_WINDOWS_DPI_AWARENESS, "permonitorv2");
    SDL_SetHint(SDL_HINT_GAMECONTROLLER_USE_BUTTON_LABELS, "0");  // by position
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMECONTROLLER) != 0) throw std::runtime_error(SDL_GetError());
    SDL_DisplayMode desktop{};
    SDL_GetDesktopDisplayMode(0, &desktop);
    const bool full = v.fullscreen && !hidden;
    const int w = v.width ? v.width : full ? desktop.w : desktop.w * 3 / 4;
    const int h = v.height ? v.height : full ? desktop.h : desktop.h * 3 / 4;
    Uint32 flags = SDL_WINDOW_RESIZABLE;
    if (full) flags |= v.width && v.height ? SDL_WINDOW_FULLSCREEN : SDL_WINDOW_FULLSCREEN_DESKTOP;
    window_ = SDL_CreateWindow("Evil Twin Modern", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                               std::max(w, 320), std::max(h, 240), flags);
    if (!window_) throw std::runtime_error(SDL_GetError());
    openPad();
    if (!hidden) captureMouse(true);
}
Platform::~Platform() {
    if (pad_) SDL_GameControllerClose(pad_);
    if (window_) SDL_DestroyWindow(window_);
    SDL_Quit();
}
void Platform::drawableSize(int& w, int& h) const { SDL_GetWindowSizeInPixels(window_, &w, &h); }
std::vector<std::pair<int, int>> Platform::resolutions() const {
    std::vector<std::pair<int, int>> out;
    const int display = std::max(SDL_GetWindowDisplayIndex(window_), 0);
    for (int i = 0; i < SDL_GetNumDisplayModes(display); ++i) {
        SDL_DisplayMode m{};
        if (SDL_GetDisplayMode(display, i, &m) == 0 && m.w >= 1280 && m.h >= 720) out.emplace_back(m.w, m.h);
    }
    std::sort(out.begin(), out.end());
    out.erase(std::unique(out.begin(), out.end()), out.end());
    return out;
}
void Platform::setVideo(const VideoSettings& v) {
    SDL_DisplayMode desktop{};
    SDL_GetDesktopDisplayMode(std::max(SDL_GetWindowDisplayIndex(window_), 0), &desktop);
    SDL_SetWindowFullscreen(window_, 0);
    if (v.fullscreen && v.width && v.height) {
        SDL_DisplayMode wanted = desktop;
        wanted.w = v.width;
        wanted.h = v.height;
        SDL_SetWindowSize(window_, v.width, v.height);
        SDL_SetWindowDisplayMode(window_, &wanted);
        SDL_SetWindowFullscreen(window_, SDL_WINDOW_FULLSCREEN);
    } else if (v.fullscreen) {
        SDL_SetWindowFullscreen(window_, SDL_WINDOW_FULLSCREEN_DESKTOP);
    } else {
        SDL_SetWindowSize(window_, v.width ? v.width : desktop.w * 3 / 4, v.height ? v.height : desktop.h * 3 / 4);
        SDL_SetWindowPosition(window_, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
    }
}
void Platform::captureMouse(bool on) {
    captured_ = on;
    SDL_SetRelativeMouseMode(on ? SDL_TRUE : SDL_FALSE);
    SDL_GetRelativeMouseState(nullptr, nullptr);  // drop motion gathered meanwhile
}
void Platform::toggleFullscreen() {
    const bool full = SDL_GetWindowFlags(window_) & SDL_WINDOW_FULLSCREEN_DESKTOP;
    SDL_SetWindowFullscreen(window_, full ? 0 : SDL_WINDOW_FULLSCREEN_DESKTOP);
}
void Platform::openPad() {
    for (int i = 0; i < SDL_NumJoysticks() && !pad_; ++i)
        if (SDL_IsGameController(i)) pad_ = SDL_GameControllerOpen(i);
}

void Platform::rumble(float strength, float seconds) {
    const auto k = Uint16(std::clamp(strength, 0.0f, 1.0f) * 65535);
    if (pad_) SDL_GameControllerRumble(pad_, k, k, Uint32(seconds * 1000));
}

InputFrame Platform::poll(const CameraSettings& c, bool menu) {
    InputFrame in;
    if (menu && captured_) captureMouse(false);
    if (!menu && !captured_ && (SDL_GetWindowFlags(window_) & SDL_WINDOW_INPUT_FOCUS)) captureMouse(true);
    const auto pointer = [&](int x, int y) {
        int ww = 1, wh = 1, w = 1, h = 1;
        SDL_GetWindowSize(window_, &ww, &wh);
        drawableSize(w, h);
        in.pointerMoved = true;
        in.pointerX = float(x) * float(w) / float(std::max(ww, 1));
        in.pointerY = float(y) * float(h) / float(std::max(wh, 1));
    };
    for (SDL_Event e; SDL_PollEvent(&e);) {
        switch (e.type) {
            case SDL_QUIT: in.quit = true; break;
            case SDL_KEYDOWN:
                if (e.key.repeat) break;
                switch (e.key.keysym.scancode) {
                    case SDL_SCANCODE_ESCAPE: (menu ? in.menuBack : in.menuPressed) = true; break;
                    case SDL_SCANCODE_SPACE: in.jumpPressed = in.menuAccept = true; break;
                    case SDL_SCANCODE_UP: in.menuMove = -1; break;
                    case SDL_SCANCODE_DOWN: in.menuMove = 1; break;
                    case SDL_SCANCODE_F: case SDL_SCANCODE_TAB: in.lockPressed = true; break;
                    case SDL_SCANCODE_T: in.transformPressed = true; break;
                    case SDL_SCANCODE_Q: in.weapon = 1; break;
                    case SDL_SCANCODE_C: in.dropPressed = true; break;
                    case SDL_SCANCODE_N: in.notebookPressed = true; break;
                    case SDL_SCANCODE_I: in.inventoryPressed = true; break;
                    case SDL_SCANCODE_M: in.mapPressed = true; break;
                    case SDL_SCANCODE_F6: in.savePressed = true; break;
                    case SDL_SCANCODE_F5: in.reload = true; break;
                    case SDL_SCANCODE_PAGEDOWN: in.changeLevel = 1; break;
                    case SDL_SCANCODE_PAGEUP: in.changeLevel = -1; break;
                    case SDL_SCANCODE_HOME: in.nextSpawn = true; break;
                    case SDL_SCANCODE_F11: toggleFullscreen(); break;
                    case SDL_SCANCODE_RETURN: if (e.key.keysym.mod & KMOD_ALT) toggleFullscreen(); else in.menuAccept = true; break;
                    default: break;
                }
                break;
            case SDL_MOUSEMOTION:
                if (captured_) { in.mouseX += float(e.motion.xrel); in.mouseY += float(e.motion.yrel); }
                else if (menu) pointer(e.motion.x, e.motion.y);
                break;
            case SDL_MOUSEBUTTONDOWN:
                if (menu && e.button.button == SDL_BUTTON_LEFT) {
                    pointer(e.button.x, e.button.y);
                    in.menuAccept = true;
                } else if (!menu && !captured_) captureMouse(true);
                else if (!menu && e.button.button == SDL_BUTTON_MIDDLE) in.lockPressed = true;
                break;
            case SDL_MOUSEWHEEL: if (e.wheel.y) in.weapon = e.wheel.y > 0 ? -1 : 1; break;
            case SDL_WINDOWEVENT:
                if (e.window.event == SDL_WINDOWEVENT_FOCUS_LOST && captured_) captureMouse(false);
                break;
            case SDL_CONTROLLERBUTTONUP:  // View on its own opens the inventory; with the D-pad it travels
                if (e.cbutton.button == SDL_CONTROLLER_BUTTON_BACK && !std::exchange(travelled_, false)) in.inventoryPressed = true;
                break;
            case SDL_CONTROLLERBUTTONDOWN:
                if (e.cbutton.button == SDL_CONTROLLER_BUTTON_BACK) travelled_ = false;
                switch (e.cbutton.button) {
                    case SDL_CONTROLLER_BUTTON_A: in.jumpPressed = in.menuAccept = true; break;
                    case SDL_CONTROLLER_BUTTON_B: in.dropPressed = in.menuBack = true; break;
                    case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER: in.lockPressed = true; break;
                    case SDL_CONTROLLER_BUTTON_Y: in.transformPressed = true; break;
                    case SDL_CONTROLLER_BUTTON_RIGHTSTICK: in.notebookPressed = true; break;
                    case SDL_CONTROLLER_BUTTON_START: (menu ? in.menuBack : in.menuPressed) = true; break;
                    case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: in.weapon = 1; break;
                    case SDL_CONTROLLER_BUTTON_DPAD_LEFT: in.weapon = -1; break;
                    case SDL_CONTROLLER_BUTTON_DPAD_UP: in.menuMove = -1; break;
                    case SDL_CONTROLLER_BUTTON_DPAD_DOWN: in.menuMove = 1; break;
                    default: break;
                }
                // With the View button held the D-pad travels through the game.
                if (pad_ && !menu && SDL_GameControllerGetButton(pad_, SDL_CONTROLLER_BUTTON_BACK)) {
                    in.changeLevel = std::exchange(in.weapon, 0);
                    in.nextSpawn = std::exchange(in.menuMove, 0) < 0;
                    travelled_ |= in.changeLevel || in.nextSpawn;
                }
                break;
            case SDL_CONTROLLERDEVICEADDED: openPad(); break;
            case SDL_CONTROLLERDEVICEREMOVED:
                if (pad_ && e.cdevice.which == SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(pad_))) {
                    SDL_GameControllerClose(pad_);
                    pad_ = nullptr;
                    openPad();
                }
                break;
            default: break;
        }
    }

    const Uint8* k = SDL_GetKeyboardState(nullptr);
    const Uint32 mouse = captured_ ? SDL_GetMouseState(nullptr, nullptr) : 0;
    in.moveX = float(k[SDL_SCANCODE_D] - k[SDL_SCANCODE_A]);
    in.moveY = float(k[SDL_SCANCODE_W] - k[SDL_SCANCODE_S]);
    in.chargeHeld = k[SDL_SCANCODE_LSHIFT];
    in.jumpHeld = k[SDL_SCANCODE_SPACE];
    in.grabHeld = k[SDL_SCANCODE_E];
    in.aimHeld = mouse & SDL_BUTTON_RMASK;
    in.fireHeld = mouse & SDL_BUTTON_LMASK;
    if (pad_) {
        const auto axis = [&](SDL_GameControllerAxis a) {
            return std::clamp(float(SDL_GameControllerGetAxis(pad_, a)) / 32767.0f, -1.0f, 1.0f);
        };
        const auto button = [&](SDL_GameControllerButton b) { return SDL_GameControllerGetButton(pad_, b) != 0; };
        float x = axis(SDL_CONTROLLER_AXIS_LEFTX), y = -axis(SDL_CONTROLLER_AXIS_LEFTY);
        shapeStick(x, y, c.stickDeadzone, 1.0f);
        in.moveX += x;
        in.moveY += y;
        in.lookX = axis(SDL_CONTROLLER_AXIS_RIGHTX);
        in.lookY = -axis(SDL_CONTROLLER_AXIS_RIGHTY);
        shapeStick(in.lookX, in.lookY, c.stickDeadzone, c.stickCurve);
        const bool tilted = std::fabs(y) > 0.6f;
        if (menu && tilted && !stickMoved_) in.menuMove = y > 0 ? -1 : 1;
        stickMoved_ = tilted;
        in.chargeHeld |= button(SDL_CONTROLLER_BUTTON_X);
        in.jumpHeld |= button(SDL_CONTROLLER_BUTTON_A);
        in.grabHeld |= button(SDL_CONTROLLER_BUTTON_LEFTSHOULDER);
        in.aimHeld |= axis(SDL_CONTROLLER_AXIS_TRIGGERLEFT) > 0.3f;
        in.fireHeld |= axis(SDL_CONTROLLER_AXIS_TRIGGERRIGHT) > 0.3f;
    }
    const float l = std::sqrt(in.moveX * in.moveX + in.moveY * in.moveY);
    if (l > 1) { in.moveX /= l; in.moveY /= l; }
    return in;
}

Audio::Audio(const Settings& s, bool offline) {
    applySettings(s);
    // A missing audio device must not stop the game.
    if (offline || SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) return;
    SDL_AudioSpec want{};
    want.freq = 48000;
    want.format = AUDIO_F32SYS;
    want.channels = 2;
    want.samples = 512;
    want.callback = callback;
    want.userdata = this;
    SDL_AudioSpec got{};
    device_ = SDL_OpenAudioDevice(nullptr, 0, &want, &got, SDL_AUDIO_ALLOW_FREQUENCY_CHANGE);
    if (!device_) return;
    mixer_.setRate(got.freq);
    SDL_PauseAudioDevice(device_, 0);
}
Audio::~Audio() { if (device_) SDL_CloseAudioDevice(device_); }

void Audio::applySettings(const Settings& s) {
    mixer_.setVolumes(s.masterVolume, {s.effectsVolume, s.speechVolume, s.musicVolume});
}
void SDLCALL Audio::callback(void* user, Uint8* out, int bytes) {
    static_cast<Audio*>(user)->mixer_.mix(reinterpret_cast<float*>(out), std::size_t(bytes) / (2 * sizeof(float)));
}
void Audio::advance(double seconds) {
    if (device_) return;
    due_ += std::min(seconds, 0.25) * mixer_.rate();
    const std::size_t frames = std::size_t(due_);
    due_ -= double(frames);
    if (frames == 0) return;
    buffer_.resize(frames * 2);
    mixer_.mix(buffer_.data(), frames);
    if (recording_) recorded_.insert(recorded_.end(), buffer_.begin(), buffer_.end());
}
bool Audio::saveRecording(const std::filesystem::path& file) const {
    std::ofstream out(file, std::ios::binary | std::ios::trunc);
    const auto word = [&](std::uint32_t v, int bytes) {
        for (int i = 0; i < bytes; ++i) out.put(char(v >> (8 * i)));
    };
    const std::uint32_t size = std::uint32_t(recorded_.size() * 2), rate = std::uint32_t(mixer_.rate());
    out << "RIFF"; word(36 + size, 4); out << "WAVEfmt ";
    word(16, 4); word(1, 2); word(2, 2); word(rate, 4); word(rate * 4, 4); word(4, 2); word(16, 2);
    out << "data"; word(size, 4);
    for (const float f : recorded_) word(std::uint32_t(std::int32_t(std::clamp(f, -1.0f, 1.0f) * 32767)), 2);
    return bool(out);
}
std::filesystem::path askFolder(const wchar_t* title) {
    std::filesystem::path chosen;
    const HRESULT ready = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    IFileOpenDialog* dialog = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog)))) {
        DWORD options = 0;
        dialog->GetOptions(&options);
        dialog->SetOptions(options | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM);
        dialog->SetTitle(title);
        IShellItem* item = nullptr;
        if (dialog->Show(nullptr) == S_OK && SUCCEEDED(dialog->GetResult(&item))) {
            PWSTR name = nullptr;
            if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &name))) {
                chosen = name;
                CoTaskMemFree(name);
            }
            item->Release();
        }
        dialog->Release();
    }
    if (SUCCEEDED(ready)) CoUninitialize();
    return chosen;
}
}  // namespace et
