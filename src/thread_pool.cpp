#include "thread_pool.hpp"
#include "logger.hpp"
#include <stdexcept>

namespace ts {

thread_pool::thread_pool(size_t num_threads) : num_threads_(num_threads) {
    if (num_threads == 0) {
        throw std::invalid_argument("thread pool needs at least 1 thread, come on");
    }

    threads_.resize(num_threads);

    for (size_t i = 0; i < num_threads; ++i) {
        // using raw pthreads because the requirements said so.
        // std::thread would be easier but here we are.
        int rc = pthread_create(&threads_[i], nullptr, worker_entry, this);
        if (rc != 0) {
            // HACK: if we fail partway through creating threads, we just
            // truncate the vector and work with what we got. not great.
            logger::instance().error("pthread_create failed with code " + std::to_string(rc));
            threads_.resize(i);
            num_threads_ = i;
            break;
        }
    }

    logger::instance().info("thread pool started with " + std::to_string(num_threads_) + " workers");
}

thread_pool::~thread_pool() {
    shutdown();
}

void thread_pool::submit(std::function<void()> task) {
    // don't accept new work if we're shutting down
    if (shutting_down_.load()) {
        return;
    }

    {
        std::lock_guard<std::mutex> lock(queue_mtx_);
        task_queue_.push(std::move(task));
    }

    // wake up one sleeping worker to grab this task
    queue_cv_.notify_one();
}

void thread_pool::shutdown() {
    // only run shutdown logic once
    bool expected = false;
    if (!shutting_down_.compare_exchange_strong(expected, true)) {
        return;
    }

    logger::instance().info("thread pool shutting down...");

    // wake up all workers so they see the shutdown flag and exit
    queue_cv_.notify_all();

    // join all the threads - wait for them to finish their current task
    for (auto& t : threads_) {
        pthread_join(t, nullptr);
    }

    // // debug: check if there were leftover tasks
    // std::lock_guard<std::mutex> lock(queue_mtx_);
    // if (!task_queue_.empty()) {
    //     logger::instance().warn("shutdown with " + std::to_string(task_queue_.size()) + " tasks remaining");
    // }

    logger::instance().info("thread pool shutdown complete");
}

size_t thread_pool::pool_size() const {
    return num_threads_;
}

// static trampoline function because pthread_create needs a C-style function ptr.
// we stash `this` in the arg so we can bounce into the member function.
void* thread_pool::worker_entry(void* arg) {
    auto* pool = static_cast<thread_pool*>(arg);
    pool->worker_loop();
    return nullptr;
}

void thread_pool::worker_loop() {
    while (true) {
        std::function<void()> task;

        {
            std::unique_lock<std::mutex> lock(queue_mtx_);

            // wait until there's work or we're shutting down
            queue_cv_.wait(lock, [this]() {
                return !task_queue_.empty() || shutting_down_.load();
            });

            // if shutting down and no more tasks, bail out
            if (shutting_down_.load() && task_queue_.empty()) {
                return;
            }

            // grab the next task off the queue
            task = std::move(task_queue_.front());
            task_queue_.pop();
        }

        // run the task outside the lock so other workers aren't blocked
        try {
            task();
        } catch (const std::exception& e) {
            // swallow exceptions from tasks so one bad request
            // doesn't take down the whole worker thread
            logger::instance().error(std::string("task threw exception: ") + e.what());
        } catch (...) {
            logger::instance().error("task threw unknown exception");
        }
    }
}

} // namespace ts
