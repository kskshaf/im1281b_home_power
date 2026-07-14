# im1281b_home_power

在 Linux 开发板上读取 IM1281B，监测市电、电压、功率和模块温度，并提供文件输出与邮件告警。

## 运行数据

systemd 负责创建 `/run/im1281b/`；程序不会自行创建目录，也不会回退到 `/tmp`。

- `/run/im1281b/data`：实时数据
- `/run/im1281b/alarm_data`：告警或恢复瞬间的快照

测量格式：

```text
U=232.8
I=0.23
P=42.0
E=1.234
PF=0.801
T=35.5
F=50.0
```

`data` 通过原子替换发布，内容始终为完整测量值、`ERROR\n` 或 `NONE\n`。正常停止时写入 `NONE`。

状态转换确认后，单个通知 worker 先将事件携带的测量副本写入 `alarm_data`，再调用通知脚本。恢复事件处理完成后，`alarm_data` 被原子清空；无测量值的通信故障写入 `ERROR`。实时数据更新不会改变已排队的快照。

串口故障不会立即结束进程。程序关闭端口并按 500ms、1s、2s……指数退避重开，最长等待 30s；有效采样后重置退避。同一通信故障和恢复各产生一次事件，重复协议错误按第 1、2、4、8……次限流记录。

## 构建与测试

Debian/Ubuntu：

```bash
sudo apt install build-essential pkg-config libserialport-dev python3 shellcheck
```

```bash
make          # 动态链接生产构建：build/im1281b_home
make debug    # 调试构建：build/im1281b_home-debug
make test     # 无真实串口的单元、CLI 和恢复测试
make fuzz     # 10 万次确定性协议随机输入
make sanitize # ASan/UBSan 测试和 fuzz
make clean    # 只删除 build/ 生成物
```

`build.sh` 是 `build`、`debug` 和 `test` 的兼容入口。静态构建需系统提供 `libserialport.a`：

```bash
make static
```

CI 位于 `.github/workflows/ci.yml`，执行动态构建、无硬件测试、ASan/UBSan、协议 fuzz、ShellCheck 和 systemd unit 校验。CI 不访问真实串口、不清零电能，也不发送邮件。

## 使用

```bash
./build/im1281b_home /dev/ttyS0
./build/im1281b_home --no-log --no-web --no-notify /dev/ttyS0
./build/im1281b_home --help
./build/im1281b_home --version
```

要点：

- 默认按 root 运行；参数错误返回状态码 2。
- 仅通过 SIGINT 或 SIGTERM 停止，不使用 KEEP 文件。
- 数据、日志、网页和通知脚本路径固定；串口参数、阈值、迟滞和确认次数可通过 CLI 调整。
- 电压阈值必须满足 `power-off < low < high`。
- 默认连续 2 个相同候选样本才确认状态转换。
- 电压边界：`120V=POWER_OFF`、`190V=NORMAL`、`260V=HIGH`。
- 重连初始等待范围为 100–600000ms，最大等待范围为 1000–600000ms，且初始值不得大于最大值。

配置示例：

```bash
./build/im1281b_home \
  --baud-rate 4800 \
  --timeout-ms 1000 \
  --confirmation-samples 2 \
  --reconnect-initial-ms 500 \
  --reconnect-max-ms 30000 \
  --no-web \
  /dev/ttyS0
```

日志以 `config`、`serial open`、`read/write timeout`、`serial I/O`、`protocol`、`output` 和 `notification` 分类，并记录端口、重试次数、等待时间及系统错误；不会记录邮件凭据。

## 邮件适配器

通知 worker 调用 `/usr/local/libexec/im1281b/send_mail.sh`，参数为事件编号和 `alarm_data` 路径。`--no-notify` 可完全禁用通知。

脚本从 `/etc/im1281b/send_mail.env` 读取配置，示例见 `send_mail.env.example`。事件 7/8 分别表示温度/功率恢复，10/13 表示 IM1281B 通信故障/恢复；事件 6 仅为兼容保留。

脚本一次读取快照，使用 GNU `timeout` 将 `msmtp` 限制为 8 秒，并在 2 秒后强制终止，不重试。当前适配器只做语法和 ShellCheck 验证，未测试真实投递；未来更换推送后端时仍需补充接口和投递测试。

## systemd 部署

默认 unit 为 `packaging/systemd/im1281b-home.service`，以 root 运行，日志写入 journald，并通过 `RuntimeDirectory=im1281b` 管理 `/run/im1281b/` 的生命周期。

