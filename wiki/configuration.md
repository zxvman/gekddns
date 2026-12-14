# 配置

```bash
cp config.example.json config.json
```

配置分三块：`general`、`service`、`apply`。不用的服务商别名整段删掉。记录类型固定是 AAAA。日志打到 stdout，由 systemd 或 cron 收。

```json
{
  "general": {
    "proxy": "",
    "urls": [
      "https://ipv6.icanhazip.com",
      "https://6.ipw.cn"
    ]
  },
  "service": {
    "cf": {
      "provider": "cloudflare",
      "token": "Cloudflare API Token",
      "zone_id": "",
      "ttl": 180,
      "proxied": false,
      "use_proxy": false
    },
    "ali": {
      "provider": "aliyun",
      "access_key_id": "AccessKey ID",
      "access_key_secret": "AccessKey Secret",
      "ttl": 600,
      "use_proxy": false
    }
  },
  "apply": [
    {
      "interface": "vtnet0",
      "service": "cf",
      "domain": ["www.example.com", "home.example.com"]
    },
    {
      "interface": "vtnet0",
      "service": "ali",
      "domain": "www.example.cn"
    }
  ]
}
```

| 字段 | 含义 |
|------|------|
| `general.proxy` | 可选。DNS API 代理，支持 `http`、`https`、`socks5`、`socks5h` |
| `general.urls` | 可选。网卡获取失败时按顺序尝试的 HTTP 地址。这些请求不走代理，也没有真实的地址生命周期 |
| `service.<别名>.provider` | `cloudflare` 或 `aliyun` |
| `token` | Cloudflare API Token，需要 `Zone:DNS:Edit` |
| `access_key_id` / `access_key_secret` | 阿里云密钥，需要 `AliyunDNSFullAccess` |
| `zone_id` | 仅 Cloudflare。留空则查询后写入 `cache.zoneid.json`，不回写配置文件 |
| `ttl` | 可选。Cloudflare 缺省 180，阿里云缺省 600 |
| `proxied` | 仅 Cloudflare，是否开启橙云，默认 false |
| `use_proxy` | 为 true 时，这个服务商的 API 请求走 `general.proxy` |
| `apply[].netns` | 可选，仅 Linux。省略则在宿主机上取地址。名字对应 `/run/netns/<名字>`，也可以写该目录下的绝对路径。非空时必须同时写 `interface` |
| `apply[].interface` | 网卡名。Linux 上例如 `eth0`，FreeBSD 上例如 `vtnet0`。和 `urls` 至少写一个。设了 `netns` 时必填 |
| `apply[].service` | 指向 `service` 的别名。只有一个服务商时可以省略 |
| `apply[].domain` | FQDN：字符串，或字符串数组。`example.com` 是根域名，`www.example.com` 的主机记录是 `www` |

TTL、橙云、zone、`use_proxy` 写在 `service` 里。要换一套参数就再写一个别名。`domain` 只放名字。同一 `(netns, interface)` 出现在多条 `apply` 里时只探测一次 IPv6。

`example.com.cn` 这种多段公共后缀的根域名，和它下面的主机无法从名字本身区分开。根域名请写成只有两段的名字，或者把主机写在最左边，例如 `www.example.com.cn`。

netns 配置示例与详细说明见 [网络命名空间](netns.md)。

[返回文档目录](catalog.md)
