#pragma once
// The worker threads.
//
// One pool for the whole program, sized to the machine: a core is left for
// the main thread, which owns the window and every OpenGL call, and the
// rest take whatever can run beside it - building the city's chunks as the
// viewer flies into them, gathering the traffic for the frame while the
// main thread gathers the buildings, and the fires, the services and the
// wall's machinery while the traffic is simulated.
//
// On two cores that is one worker beside the main thread; on four, three;
// on six, five. The work is not pinned to particular threads: whichever is
// free takes the next job, which keeps every core busy when one kind of
// work is heavy and another is idle.

#include <condition_variable>
#include <deque>
#include <functional>
#include <future>
#include <mutex>
#include <thread>
#include <vector>

namespace mc {

// The machine's physical cores (not its hardware threads): what a heavy setting may be sized to. At least 1.
int physicalCores();

class JobPool {
public:
    static JobPool& instance();

    // `workers` <= 0 sizes the pool from the hardware: one fewer than the
    // cores, at least one, at most seven.
    void start(int workers = 0);
    void stop();
    int workers() const { return static_cast<int>(threads_.size()); }

    // Runs `fn` on a worker. With no workers it runs here and now, so the
    // callers never need a second path. `urgent` work - what this frame is
    // waiting for - goes ahead of everything queued, the chunks being built
    // in the background included.
    std::future<void> submit(std::function<void()> fn, bool urgent = false);

    ~JobPool() { stop(); }

private:
    JobPool() = default;
    void run();

    std::vector<std::thread> threads_;
    std::deque<std::packaged_task<void()>> queue_;
    std::mutex mutex_;
    std::condition_variable wake_;
    bool stopping_ = false;
};


// Runs fn(i) for every i in [0, n) on all the machine's hardware threads at once - the calling thread among them - and returns when every one is done. For
// the start-up's heavy stages (the skyline, the traffic's designs), which the world waits for: not the pool, which is sized to leave room for the frame. `onCaller`,
// if given, runs on the calling thread between its own items (the loading screen's pulse: only that thread may draw). The items must not share what they write.
void parallelFor(int n, const std::function<void(int)>& fn, const std::function<void()>& onCaller = {});

}  // namespace mc
