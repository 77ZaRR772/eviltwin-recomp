#pragma once
#include <cstdint>
#include <random>
#include <vector>

#include "original/bfile.h"
#include "original/face.h"
#include "original/scene.h"

namespace et {
// Moves one face: moods, blinking and the lips while it speaks.
class FacePlayer {
public:
    FacePlayer(const original::Face& face, const original::Scene& scene);
    std::uint32_t uid() const { return face_.uid; }
    bool works() const { return !meshes_.empty(); }  // the model is in the scene

    void express(int mood);  // from 0. Orig: EvilTwin.exe 0x0042B660
    void blink(bool on) { blinks_ = on; }
    void speak(original::LipRecord lips);  // Orig: 0x00429370
    void hush();                           // Orig: 0x00429010
    bool speaking() const { return speaking_; }
    void step(float dt);
    void apply(original::Scene& scene) const;

    struct Picture { int column, row; };
    const std::vector<Picture>& pictures() const { return shown_; }  // per region
    int mood() const { return mood_; }

private:
    void show(std::size_t region, int column, int row);
    void sound(int index);
    void toward(int shape, float seconds, float dt);
    void shapeOf(int sound, float seconds, float dt);
    void updateLips(float dt);
    void updateBlink(float dt);

    original::Face face_;
    std::vector<Picture> shown_;
    int mood_ = -1, row_ = 0;  // row_: of the sound that is made now
    bool blinks_ = false, closed_ = false;
    float blinkIn_ = 0;
    std::minstd_rand random_{1};
    struct Going { int shape; float left; };
    std::vector<Going> going_;  // shapes of a mood
    // Lips
    struct Key { int frame, sound; };
    std::vector<Key> rows_, shapes_;
    bool speaking_ = false;
    int rate_ = 30;
    float time_ = 0;
    int rowKey_ = -1;
    // Where the points around the mouth are now, by index in the file.
    struct Moved { std::uint32_t index; Vec3 position; };
    std::vector<Moved> moved_;
    struct Spot { int vertex, which; float u, v; };  // which: in moved_ or a region
    struct Part { int mesh; std::vector<Spot> points, texts; };
    std::vector<Part> meshes_;
};
}  // namespace et
