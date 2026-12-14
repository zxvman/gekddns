#include "cache.hpp"

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <optional>
#include <print>
#include <string_view>
#include <sys/stat.h>
#include <system_error>

namespace {

int g_failed = 0;

void expect(bool cond, std::string_view name) {
    if (!cond) {
        std::println(stderr, "FAIL {}", name);
        ++g_failed;
    }
}

} // namespace

int main() {
    expect(cache::FORCE_REFRESH_INTERVAL_SECONDS == 21600, "interval is 6 hours");

    expect(cache::force_refresh_due(std::nullopt, 1000), "missing timestamp is due");
    expect(cache::force_refresh_due(-1, 1000), "negative timestamp is due");
    expect(!cache::force_refresh_due(1000, 1000 + 21600 - 1), "before interval is not due");
    expect(cache::force_refresh_due(1000, 1000 + 21600), "at interval is due");
    expect(cache::force_refresh_due(1000, 1000 + 21600 + 1), "after interval is due");
    expect(!cache::force_refresh_due(1000, 999), "clock rollback is not due");

    expect(cache::should_skip_update(false, "2001:db8::1", "2001:db8::1", 1000, 5000),
           "same IP within interval skips");
    expect(!cache::should_skip_update(true, "2001:db8::1", "2001:db8::1", 1000, 5000),
           "ignore cache never skips");
    expect(!cache::should_skip_update(false, "2001:db8::1", "2001:db8::2", 1000, 5000),
           "changed IP does not skip");
    expect(!cache::should_skip_update(false, "", "2001:db8::1", 1000, 5000),
           "empty cached IP does not skip");
    expect(!cache::should_skip_update(false, "2001:db8::1", "2001:db8::1", 1000, 1000 + 21600),
           "due force refresh does not skip");
    expect(cache::should_skip_update(false, "2001:db8::1", "2001:db8::1", 0, 100),
           "clock rollback skips");

    const auto dir = std::filesystem::temp_directory_path() /
                     std::format("gekddns_refresh_test_{}",
                                 std::chrono::steady_clock::now().time_since_epoch().count());
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    expect(!ec, "create temp dir");
    const auto path = dir / "cache.refresh.json";

    auto missing = cache::load_refresh_cache(path);
    expect(!missing.get("host").has_value(), "missing file has no timestamp");
    expect(missing.put("host", 1765000000), "put creates file");

    auto loaded = cache::load_refresh_cache(path);
    expect(loaded.get("host") == std::optional<std::int64_t>{1765000000}, "round trip host");

    expect(loaded.put("vpn", 1764998200), "put second source");
    auto loaded2 = cache::load_refresh_cache(path);
    expect(loaded2.get("host") == std::optional<std::int64_t>{1765000000},
           "put preserves other source");
    expect(loaded2.get("vpn") == std::optional<std::int64_t>{1764998200}, "round trip vpn");

    expect(loaded2.put("host", 1765000600), "update existing source");
    auto loaded3 = cache::load_refresh_cache(path);
    expect(loaded3.get("host") == std::optional<std::int64_t>{1765000600}, "updated host");
    expect(loaded3.get("vpn") == std::optional<std::int64_t>{1764998200}, "vpn preserved");

    struct stat st {};
    expect(::stat(path.c_str(), &st) == 0, "stat refresh cache");
    expect((st.st_mode & (S_IRWXU | S_IRWXG | S_IRWXO)) == (S_IRUSR | S_IWUSR),
           "refresh cache mode is 0600");
    expect(!std::filesystem::exists(dir / "cache.refresh.json.tmp"), "no temp file left");

    {
        std::ofstream file{path, std::ios::trunc};
        file << "{not json";
    }
    auto corrupt = cache::load_refresh_cache(path);
    expect(corrupt.timestamps.empty(), "corrupt file yields empty map");
    expect(!corrupt.get("host").has_value(), "corrupt file has no timestamp");

    {
        std::ofstream file{path, std::ios::trunc};
        file << R"({"host":"abc","vpn":123,"bad":-5,"frac":1.5})";
    }
    auto mixed = cache::load_refresh_cache(path);
    expect(!mixed.get("host").has_value(), "string timestamp ignored");
    expect(mixed.get("vpn") == std::optional<std::int64_t>{123}, "integer timestamp kept");
    expect(!mixed.get("bad").has_value(), "negative timestamp ignored");
    expect(!mixed.get("frac").has_value(), "fractional timestamp ignored");

    std::filesystem::remove_all(dir, ec);
    if (g_failed != 0) return 1;
    std::println("ok");
    return 0;
}
