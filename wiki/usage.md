# 运行、参数与缓存

## 运行

```bash
./build/gekddns run -c config.json
./build/gekddns run -c /etc/gekddns/config.json -d /etc/gekddns
```

| 参数 | 简写 | 默认 | 说明 |
|------|------|------|------|
| `--config` | `-c` | 无 | 配置文件 |
| `--dir` | `-d` | 配置文件所在目录 | 缓存目录 |
| `--ignore` | `-i` | false | 忽略缓存，强制更新，并且不写缓存 |
| `--timeout` | `-t` | 300 | 超时（秒） |
| `--netns` | | 配置文件里的 `netns` | 只有一个地址源时覆盖配置；多个地址源时只跑这个 netns |
| `--source` | | 全部源 | 只跑这个地址源。宿主机源是 `host` |

`version` 打印版本。

## 地址选择

选出地址时丢掉链路本地、ULA、环回和已弃用地址。剩下的全局单播里，取 preferred lifetime 最长的。生命周期用内核原始的 pltime/vltime，和 `ifconfig` 不加 `-L` 时一致。`0xffffffff` 视为永久。

## 缓存与强制刷新

IP 没变且距该源上次完整成功更新不足 6 小时则跳过更新，最后一行是 `[SUCCESS] Done: source=<id> IPv6 ... is unchanged, DNS update skipped`。

为了让外网调试时 DNS 记录也能定期刷新，每个地址源固定每 6 小时（每天约 4 次）自动忽略缓存，强制执行一次更新，无需配置。上次完整成功更新的 UTC 时间戳保存在同目录的 `cache.refresh.json`（JSON 对象，按 source id 记录，权限 0600）。该源全部记录更新成功时才会写 `cache.lastip` 和 `cache.refresh.json`，日志是 `[SUCCESS] Done: source=<id> N record(s) updated, 0 failed`（到期强制刷新时还会先记一条 `Force refresh due ...` 的 INFO）；有记录失败则不写任何缓存，下次运行继续重试。

`--ignore` 不写缓存，也不重置刷新计时。多个源时再打一行汇总。单源时 `cache.lastip` 仍是裸 IP；多个源时写成 JSON 对象。`-d` 可以改目录。旧的「时间 IP」多行缓存仍能读出最后一条。

[返回文档目录](catalog.md)
