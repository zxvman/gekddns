# cron 定时运行（非 systemd）

程序把日志打到 stdout，用 cron 时自行重定向到日志文件或交给 syslog。下面示例中的二进制路径、配置路径和日志路径按实际安装位置调整。

## 宿主机

以 root 的 crontab 为例（`sudo crontab -e`），每 10 分钟跑一次：

```cron
*/10 * * * * /usr/local/bin/gekddns run -c /etc/gekddns/config.json -d /etc/gekddns >> /var/log/gekddns.log 2>&1
```

FreeBSD 的 `/etc/crontab` 每行多一个用户字段，系统级定时任务写在那里：

```cron
*/10 * * * * root /usr/local/bin/gekddns run -c /etc/gekddns/config.json -d /etc/gekddns >> /var/log/gekddns.log 2>&1
```

## vpn namespace（仅 Linux）

进入 netns 需要 root 或 `CAP_SYS_ADMIN`，用 root 的 crontab 或 `/etc/crontab`：

```cron
*/5 * * * * /usr/local/bin/gekddns run -c /etc/gekddns/vpn.json --netns vpn >> /var/log/gekddns-vpn.log 2>&1
```

单源配置文件里同时写了 `"netns"`，可以省略 `--netns vpn`；多源配置不要加 `--netns`，直接按配置里的各源运行。

## 注意

- cron 的 PATH 通常很短，命令和文件都建议写绝对路径。
- 日志文件不会自动轮转，长期运行请配合 `logrotate`，或在 crontab 里用 `logger` 转给 syslog。
- 需要临时忽略缓存强制更新时，在 `run` 命令后加 `--ignore`。
- 完整配置和缓存行为见 [配置](configuration.md)、[运行、参数与缓存](usage.md)。
