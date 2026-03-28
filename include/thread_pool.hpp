#ifndef THREAD_SERV_THREAD_POOL_HPP
#define THREAD_SERV_THREAD_POOL_HPP

#include <vector>
#include <queue>
#include <functional>
#include <mutex>
#include <condition_variable>
#include <atomic>
#include <pthread.h>

namespace ts {

class thread_pool {
public:
    explicit thread_pool(size_t num_threads);
    ~thread_pool();

    void submit(std::function<void()> task);
    void shutdown();
    size_t pool_size() const;

private:
    static void* worker_entry(void* arg);
    void worker_loop();

    std::vector<pthread_t> threads_;
    std::queue<std::function<void()>> task_queue_;
    std::mutex queue_mtx_;
    std::condition_variable queue_cv_;
    std::atomic<bool> shutting_down_{false};
    size_t num_threads_;
};

} // namespace ts

#endif