安装：

```bash
make
sudo install -Dm0755 build/im1281b_home /usr/local/bin/im1281b_home
sudo install -Dm0755 send_mail.sh /usr/local/libexec/im1281b/send_mail.sh
sudo install -Dm0644 packaging/systemd/im1281b-home.service \
  /etc/systemd/system/im1281b-home.service
sudo install -d -m0750 /etc/im1281b
sudo install -m0640 send_mail.env.example /etc/im1281b/send_mail.env
sudoedit /etc/im1281b/send_mail.env
```

unit 默认使用 `/dev/ttyS0`。实际设备不同时，必须同时修改 `ExecStart` 和 `DeviceAllow`：

```bash
sudo systemctl edit --full im1281b-home.service
sudo systemctl daemon-reload
sudo systemctl enable --now im1281b-home.service
```

管理与检查：

```bash
systemctl status im1281b-home.service
journalctl -u im1281b-home.service -f
sudo systemctl stop im1281b-home.service
sudo systemctl start im1281b-home.service
stat -c '%U:%G %a %n' /run/im1281b
```

默认运行目录应为 `root:root 0755`，停止服务后由 systemd 删除。

## 可选：普通用户运行

先确认设备属组，不要假设所有系统都使用 `dialout` 或 `/dev/ttyS0`：

```bash
stat -c '%n owner=%U group=%G mode=%a' /dev/ttyS7
ls -l /dev/ttyS7
```

若设备属组为 `dialout`：

```bash
sudo usermod -aG dialout myuser
# 重新登录后验证
id myuser
```

systemd override 示例：

```ini
[Service]
User=myuser
Group=myuser
SupplementaryGroups=dialout
RuntimeDirectory=im1281b
RuntimeDirectoryMode=0750

ExecStart=
ExecStart=/usr/local/bin/im1281b_home --no-log --no-web /dev/ttyS7

DeviceAllow=
DeviceAllow=/dev/ttyS7 rw
```

不需要邮件时建议增加 `--no-notify`。否则该用户还需读取邮件配置并执行通知脚本，但不应获得无关目录权限。

最小 udev 规则示例：

```udev
SUBSYSTEM=="tty", KERNEL=="ttyS7", GROUP="dialout", MODE="0660"
```

```bash
sudo udevadm control --reload-rules
sudo udevadm trigger --subsystem-match=tty --sysname-match=ttyS7
```

规则必须按实际设备调整；不要长期使用 `chmod 666 /dev/tty*`。

## 故障排查

| 现象 | 检查项 |
| --- | --- |
| 运行目录不可用 | 确认由 systemd 创建 `/run/im1281b/`；程序不会自行创建 |
| `category=serial open` | 设备名、节点权限、用户属组及 `DeviceAllow=` |
| `read/write timeout` 或 `protocol` | 模块供电、TX/RX、波特率和共地 |
| `data` 为 `ERROR` | 当前无有效样本；通信恢复后会重新发布测量值 |
| 通知失败 | 邮件配置、快照权限及 `msmtp`/`timeout` 路径 |

通知脚本正确引用包含空格的路径。快照缺失时返回错误；快照为 `ERROR` 时测量字段显示 `None`；投递失败或超时返回非零，不会无限重试。

## 人工硬件验收

以下步骤不属于 CI，建议全程使用 `--no-notify`：

1. 确认串口、权限、测试二进制和 `/run/im1281b/`。
2. 检查 `data` 的七个字段是否符合实际读数。
3. 断开并恢复模块，确认故障/恢复事件各一次，且进程无需重启。
4. 使用安全的临时阈值检查连续确认、恢复迟滞和 `alarm_data` 快照，随后恢复默认值。
5. 发送 SIGINT/SIGTERM，确认正常退出且 `data` 为 `NONE`；可使用 Valgrind 检查内存。

### 电能清零

清零会永久修改真实模块数据，绝不能加入 CI。执行前必须停止服务、核对串口、记录当前电能，并由操作者明确确认：

```bash
sudo systemctl stop im1281b-home.service
sudo /usr/local/bin/im1281b_home --clear-energy \
  --no-log --no-web --no-notify /dev/ttyS0
```

必须将设备名替换为已人工确认的真实串口。

## 架构与参考

数据流和模块职责见 [docs/architecture.md](docs/architecture.md)。

- [libserialport](https://github.com/sigrokproject/libserialport)
- [acac](https://github.com/tree-water/acac)
- [log.c](https://github.com/rxi/log.c)
