#include "config.hpp"
#include "log.hpp"

#include <iostream>
#include <print>
#include <string>
#include <string_view>

namespace {

int g_failed = 0;

void expect(bool cond, std::string_view name) {
    if (!cond) {
        std::println(stderr, "FAIL {}", name);
        ++g_failed;
    }
}

void expect_parse_ok(std::string_view name, std::string_view json) {
    const auto cfg = config::parse_config_text(json);
    expect(cfg.has_value(), name);
}

void expect_parse_fail(std::string_view name, std::string_view json) {
    const auto cfg = config::parse_config_text(json);
    expect(!cfg.has_value(), name);
}

} // namespace

int main() {
    logger::set_output(stderr);

    const auto simple = config::parse_config_text(R"({
      "general": {
        "proxy": "socks5://127.0.0.1:1080",
        "urls": ["https://ipv6.icanhazip.com"]
      },
      "service": {
        "cf": {
          "provider": "cloudflare",
          "token": "cf-token",
          "zone_id": "zone123",
          "ttl": 180,
          "proxied": true,
          "use_proxy": true
        },
        "ali": {
          "provider": "aliyun",
          "access_key_id": "ak",
          "access_key_secret": "secret",
          "ttl": 600,
          "use_proxy": true
        }
      },
      "apply": [
        {"interface": "vtnet0", "service": "cf", "domain": ["example.com", "www.example.com"]},
        {"interface": "vtnet0", "service": "ali", "domain": "www.example.cn"}
      ]
    })");
    expect(simple.has_value(), "simple parse");
    if (simple) {
        expect(simple->sources.size() == 1, "one address source");
        expect(simple->sources[0].id == "host", "host id");
        expect(simple->sources[0].interface_name == "vtnet0", "interface");
        expect(simple->records.size() == 3, "three records");
        expect(simple->records[0].name == "@" && simple->records[0].zone == "example.com", "apex");
        expect(simple->records[0].api_token == "cf-token" && simple->records[0].proxied, "cf fields");
        expect(simple->records[1].name == "www" && simple->records[1].zone_id == "zone123", "www");
        expect(simple->records[2].provider == "aliyun" && simple->records[2].access_key_id == "ak", "aliyun");
        expect(config::get_record_ttl(simple->records[1]) == 180, "cf ttl");
        expect(config::get_record_ttl(simple->records[2]) == 600, "ali ttl");
        expect(config::get_record_proxy(*simple, simple->records[2]) == simple->proxy, "proxy");
        expect(!simple->explicit_sources, "single source");
    }

    const auto netns = config::parse_config_text(R"({
      "service": {"cf": {"provider": "cloudflare", "token": "t"}},
      "apply": [{"netns": "vpn", "interface": "vpn-mv", "domain": "example.com"}]
    })");
    expect(netns.has_value(), "netns parse");
    if (netns) {
        expect(netns->sources.size() == 1 && netns->sources[0].id == "vpn", "vpn id");
        expect(netns->sources[0].netns == "vpn" && netns->sources[0].interface_name == "vpn-mv", "vpn iface");
        expect(netns->records[0].source == "vpn", "vpn source");
    }

    const auto multi = config::parse_config_text(R"({
      "general": {"urls": ["https://ipv6.icanhazip.com"]},
      "service": {"cf": {"provider": "cloudflare", "token": "t"}},
      "apply": [
        {"interface": "ens33", "domain": "nuz.example.com"},
        {"netns": "vpn", "interface": "vpn-mv", "domain": "vpn.example.com"}
      ]
    })");
    expect(multi.has_value(), "multi parse");
    if (multi) {
        expect(multi->explicit_sources && multi->sources.size() == 2, "two sources");
        expect(multi->sources[0].id == "host" && multi->sources[1].id == "vpn", "ids");
        expect(multi->records[0].source == "host" && multi->records[1].source == "vpn", "record sources");
        auto filtered = *multi;
        expect(config::apply_run_filter(filtered, "", "vpn"), "filter vpn");
        expect(filtered.sources.size() == 1 && filtered.sources[0].id == "vpn", "filtered");
    }

    const auto domain_str = config::parse_config_text(R"({
      "service": {"cf": {"provider": "cloudflare", "token": "t"}},
      "apply": [{"interface": "eth0", "domain": "www.example.com"}]
    })");
    expect(domain_str.has_value() && domain_str->records.size() == 1, "domain string");

    expect_parse_fail("old env", R"({"env":{},"service":{"cf":{"provider":"cloudflare","token":"t"}},"apply":[{"interface":"eth0","domain":"example.com"}]})");
    expect_parse_fail("no apply", R"({"service":{"cf":{"provider":"cloudflare","token":"t"}}})");
    expect_parse_fail("empty apply", R"({"service":{"cf":{"provider":"cloudflare","token":"t"}},"apply":[]})");
    expect_parse_fail("missing token", R"({"service":{"cf":{"provider":"cloudflare","token":""}},"apply":[{"interface":"eth0","domain":"example.com"}]})");
    expect_parse_fail("missing aliyun secret", R"({"service":{"ali":{"provider":"aliyun","access_key_id":"ak","access_key_secret":""}},"apply":[{"interface":"eth0","domain":"example.cn"}]})");
    expect_parse_fail("proxy without url", R"({"service":{"cf":{"provider":"cloudflare","token":"t","use_proxy":true}},"apply":[{"interface":"eth0","domain":"example.com"}]})");
    expect_parse_fail("bad proxy", R"({"general":{"proxy":"ftp://127.0.0.1"},"service":{"cf":{"provider":"cloudflare","token":"t"}},"apply":[{"interface":"eth0","domain":"example.com"}]})");
    expect_parse_fail("one label", R"({"service":{"cf":{"provider":"cloudflare","token":"t"}},"apply":[{"interface":"eth0","domain":"localhost"}]})");
    expect_parse_fail("netns without interface", R"({"general":{"urls":["https://ipv6.example"]},"service":{"cf":{"provider":"cloudflare","token":"t"}},"apply":[{"netns":"vpn","domain":"example.com"}]})");
    expect_parse_fail("netns dotdot", R"({"service":{"cf":{"provider":"cloudflare","token":"t"}},"apply":[{"netns":"../vpn","interface":"eth0","domain":"example.com"}]})");
    expect_parse_fail("unknown service", R"({"service":{"cf":{"provider":"cloudflare","token":"t"}},"apply":[{"interface":"eth0","service":"ali","domain":"example.com"}]})");
    expect_parse_fail("multi service missing alias", R"({"service":{"cf":{"provider":"cloudflare","token":"t"},"ali":{"provider":"aliyun","access_key_id":"ak","access_key_secret":"s"}},"apply":[{"interface":"eth0","domain":"example.com"}]})");
    expect_parse_fail("unused service", R"({"service":{"cf":{"provider":"cloudflare","token":"t"},"ali":{"provider":"aliyun","access_key_id":"ak","access_key_secret":"s"}},"apply":[{"interface":"eth0","service":"cf","domain":"example.com"}]})");
    expect_parse_fail("domain object", R"({"service":{"cf":{"provider":"cloudflare","token":"t"}},"apply":[{"interface":"eth0","domain":{"name":"example.com","ttl":60}}]})");
    expect_parse_fail("no interface or urls", R"({"service":{"cf":{"provider":"cloudflare","token":"t"}},"apply":[{"domain":"example.com"}]})");
    expect_parse_ok("urls only", R"({"general":{"urls":["https://ipv6.example"]},"service":{"cf":{"provider":"cloudflare","token":"t"}},"apply":[{"domain":"example.com"}]})");

    if (g_failed > 0) {
        std::println(stderr, "{} test(s) failed", g_failed);
        return 1;
    }
    std::println("ok");
    return 0;
}
