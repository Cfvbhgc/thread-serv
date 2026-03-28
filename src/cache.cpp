#include "cache.hpp"
#include "logger.hpp"

namespace ts {

lru_cache::lru_cache(size_t max_bytes, int ttl_seconds)
    : max_bytes_(max_bytes), ttl_seconds_(ttl_seconds) {
    logger::instance().info("cache initialized: max_bytes=" + std::to_string(max_bytes)
        + " ttl=" + std::to_string(ttl_seconds) + "s");
}

std::optional<cache_entry> lru_cache::get(const std::string& key) {
    std::lock_guard<std::mutex> lock(mtx_);

    auto it = lookup_.find(key);
    if (it == lookup_.end()) {
        return std::nullopt; // cache miss
    }

    auto& entry = *(it->second);

    // check if it's expired
    if (is_expired(entry)) {
        // stale entry, remove it
        current_bytes_ -= entry.size_bytes;
        entries_.erase(it->second);
        lookup_.erase(it);
        // // debug: log expired evictions
        // logger::instance().debug("cache expired: " + key);
        return std::nullopt;
    }

    // move to front of the list (most recently used)
    // this is the "LRU" part - least recently used entries drift to the back
    entries_.splice(entries_.begin(), entries_, it->second);

    return entry;
}

void lru_cache::put(const std::string& key, const std::string& data, const std::string& content_type) {
    std::lock_guard<std::mutex> lock(mtx_);

    size_t entry_size = key.size() + data.size() + content_type.size();

    // if this single entry is bigger than the entire cache, don't even try
    if (entry_size > max_bytes_) {
        logger::instance().warn("cache skip: entry too large (" + std::to_string(entry_size) + " bytes)");
        return;
    }

    // if key already exists, remove the old version first
    auto existing = lookup_.find(key);
    if (existing != lookup_.end()) {
        current_bytes_ -= existing->second->size_bytes;
        entries_.erase(existing->second);
        lookup_.erase(existing);
    }

    // evict oldest entries until we have room
    while (current_bytes_ + entry_size > max_bytes_ && !entries_.empty()) {
        evict_oldest();
    }

    // insert at front (most recently used position)
    cache_entry new_entry;
    new_entry.key = key;
    new_entry.data = data;
    new_entry.content_type = content_type;
    new_entry.inserted_at = std::chrono::steady_clock::now();
    new_entry.size_bytes = entry_size;

    entries_.push_front(std::move(new_entry));
    lookup_[key] = entries_.begin();
    current_bytes_ += entry_size;
}

void lru_cache::evict(const std::string& key) {
    std::lock_guard<std::mutex> lock(mtx_);

    auto it = lookup_.find(key);
    if (it != lookup_.end()) {
        current_bytes_ -= it->second->size_bytes;
        entries_.erase(it->second);
        lookup_.erase(it);
    }
}

void lru_cache::clear() {
    std::lock_guard<std::mutex> lock(mtx_);
    entries_.clear();
    lookup_.clear();
    current_bytes_ = 0;
    logger::instance().info("cache cleared");
}

size_t lru_cache::current_size() const {
    std::lock_guard<std::mutex> lock(mtx_);
    return current_bytes_;
}

size_t lru_cache::entry_count() const {
    std::lock_guard<std::mutex> lock(mtx_);
    return entries_.size();
}

void lru_cache::evict_oldest() {
    // caller must hold the lock!
    if (entries_.empty()) return;

    auto& oldest = entries_.back();
    // // debug: see what's getting evicted
    // logger::instance().debug("cache evict: " + oldest.key + " (" + std::to_string(oldest.size_bytes) + " bytes)");
    current_bytes_ -= oldest.size_bytes;
    lookup_.erase(oldest.key);
    entries_.pop_back();
}

bool lru_cache::is_expired(const cache_entry& entry) const {
    auto now = std::chrono::steady_clock::now();
    auto age = std::chrono::duration_cast<std::chrono::seconds>(now - entry.inserted_at);
    return age.count() >= ttl_seconds_;
}

} // namespace ts
