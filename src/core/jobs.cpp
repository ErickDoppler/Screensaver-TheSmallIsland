#include "core/jobs.hpp"

#include <algorithm>
#include <atomic>

#include "core/log.hpp"

#ifdef _WIN32
#include <windows.h>
#endif

namespace mc {

int physicalCores() {
    static const int cores = [] {
        int n = 0;
#ifdef _WIN32
        DWORD bytes = 0;
        GetLogicalProcessorInformation(nullptr, &bytes);
        if (bytes > 0) {
            std::vector<SYSTEM_LOGICAL_PROCESSOR_INFORMATION> info(bytes / sizeof(SYSTEM_LOGICAL_PROCESSOR_INFORMATION));
            if (GetLogicalProcessorInformation(info.data(), &bytes)) {
                for (const SYSTEM_LOGICAL_PROCESSOR_INFORMATION& i : info) {
                    if (i.Relationship == RelationProcessorCore) ++n;
                }
            }
        }
#endif
        // Elsewhere, or when the system will not say: half the hardware threads (two to a core is the common case).
        if (n <= 0) n = std::max(1, static_cast<int>(std::thread::hardware_concurrency()) / 2);
        return n;
    }();
    return cores;
}

JobPool& JobPool::instance() {
    static JobPool pool;
    return pool;
}

void JobPool::start(int workers) {
    stop();
    if (workers <= 0) {
        int cores = static_cast<int>(std::thread::hardware_concurrency());
        workers = std::clamp(cores - 1, 1, 15);   // (up to fifteen: the start builds the streets round the player on all of them; in flight City::update keeps to the five it always had)
    }
    stopping_ = false;
    for (int i = 0; i < workers; ++i) threads_.emplace_back([this] { run(); });
    logMessage("threads: %d physical cores, %d hardware threads, main thread plus %d workers", physicalCores(),
               static_cast<int>(std::thread::hardware_concurrency()), workers);
}

void JobPool::stop() {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        stopping_ = true;
    }
    wake_.notify_all();
    for (std::thread& t : threads_) {
        if (t.joinable()) t.join();
    }
    threads_.clear();
    // Anything still queued runs now rather than leaving a caller waiting
    // on a future that will never be ready.
    while (!queue_.empty()) {
        std::packaged_task<void()> task = std::move(queue_.front());
        queue_.pop_front();
        task();
    }
}

std::future<void> JobPool::submit(std::function<void()> fn, bool urgent) {
    std::packaged_task<void()> task(std::move(fn));
    std::future<void> done = task.get_future();
    if (threads_.empty()) {
        task();
        return done;
    }
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (urgent) {
            queue_.push_front(std::move(task));
        } else {
            queue_.push_back(std::move(task));
        }
    }
    wake_.notify_one();
    return done;
}

void JobPool::run() {
    for (;;) {
        std::packaged_task<void()> task;
        {
            std::unique_lock<std::mutex> lock(mutex_);
            wake_.wait(lock, [this] { return stopping_ || !queue_.empty(); });
            if (stopping_ && queue_.empty()) return;
            task = std::move(queue_.front());
            queue_.pop_front();
        }
        task();
    }
}


void parallelFor(int n, const std::function<void(int)>& fn, const std::function<void()>& onCaller) {
    if (n <= 0) return;
    const int threads = std::clamp(static_cast<int>(std::thread::hardware_concurrency()), 1, 64);
    const int helpers = std::min(threads, n) - 1;
    std::atomic<int> next{0};
    auto work = [&]() {
        for (int i = next.fetch_add(1); i < n; i = next.fetch_add(1)) fn(i);
    };
    std::vector<std::thread> pool;
    pool.reserve(static_cast<std::size_t>(std::max(helpers, 0)));
    for (int t = 0; t < helpers; ++t) pool.emplace_back(work);
    for (int i = next.fetch_add(1); i < n; i = next.fetch_add(1)) {
        fn(i);
        if (onCaller) onCaller();
    }
    for (std::thread& t : pool) t.join();
}

}  // namespace mc
