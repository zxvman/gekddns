#include "config.hpp"

#include "cache.hpp"
#include "log.hpp"
#include "netns_probe.hpp"
#include "text.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <limits>
#include <map>
#include <nlohmann/json.hpp>
#include <ranges>
#include <string>
#include <sys/stat.h>
#include <utility>
#include <vector>

namespace fs = std::filesystem;
using json = nlohmann::json;

namespace config {

namespace {

constexpr std::array<std::string_view, 3> kRootKeys{"general", "service", "apply"};
constexpr std::array<std::string_view, 2> kGeneralKeys{"proxy", "urls"};
constexpr std::array<std::string_view, 8> kServiceKeys{
    "provider", "token", "zone_id", "ttl", "proxied", "use_proxy", "access_key_id", "access_key_secret",
};
constexpr std::array<std::string_view, 4> kApplyKeys{"interface", "netns", "service", "domain"};

struct ServiceDef {
    std::string alias{};
    std::string provider{};
    std::string token{};
    std::string zone_id{};
    int ttl = 0;
    bool proxied = false;
    bool use_proxy = false;
    std::string access_key_id{};
    std::string access_key_secret{};
};

struct ApplyItem {
    std::string interface_name;
    std::string netns;
    std::string service_alias;
    std::vector<std::string> domains;
};

std::string trim_copy(std::string_view text) {
    return std::string{text::trim(text)};
}

std::string lower_ascii(std::string text) {
    for (char& c : text) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return text;
}

/// Two labels become the zone apex ("@" + the name). Three or more labels:
/// the leftmost label is the RR and the rest is the zone. A public suffix
/// with more than one label, such as example.com.cn, cannot be told apart
/// from a host under example.com.cn.
std::optional<std::pair<std::string, std::string>> split_fqdn(std::string_view raw, std::string& err) {
    std::string name = lower_ascii(trim_copy(raw));
    if (name.empty()) {
        err = "name is empty";
        return std::nullopt;
    }
    if (name.find_first_of(" \t") != std::string::npos) {
        err = "name must not contain whitespace";
        return std::nullopt;
    }
    while (!name.empty() && name.back() == '.') name.pop_back();
    if (name.empty()) {
        err = "name is empty";
        return std::nullopt;
    }

    std::vector<std::string> labels;
    for (auto&& part : name | std::views::split('.')) {
        labels.emplace_back(part.begin(), part.end());
    }
    for (const auto& label : labels) {
        if (label.empty()) {
            err = "name has an empty label";
            return std::nullopt;
        }
    }
    if (labels.size() < 2) {
        err = "name must contain at least two labels, for example example.com";
        return std::nullopt;
    }
    if (labels.size() == 2) return std::make_pair(std::string{"@"}, name);
    return std::make_pair(labels[0], name.substr(labels[0].size() + 1));
}

template <std::size_t N>
[[nodiscard]] bool allowed_keys(const json& object,
                                const std::array<std::string_view, N>& allowed,
                                std::string_view where) {
    if (!object.is_object()) {
        logger::error("Config: {} must be an object", where);
        return false;
    }
    for (auto it = object.begin(); it != object.end(); ++it) {
        const std::string key = it.key();
        if (!std::ranges::contains(allowed, std::string_view{key})) {
            logger::error("Config: {}: unknown field '{}'", where, key);
            return false;
        }
    }
    return true;
}

[[nodiscard]] bool validate_proxy_url(std::string_view proxy) {
    if (proxy.empty()) return true;
    const std::string lower = lower_ascii(std::string{proxy});
    return lower.starts_with("http://") || lower.starts_with("https://") ||
           lower.starts_with("socks5://") || lower.starts_with("socks5h://");
}

[[nodiscard]] bool read_ttl(const json& body, int& ttl, std::string_view where) {
    ttl = 0;
    if (!body.contains("ttl")) return true;
    if (!body["ttl"].is_number_integer()) {
        logger::error("Config: {}: ttl must be an integer", where);
        return false;
    }
    const auto value = body["ttl"].get<std::int64_t>();
    if (value < 0 || value > static_cast<std::int64_t>(std::numeric_limits<int>::max())) {
        logger::error("Config: {}: ttl is out of range", where);
        return false;
    }
    ttl = static_cast<int>(value);
    return true;
}

[[nodiscard]] bool read_bool(const json& body, const char* key, bool& out, std::string_view where) {
    out = false;
    if (!body.contains(key)) return true;
    if (!body[key].is_boolean()) {
        logger::error("Config: {}: {} must be a boolean", where, key);
        return false;
    }
    out = body[key].get<bool>();
    return true;
}

[[nodiscard]] bool fill_name_from_fqdn(RecordConfig& record, std::string_view fqdn, std::string_view where) {
    std::string err;
    const auto parts = split_fqdn(fqdn, err);
    if (!parts) {
        logger::error("Config: {}: {}", where, err);
        return false;
    }
    record.name = parts->first;
    record.zone = parts->second;
    record.type = "AAAA";
    return true;
}

[[nodiscard]] bool validate_record(const RecordConfig& record, std::size_t index, std::string_view global_proxy) {
    if (record.provider.empty()) {
        logger::error("Config: record[{}]: provider is required", index);
        return false;
    }
    if (record.zone.empty()) {
        logger::error("Config: record[{}]: zone is required", index);
        return false;
    }
    if (record.name.empty()) {
        logger::error("Config: record[{}]: record name is required", index);
        return false;
    }
    if (record.use_proxy && global_proxy.empty()) {
        logger::error("Config: record[{}]: use_proxy is true but no global proxy configured", index);
        return false;
    }
    if (record.provider == "cloudflare") {
        if (record.api_token.empty()) {
            logger::error("Config: record[{}]: cloudflare token is not set", index);
            return false;
        }
    } else if (record.provider == "aliyun") {
        if (record.access_key_id.empty()) {
            logger::error("Config: record[{}]: aliyun access_key_id is not set", index);
            return false;
        }
        if (record.access_key_secret.empty()) {
            logger::error("Config: record[{}]: aliyun access_key_secret is not set", index);
            return false;
        }
    } else {
        logger::error("Config: record[{}]: unsupported provider '{}'", index, record.provider);
        return false;
    }
    return true;
}

[[nodiscard]] bool source_id_ok(std::string_view id) {
    return netns::detail::netns_name_ok(id);
}

[[nodiscard]] std::string default_source_id(const IPSource& src) {
    if (!src.id.empty()) return src.id;
    if (src.netns.empty()) return "host";
    auto name = fs::path{src.netns}.filename().string();
    return name.empty() ? src.netns : name;
}

[[nodiscard]] bool validate_ip_source(const IPSource& src, std::string_view where) {
    const auto prefix = where.empty() ? std::string{} : std::format("{}: ", where);
    if (!src.netns.empty()) {
#if !defined(__linux__)
        logger::error("Config: {}netns is only supported on Linux", prefix);
        return false;
#else
        if (src.interface_name.empty()) {
            logger::error("Config: {}interface is required when netns is set", prefix);
            return false;
        }
        const auto resolved = netns::resolve_netns_path(src.netns);
        if (!resolved) {
            logger::error("Config: {}{}", prefix, resolved.error());
            return false;
        }
#endif
    }
    if (src.netns.empty() && src.interface_name.empty() && src.fallback_urls.empty()) {
        logger::error("Config: {}either 'interface' or urls must be configured", prefix);
        return false;
    }
    return true;
}

[[nodiscard]] bool validate_config(Config& cfg) {
    if (cfg.records.empty()) {
        logger::error("Config: at least one domain must be configured");
        return false;
    }
    if (cfg.sources.empty()) {
        logger::error("Config: apply must not be empty");
        return false;
    }

    std::map<std::string, std::size_t> seen;
    for (auto&& [i, src] : std::views::enumerate(cfg.sources)) {
        const std::string where = std::format("apply address source[{}]", i);
        if (!validate_ip_source(src, where)) return false;
        if (src.id.empty()) {
            logger::error("Config: {}: id is required", where);
            return false;
        }
        if (!source_id_ok(src.id)) {
            logger::error("Config: {}: invalid id '{}'", where, src.id);
            return false;
        }
        if (seen.contains(src.id)) {
            logger::error("Config: {}: duplicate id '{}'", where, src.id);
            return false;
        }
        seen.emplace(src.id, static_cast<std::size_t>(i));
    }

    if (!cfg.proxy.empty() && !validate_proxy_url(cfg.proxy)) {
        logger::error("Config: invalid proxy '{}'", cfg.proxy);
        return false;
    }

    std::map<std::string, int> used;
    for (auto&& [i, record] : std::views::enumerate(cfg.records)) {
        if (record.source.empty() || !seen.contains(record.source)) {
            logger::error("Config: record[{}]: unknown source '{}'", i, record.source);
            return false;
        }
        used[record.source]++;
        if (!validate_record(record, static_cast<std::size_t>(i), cfg.proxy)) return false;
    }
    for (auto&& [i, src] : std::views::enumerate(cfg.sources)) {
        if (used[src.id] == 0) {
            logger::error("Config: address source '{}' is not used by any domain", src.id);
            return false;
        }
    }
    return true;
}

[[nodiscard]] std::optional<std::vector<std::string>> read_urls(const json& node, std::string_view where) {
    std::vector<std::string> urls;
    if (!node.contains("urls")) return urls;
    if (!node["urls"].is_array()) {
        logger::error("Config: {}: urls must be an array", where);
        return std::nullopt;
    }
    for (const auto& url : node["urls"]) {
        if (!url.is_string() || trim_copy(url.get<std::string>()).empty()) {
            logger::error("Config: {}: urls entries must be non-empty strings", where);
            return std::nullopt;
        }
        urls.push_back(trim_copy(url.get<std::string>()));
    }
    return urls;
}

[[nodiscard]] std::optional<std::vector<std::string>> parse_domain(const json& body, std::string_view where) {
    if (!body.contains("domain")) {
        logger::error("Config: {}: domain is required", where);
        return std::nullopt;
    }
    const auto& domain = body["domain"];
    std::vector<std::string> out;
    auto push = [&](const json& item) -> bool {
        if (!item.is_string()) {
            logger::error("Config: {}: domain must be a string or an array of strings", where);
            return false;
        }
        const std::string name = trim_copy(item.get<std::string>());
        if (name.empty()) {
            logger::error("Config: {}: domain must not be empty", where);
            return false;
        }
        out.push_back(name);
        return true;
    };
    if (domain.is_string()) {
        if (!push(domain)) return std::nullopt;
        return out;
    }
    if (!domain.is_array()) {
        logger::error("Config: {}: domain must be a string or an array of strings", where);
        return std::nullopt;
    }
    if (domain.empty()) {
        logger::error("Config: {}: domain must not be empty", where);
        return std::nullopt;
    }
    for (const auto& item : domain) {
        if (!push(item)) return std::nullopt;
    }
    return out;
}

[[nodiscard]] bool parse_service(ServiceDef& svc, const json& body, std::string_view where) {
    if (!allowed_keys(body, kServiceKeys, where)) return false;
    if (!body.contains("provider") || !body["provider"].is_string()) {
        logger::error("Config: {}: provider is required", where);
        return false;
    }
    svc.provider = lower_ascii(trim_copy(body["provider"].get<std::string>()));
    if (svc.provider != "cloudflare" && svc.provider != "aliyun") {
        logger::error("Config: {}: unsupported provider '{}'", where, svc.provider);
        return false;
    }
    if (!read_ttl(body, svc.ttl, where)) return false;
    if (!read_bool(body, "use_proxy", svc.use_proxy, where)) return false;

    auto require_string = [&](const char* key, std::string& out, bool required) -> bool {
        if (!body.contains(key)) {
            if (required) {
                logger::error("Config: {}: {} is required", where, key);
                return false;
            }
            return true;
        }
        if (!body[key].is_string()) {
            logger::error("Config: {}: {} must be a string", where, key);
            return false;
        }
        out = trim_copy(body[key].get<std::string>());
        if (required && out.empty()) {
            logger::error("Config: {}: {} is required", where, key);
            return false;
        }
        return true;
    };

    if (svc.provider == "cloudflare") {
        if (body.contains("access_key_id") || body.contains("access_key_secret")) {
            logger::error("Config: {}: access_key_id/access_key_secret are not valid for cloudflare", where);
            return false;
        }
        if (!require_string("token", svc.token, true)) return false;
        if (!require_string("zone_id", svc.zone_id, false)) return false;
        if (!read_bool(body, "proxied", svc.proxied, where)) return false;
    } else {
        if (body.contains("token") || body.contains("zone_id") || body.contains("proxied")) {
            logger::error("Config: {}: token/zone_id/proxied are not valid for aliyun", where);
            return false;
        }
        if (!require_string("access_key_id", svc.access_key_id, true)) return false;
        if (!require_string("access_key_secret", svc.access_key_secret, true)) return false;
    }
    return true;
}

[[nodiscard]] bool flatten_apply(Config& cfg,
                                 const std::vector<ServiceDef>& services,
                                 const std::vector<ApplyItem>& applies,
                                 const std::vector<std::string>& urls) {
    std::map<std::string, const ServiceDef*> by_alias;
    for (const auto& svc : services) by_alias.emplace(svc.alias, &svc);

    struct Group {
        IPSource src;
        std::size_t first_apply = 0;
    };
    std::vector<Group> groups;
    std::map<std::pair<std::string, std::string>, std::size_t> index_of;

    int host_groups = 0;
    for (const auto& item : applies) {
        const auto key = std::make_pair(item.netns, item.interface_name);
        if (!index_of.contains(key)) {
            if (item.netns.empty()) ++host_groups;
            index_of.emplace(key, groups.size());
            groups.push_back(Group{
                .src = IPSource{.interface_name = item.interface_name, .fallback_urls = urls, .netns = item.netns},
                .first_apply = groups.size(),
            });
        }
    }

    std::map<std::string, std::size_t> used_ids;
    for (auto& group : groups) {
        if (group.src.netns.empty() && host_groups > 1 && !group.src.interface_name.empty()) {
            group.src.id = group.src.interface_name;
        } else {
            group.src.id = default_source_id(group.src);
        }
        if (used_ids.contains(group.src.id)) {
            logger::error("Config: duplicate address source id '{}'", group.src.id);
            return false;
        }
        used_ids.emplace(group.src.id, 0);
    }

    cfg.explicit_sources = groups.size() > 1;
    for (auto& group : groups) cfg.sources.push_back(std::move(group.src));

    for (auto&& [i, item] : std::views::enumerate(applies)) {
        const auto key = std::make_pair(item.netns, item.interface_name);
        const auto& src = cfg.sources[index_of[key]];
        const auto* svc = by_alias.at(item.service_alias);
        for (auto&& [j, fqdn] : std::views::enumerate(item.domains)) {
            const std::string where = std::format("apply[{}].domain[{}]", i, j);
            RecordConfig record{
                .provider = svc->provider,
                .source = src.id,
                .ttl = svc->ttl,
                .proxied = svc->proxied,
                .use_proxy = svc->use_proxy,
                .api_token = svc->token,
                .zone_id = svc->zone_id,
                .access_key_id = svc->access_key_id,
                .access_key_secret = svc->access_key_secret,
            };
            if (!fill_name_from_fqdn(record, fqdn, where)) return false;
            cfg.records.push_back(std::move(record));
        }
    }
    return true;
}

[[nodiscard]] std::optional<Config> parse_root(const json& root) {
    if (!root.is_object()) {
        logger::error("Config: root must be a JSON object");
        return std::nullopt;
    }
    if (!allowed_keys(root, kRootKeys, "config")) return std::nullopt;

    Config cfg{};
    std::vector<std::string> urls;
    if (root.contains("general")) {
        if (!allowed_keys(root["general"], kGeneralKeys, "general")) return std::nullopt;
        if (root["general"].contains("proxy")) {
            if (!root["general"]["proxy"].is_string()) {
                logger::error("Config: general.proxy must be a string");
                return std::nullopt;
            }
            cfg.proxy = trim_copy(root["general"]["proxy"].get<std::string>());
        }
        auto parsed_urls = read_urls(root["general"], "general");
        if (!parsed_urls) return std::nullopt;
        urls = std::move(*parsed_urls);
    }

    if (!root.contains("service") || !root["service"].is_object() || root["service"].empty()) {
        logger::error("Config: service must be a non-empty object");
        return std::nullopt;
    }

    std::vector<ServiceDef> services;
    std::map<std::string, std::size_t> alias_seen;
    for (auto it = root["service"].begin(); it != root["service"].end(); ++it) {
        const std::string alias = trim_copy(it.key());
        const std::string where = std::format("service.{}", alias.empty() ? it.key() : alias);
        if (alias.empty() || !source_id_ok(alias)) {
            logger::error("Config: {}: invalid service name '{}'", where, it.key());
            return std::nullopt;
        }
        if (alias_seen.contains(alias)) {
            logger::error("Config: {}: duplicate service name", where);
            return std::nullopt;
        }
        ServiceDef svc{.alias = alias};
        if (!parse_service(svc, it.value(), where)) return std::nullopt;
        alias_seen.emplace(alias, services.size());
        services.push_back(std::move(svc));
    }

    if (!root.contains("apply") || !root["apply"].is_array() || root["apply"].empty()) {
        logger::error("Config: apply must be a non-empty array");
        return std::nullopt;
    }

    std::vector<ApplyItem> applies;
    std::map<std::string, int> service_used;
    for (std::size_t i = 0; i < root["apply"].size(); ++i) {
        const auto& body = root["apply"][i];
        const std::string where = std::format("apply[{}]", i);
        if (!allowed_keys(body, kApplyKeys, where)) return std::nullopt;

        ApplyItem item;
        if (body.contains("interface")) {
            if (!body["interface"].is_string()) {
                logger::error("Config: {}: interface must be a string", where);
                return std::nullopt;
            }
            item.interface_name = trim_copy(body["interface"].get<std::string>());
        }
        if (body.contains("netns")) {
            if (!body["netns"].is_string()) {
                logger::error("Config: {}: netns must be a string", where);
                return std::nullopt;
            }
            item.netns = trim_copy(body["netns"].get<std::string>());
        }
        if (body.contains("service")) {
            if (!body["service"].is_string()) {
                logger::error("Config: {}: service must be a string", where);
                return std::nullopt;
            }
            item.service_alias = trim_copy(body["service"].get<std::string>());
        }
        if (item.service_alias.empty()) {
            if (services.size() != 1) {
                logger::error("Config: {}: service is required when multiple services are configured", where);
                return std::nullopt;
            }
            item.service_alias = services.front().alias;
        }
        if (!alias_seen.contains(item.service_alias)) {
            logger::error("Config: {}: unknown service '{}'", where, item.service_alias);
            return std::nullopt;
        }
        service_used[item.service_alias]++;
        auto domains = parse_domain(body, where);
        if (!domains) return std::nullopt;
        item.domains = std::move(*domains);
        applies.push_back(std::move(item));
    }
    for (const auto& svc : services) {
        if (service_used[svc.alias] == 0) {
            logger::error("Config: service '{}' is not used by any apply", svc.alias);
            return std::nullopt;
        }
    }

    if (!flatten_apply(cfg, services, applies, urls)) return std::nullopt;
    if (!validate_config(cfg)) return std::nullopt;
    return cfg;
}

} // namespace

std::optional<Config> parse_config_text(std::string_view text) {
    json root;
    try {
        root = json::parse(text);
    } catch (const json::parse_error& ex) {
        logger::error("配置文件 JSON 格式错误：{}", ex.what());
        return std::nullopt;
    }
    return parse_root(root);
}

std::optional<Config> read_config(const fs::path& path) {
    std::error_code ec;
    const fs::path abs_path = fs::absolute(path, ec);
    if (ec) {
        logger::error("Failed to resolve config path '{}': {}", path.string(), ec.message());
        return std::nullopt;
    }

    std::ifstream file{abs_path};
    if (!file.is_open()) {
        logger::error("Failed to open config file: {}", abs_path.string());
        return std::nullopt;
    }

    json root;
    try {
        file >> root;
    } catch (const json::parse_error& ex) {
        logger::error("配置文件 JSON 格式错误：{}", ex.what());
        return std::nullopt;
    }
    return parse_root(root);
}

bool apply_netns_override(Config& cfg, std::string_view netns_name) {
    return apply_run_filter(cfg, netns_name, {});
}

bool apply_run_filter(Config& cfg, std::string_view netns_name, std::string_view source_id) {
    const std::string netns = trim_copy(netns_name);
    const std::string source = trim_copy(source_id);
    if (netns.empty() && source.empty()) return true;

    if (!cfg.explicit_sources) {
        if (!source.empty() && (cfg.sources.size() != 1 || cfg.sources.front().id != source)) {
            logger::error("Config: source '{}' does not match configured source '{}'",
                          source, cfg.sources.empty() ? "" : cfg.sources.front().id);
            return false;
        }
        if (netns.empty()) return true;
        if (cfg.sources.size() != 1) {
            logger::error("Config: no source to override");
            return false;
        }
        auto next = cfg.sources.front();
        next.netns = netns;
        if (!validate_ip_source(next, {})) return false;
        cfg.sources.front() = std::move(next);
        return true;
    }

    auto matched = cfg.sources
                   | std::views::filter([&](const IPSource& src) {
                         if (!source.empty() && src.id != source) return false;
                         return netns.empty() || src.netns == netns;
                     })
                   | std::ranges::to<std::vector>();
    if (matched.empty()) {
        logger::error("Config: no source matched netns='{}' source='{}'", netns, source);
        return false;
    }
    if (!netns.empty() && source.empty() && matched.size() != 1) {
        logger::error("Config: netns '{}' matches {} sources", netns, matched.size());
        return false;
    }
    cfg.sources = std::move(matched);
    return true;
}

std::vector<RecordConfig> records_for_source(const Config& cfg, std::string_view id) {
    return cfg.records
           | std::views::filter([&](const RecordConfig& rec) { return rec.source == id; })
           | std::ranges::to<std::vector>();
}

fs::path get_cache_file_path(const fs::path& config_abs_path, const fs::path& base_dir) {
    if (!base_dir.empty()) {
        std::error_code ec;
        fs::create_directories(base_dir, ec);
        if (!ec) return base_dir / CACHE_FILENAME;
        logger::error("Failed to create base_dir '{}': {}", base_dir.string(), ec.message());
    }
    return config_abs_path.parent_path() / CACHE_FILENAME;
}

std::string read_last_ip(const fs::path& path) {
    return ::cache::parse_cache_file(path).last_ip;
}

bool write_last_ip(const fs::path& path, std::string_view ip) {
    return ::cache::write_last_ip(path, ip);
}

std::string get_record_proxy(const Config& cfg, const RecordConfig& record) {
    if (!record.use_proxy) return "";
    return cfg.proxy;
}

int get_record_ttl(const RecordConfig& record) {
    if (record.ttl > 0) return record.ttl;
    if (record.provider == "cloudflare") return DEFAULT_CLOUDFLARE_TTL;
    return DEFAULT_ALIYUN_TTL;
}

fs::path get_zone_id_cache_path(const fs::path& cache_file_path) {
    return cache_file_path.parent_path() / ZONEID_CACHE_FILENAME;
}

fs::path get_refresh_cache_path(const fs::path& cache_file_path) {
    return cache_file_path.parent_path() / REFRESH_CACHE_FILENAME;
}

std::map<std::string, std::string> read_zone_id_cache(const fs::path& path) {
    std::ifstream file{path};
    std::map<std::string, std::string> zone_ids;
    if (!file.is_open()) return zone_ids;
    try {
        json parsed;
        file >> parsed;
        if (parsed.is_object()) {
            for (const auto& [zone, id] : parsed.items()) {
                if (id.is_string()) zone_ids[zone] = id.get<std::string>();
            }
        }
    } catch (const json::parse_error&) {
        return zone_ids;
    }
    return zone_ids;
}

bool update_zone_id_cache(const fs::path& path, std::string_view zone, std::string_view zone_id) {
    std::map<std::string, std::string> zone_ids;
    std::ifstream input{path};
    if (input.is_open()) {
        try {
            json parsed;
            input >> parsed;
            if (parsed.is_object()) {
                for (const auto& [name, id] : parsed.items()) {
                    if (id.is_string()) zone_ids[name] = id.get<std::string>();
                }
            }
        } catch (const json::parse_error&) {
        }
    }

    zone_ids[std::string{zone}] = std::string{zone_id};
    json body = json::object();
    for (const auto& [name, id] : zone_ids) body[name] = id;

    std::ofstream output{path};
    if (!output.is_open()) return false;
    output << body.dump(4) << '\n';
    if (!output.good()) return false;
    output.close();
    return chmod(path.c_str(), S_IRUSR | S_IWUSR) == 0;
}

} // namespace config
