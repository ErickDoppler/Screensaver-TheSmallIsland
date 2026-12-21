// The Small Island: the world inside the capital ship, as the screen saver draws and moves it.
//
// A World has everything: the ship, the lake, the island, the worm, the duck, and the camera with its film. The program (main.cpp) gives it the
// keys and the headset, and asks for pictures, one per eye.
#pragma once

#include <memory>

#include "core/mathx.hpp"
#include "gfx/gl.hpp"

namespace island {

// What looks: where, which way, and the four tangents of its frustum (the headset's are not symmetric).
struct Eye {
    mc::Basis basis;
    mc::Vec3 at;
    // In a headset the eye is `anchor` (the camera, a number that is the same for a while) plus `head` (a few metres at most, exact): the picture is
    // worked out from the two apart, because as one float at five kilometres out the eye moves in steps of half a millimetre, and a wall a hand away shivers by pixels.
    mc::Vec3 anchor{0.0f, 0.0f, 0.0f}, head{0.0f, 0.0f, 0.0f};
    bool split = false;
    float left = -1.0f, right = 1.0f, down = -1.0f, up = 1.0f;
};

enum class Mode { Film, Duck, Free };

// What the hands do, this frame.
struct Input {
    mc::Vec3 move{0.0f, 0.0f, 0.0f};   // right, up, forward: -1 .. 1 (the keys and the stick together)
    float lookX = 0.0f, lookY = 0.0f;  // the mouse, in pixels, already divided by the zoom
    bool fast = false;                 // Shift, or the grip
    mc::Vec3 gaze{0.0f, 0.0f, -1.0f};  // where the headset's wearer looks, for flying where one looks
    bool touched = false;              // any key or stick or mouse: keeps the idle count at nought
};

class World {
public:
    World();
    ~World();
    bool start();   // with a GL context: builds the ship, the lake, the island, the worm
    void stop();

    // Time goes on by `dt` seconds (already multiplied by J's ten).
    void advance(float dt, const Input& in, float speedTimes);

    // A picture from `eye` into `framebuffer` (0 is the window), `w` by `h`; `fade` 0 is black.
    void draw(const Eye& eye, int w, int h, unsigned framebuffer, float fade);
    // The window's own eye, from the camera as it is; `zoom` narrows it.
    Eye eye(float aspect, float zoom) const;
    // The wheel in the duck view: the camera behind the duck goes out (up to forty times as far) or in.
    void dolly(float wheel);

    Mode mode() const;
    int camera() const;      // the held camera's number as the keys know it (1 duck, 2..9 and 0 the places); -1: the film, or by hand
    bool held() const;       // a camera that stays where it was chosen
    void choose(int key);    // 1 the duck, 2..9 and 0 a place
    void toFilm();           // back to the film, through the dark
    void seize();            // the camera by hand, from where it is
    float lit() const;       // 0 dark .. 1 as it is (a cut's and a leaving's)
    bool idle() const;       // nothing touched for half a minute in a camera that is not the film's
    const char* place() const;
    void fly(mc::Vec3 at, float yawDegrees, float pitchDegrees);   // (development) the camera by hand, put there
    void dumpWorm(const char* path) const;   // (development)
    void worksCost() const;                  // (development)
    void restScene(int mode);   // (development) the worm as it lies at rest, alone: with a grid at the water's level (or none)
    void studio();   // (development) with nothing but a plane
    void showcase(float jaw);   // (development) the worm held still in the air, for looking at
    void wake();   // (development) the worm is stirred at once
    void simulateWorm(const char* path, float seconds, float lureX, float lureZ);   // (development) the whole attack, no picture: numbers
    void jumpTo(double seconds);   // (development) the film's clock

    // The camera, as the headset's room is put on it.
    mc::Vec3 cameraAt() const;
    mc::Basis cameraBasis() const;
    float cameraFov() const;
    float duckHeading() const;   // the way the duck faces, to turn the headset's room with it
    mc::Vec3 duckAt() const;
    void putDuck(float x, float z, float heading);   // (development)
    float speed() const;         // what is flown or swum, m/s (log)
    void slower();
    void faster();
    void nextTwoHours();         // F: the sky's clock two hours on, fast
    void setHour(float hour);    // (development) the sky's clock set at once
    void log() const;

private:
    struct Impl;
    std::unique_ptr<Impl> p_;
};

}  // namespace island
