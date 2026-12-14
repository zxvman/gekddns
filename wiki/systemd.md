# systemd 部署

不使用 systemd 时可参考 [cron 定时运行](cron.md)。

## 宿主机

`/etc/systemd/system/gekddns.service`：

```ini
[Unit]
Description=gekddns DDNS Client
After=network-online.target
Wants=network-online.target

[Service]
Type=oneshot
ExecStart=/usr/local/bin/gekddns run -c /etc/gekddns/config.json
WorkingDirectory=/etc/gekddns

[Install]
WantedBy=multi-user.target
```

`/etc/systemd/system/gekddns.timer`：

```ini
[Unit]
Description=Run gekddns every 10 minutes
Requires=gekddns.service

[Timer]
OnBootSec=5min
OnUnitActiveSec=10min
Unit=gekddns.service

[Install]
WantedBy=timers.target
```

```bash
sudo systemctl daemon-reload
sudo systemctl enable --now gekddns.timer
```

## vpn namespace

`/etc/systemd/system/gekddns-vpn.service`：

```ini
[Unit]
Description=gekddns for vpn netns
After=vpn.target
Wants=vpn.target

[Service]
Type=oneshot
User=root
ExecStart=/usr/local/bin/gekddns run -c /etc/gekddns/vpn.json --netns vpn
```

`/etc/systemd/system/gekddns-vpn.timer`：

```ini
[Timer]
OnBootSec=2min
OnUnitActiveSec=5min
Persistent=true
```

日志在 stdout。systemd 下用 `journalctl -u gekddns.service` 查看。

[返回文档目录](catalog.md)
