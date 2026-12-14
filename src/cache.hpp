#pragma once

#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace cache {

/// Every source is force-refreshed after this interval even when its IP is
/// unchanged: 6 hours, about four forced updates per day.
inline constexpr std::int64_t FORCE_REFRESH_INTERVAL_SECONDS = 6 * 60 * 60;

struct CacheFileData {
    std::string last_ip;
};

/// Last non-empty line wins.
/// A line with a space is an old "RFC3339 ip" history entry; the IP is the second field.
/// A line without a space is the IP itself.
[[nodiscard]] CacheFileData parse_cache_file(const std::filesystem::path& path);

[[nodiscard]] std::string read_last_ip(const std::filesystem::path& path);

/// Overwrite the cache with a single IP line.
[[nodiscard]] bool write_last_ip(const std::filesystem::path& path, std::string_view ip);

struct SourceIPCache {
    std::filesystem::path path;
    bool multi = false;
    std::map<std::string, std::string> ips;

    [[nodiscard]] std::string get(std::string_view id) const;
    [[nodiscard]] bool put(std::string_view id, std::string_view ip);
};

[[nodiscard]] SourceIPCache load_source_ip_cache(const std::filesystem::path& path,
                                                 const std::vector<std::string>& source_ids,
                                                 int orig_count);

/// Last successful DNS update time per source id, stored as Unix seconds.
struct RefreshCache {
    std::filesystem::path path;
    std::map<std::string, std::int64_t> timestamps;

    [[nodiscard]] std::optional<std::int64_t> get(std::string_view id) const;
    /// Atomically writes the whole map, keeping other source ids.
    [[nodiscard]] bool put(std::string_view id, std::int64_t unix_seconds);
};

[[nodiscard]] RefreshCache load_refresh_cache(const std::filesystem::path& path);

[[nodiscard]] std::int64_t unix_now_seconds();

/// Missing or negative last_success_at is due. A clock rollback is not due.
[[nodiscard]] bool force_refresh_due(std::optional<std::int64_t> last_success_at, std::int64_t now);

[[nodiscard]] bool should_skip_update(bool ignore_cache,
                                      std::string_view last_ip,
                                      std::string_view current_ip,
                                      std::optional<std::int64_t> last_success_at,
                                      std::int64_t now);

} // namespace cache
