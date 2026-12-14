# 网络命名空间（仅 Linux）

程序仍在宿主机里跑。设了 `netns` 之后，只有取地址发生在那个 namespace 里：网卡枚举和 HTTP 回显都进去，Cloudflare 和阿里云的 API 留在宿主机。服务商 API 不依赖本机出口，而且 namespace 里可能没有外网。

```json
{
  "general": {
    "urls": ["https://ipv6.icanhazip.com", "https://6.ipw.cn"]
  },
  "service": {
    "cf": {
      "provider": "cloudflare",
      "token": "Cloudflare API Token"
    }
  },
  "apply": [
    { "netns": "vpn", "interface": "vpn-mv", "domain": "vpn.example.com" }
  ]
}
```

宿主机源省略 `netns`。一份配置里要同时更新宿主机和 vpn 时写两条 `apply`。同一个地址源失败只跳过它的记录，其它源继续。

命令行 `--netns vpn` 在单源文件里覆盖配置；在多源文件里只跑那个 netns。宿主机源用 `--source host`。名字只允许字母、数字、`_`、`.`、`-`，最长 64，禁止 `..`。绝对路径规范化之后必须仍在 `/run/netns/` 下面。FreeBSD 上只要写了 `netns` 就会报错 `netns is only supported on Linux`。

需要 root，或者 `CAP_SYS_ADMIN`（`setns`）。不要给二进制加 setuid。

宿主机的 `/etc/resolv.conf` 经常指向 `127.0.0.53`。这个地址在目标 namespace 里是它自己的环回，没有人听，HTTP 回显的域名会解析失败。进入 namespace 之后会先 `unshare` 出一个新的挂载命名空间，再把 `/etc/netns/<名字>/resolv.conf` 绑到进程看到的 `/etc/resolv.conf`。没有这份文件时，改用可读的 `/usr/local/etc/resolv.conf`。两份都没有就在 stderr 警告并继续。`unshare` 失败时不会做绑定，避免改到宿主机的 resolv.conf。

探测失败不会退回宿主机的网卡或 HTTP 接口，避免把宿主机地址写进 DNS。失败时不写缓存、不更新记录。

| 退出码 | 含义 |
|--------|------|
| 10 | netns 不存在 |
| 11 | 权限不够，需要 root 或 `CAP_SYS_ADMIN` |
| 12 | namespace 里没有可用的全局 IPv6，API 兜底也失败 |
| 13 | 网卡不存在，而且 API 兜底失败 |
| 14 | 子进程输出无法解析，或地址不是全局单播 |

`__probe` 是内部子命令，stdout 只有一行 JSON。

## 排错

- 退出码 10：`ip netns list` 里没有这个名字，或 `/run/netns/<名字>` 不存在。
- 退出码 11：用 root 跑，或给进程 `CAP_SYS_ADMIN`。
- 退出码 12：`ip netns exec vpn ip -6 addr show dev vpn-mv`。只有 ULA（`fc00::/7`）会被拒绝。
- API 兜底解析不了域名：准备 `/etc/netns/vpn/resolv.conf`。
- 对照地址：`ip netns exec vpn ip -6 -o addr show dev vpn-mv`。

systemd 部署示例见 [systemd 部署](systemd.md)。

[返回文档目录](catalog.md)
