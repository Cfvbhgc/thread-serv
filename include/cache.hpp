#ifndef THREAD_SERV_CACHE_HPP
#define THREAD_SERV_CACHE_HPP

#include <string>
#include <unordered_map>
#include <list>
#include <mutex>
#include <optional>
#include <chrono>
#include <vector>

namespace ts {

struct cache_entry {
    std::string key;
    std::string data;
    std::string content_type;
    std::chrono::steady_clock::time_point inserted_at;
    size_t size_bytes;
};

class lru_cache {
public:
    explicit lru_cache(size_t max_bytes, int ttl_seconds = 300);

    std::optional<cache_entry> get(const std::string& key);
    void put(const std::string& key, const std::string& data, const std::string& content_type);
    void evict(const std::string& key);
    void clear();
    size_t current_size() const;
    size_t entry_count() const;

private:
    void evict_oldest();
    bool is_expired(const cache_entry& entry) const;

    size_t max_bytes_;
    int ttl_seconds_;
    size_t current_bytes_ = 0;

    std::list<cache_entry> entries_;
    std::unordered_map<std::string, std::list<cache_entry>::iterator> lookup_;
    mutable std::mutex mtx_;
};

} // namespace ts

#endif
