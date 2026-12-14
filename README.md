# gekddns

[![License](https://img.shields.io/badge/license-MIT-blue.svg)](LICENSE)
[![Platform](https://img.shields.io/badge/platform-Linux%20%7C%20FreeBSD-yellow)](wiki/build.md)
[![Standard](https://img.shields.io/badge/C%2B%2B-23-blue)](wiki/build.md)

用 C++23 写的 IPv6 DDNS 客户端。从网卡或 HTTP 接口取出当前 IPv6，更新 Cloudflare 和阿里云的 AAAA 记录。

- 支持 Linux 和 FreeBSD
- 支持 Cloudflare、阿里云 DNS
- Linux 上支持在指定网络命名空间（netns）中探测地址
- 支持多地址源、多域名，以及缓存未变化时的强制刷新

## 快速开始

依赖 CMake 3.20+、C++23 编译器、libcurl、OpenSSL。

```bash
./build.sh
./build/gekddns version

cp config.example.json config.json
./build/gekddns run -c config.json
```

## 文档

完整用法见 [wiki 文档目录](wiki/catalog.md)：

- [构建](wiki/build.md)
- [配置](wiki/configuration.md)
- [运行、参数与缓存](wiki/usage.md)
- [网络命名空间（netns）](wiki/netns.md)
- [systemd 部署](wiki/systemd.md)
- [cron 定时运行](wiki/cron.md)

## 许可

MIT。见 [LICENSE](LICENSE)。

依赖：[nlohmann/json](https://github.com/nlohmann/json)、[argparse](https://github.com/p-ranav/argparse)、[libcurl](https://curl.se/)、[OpenSSL](https://www.openssl.org/)。
