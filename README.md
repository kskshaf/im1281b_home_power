# im1281b_home_power
使用 IM1281B 模块和 Linux 系统(开发板)来监测市电状态。
<br>
实时数据默认写入 `/run/im1281b/data`，告警快照路径为`/run/im1281b/alarm_data`，要求 `/run/im1281b/` 已存在且可写
当前数据格式：
```bash
U=232.8
I=0.23
P=42.0
E=1.234
PF=0.801
T=35.5
F=50.0
```

`data` 只会以原子替换方式发布下列三种完整内容：

- 上述 `U/I/P/E/PF/T/F` 测量值，最后一行以换行结束。
- 通信或协议数据错误时为 `ERROR\n`。
- 正常停止监测时为 `NONE\n`。

串口打开、读写或超时故障不会立即结束监测进程。程序关闭失效端口后重新解析设备路径并重开，默认从 500ms 开始指数退避，最长等待 30s；首次有效采样后退避恢复到初始值。连续通信失败和连续恢复样本仍使用 `--confirmation-samples` 确认，因此同一故障期间只产生一次通信故障事件，恢复后只产生一次恢复事件。协议错误不关闭端口，并按第 1、2、4、8……次连续错误限流记录。

`alarm_data` 使用与 `data` 完全相同的测量序列化格式。状态机确认状态转换后，将测量副本交给单个通知 worker；worker 串行写入快照并调用通知脚本。恢复时先覆盖恢复样本，通知脚本返回后再原子替换为空文件。通信故障没有新测量时，告警快照为 `ERROR\n`。

### 参考/使用的项目:
- https://github.com/sigrokproject/libserialport
- https://github.com/tree-water/acac
- https://github.com/rxi/log.c

### 构建依赖

需要 C 编译器、GNU Make、pkg-config 和 libserialport 开发包；运行完整测试还需要 Python 3，ShellCheck 用于检查邮件适配器。构建系统通过`pkg-config --cflags --libs libserialport` 查找依赖，不要求安装到 `/usr/local`。

以 Debian/Ubuntu 为例：

```bash
sudo apt install build-essential pkg-config libserialport-dev python3 shellcheck
```

### 构建和测试

```bash
# 默认生产构建：动态链接 libserialport，输出 build/im1281b_home
make

# 开发构建：使用 -O0 -g3，输出 build/im1281b_home-debug
make debug

# 运行不访问真实串口的 CLI/配置测试及后续协议/状态机测试
make test

# 对协议解析器运行确定性的短时随机输入测试
make fuzz

# 以 AddressSanitizer/UndefinedBehaviorSanitizer 运行测试和 fuzz
make sanitize

# 删除 build/ 中的生成物
make clean
```

`build.sh` 是以上入口的兼容包装：

```bash
./build.sh build
./build.sh debug
./build.sh test
```

`make test` 会运行 CLI、配置、协议、状态机、文件输出和信号处理测试；这些测试不访问真实串口，也不启动 `send_mail.sh` 或 `msmtp`。

GitHub Actions 配置位于 `.github/workflows/ci.yml`，执行动态构建、上述无硬件测试、ASan/UBSan、协议 fuzz、ShellCheck 和 systemd unit 校验。CI 不访问真实串口、不执行 `--clear-energy`，也不启动邮件或其他外部推送。

静态构建必须显式请求，并要求系统已经安装 `libserialport.a` 及其静态依赖：

```bash
make static
# 或 ./build.sh static
```

缺少静态版 libserialport 时，静态构建会给出明确错误；这不影响默认动态构建。

### 使用

程序目前默认按 root 用户运行。参数解析在日志、网页和串口操作之前完成；参数错误返回状态码 2。程序只通过 SIGINT 或 SIGTERM 停止，不再创建或检查 KEEP 文件。

```bash
./build/im1281b_home /dev/ttyS0

# 清零模块累计电能后退出
./build/im1281b_home /dev/ttyS0 --clear-energy

# 查看完整命令行参数；这两个命令不会访问日志、网页或串口
./build/im1281b_home --help
./build/im1281b_home --version

# 禁用可选网页输出和文件日志
./build/im1281b_home --no-web --no-log /dev/ttyS0
```

运行文件路径和通知脚本路径固定，不接受命令行覆盖。仍可调整串口参数和告警阈值，例如：

```bash
./build/im1281b_home \
  --baud-rate 4800 \
  --timeout-ms 1000 \
  --reconnect-initial-ms 500 \
  --reconnect-max-ms 30000 \
  --no-web \
  /dev/ttyS0
```

电压阈值必须满足 `power-off < low < high`，所有数值选项均会检查格式和范围。`--clear-energy` 是唯一接受的清零选项；旧的 `clear`、`1`、`true` 等别名不再接受。
状态转换默认需要两个连续的相同候选样本。可通过`--confirmation-samples`、`--voltage-hysteresis`、`--power-hysteresis`和 `--temp-hysteresis` 调整确认次数与恢复迟滞。电压边界固定为：`120V=POWER_OFF`、`190V=NORMAL`、`260V=HIGH`。
重连初始等待可通过 `--reconnect-initial-ms` 调整（100ms–600000ms），最大等待通过 `--reconnect-max-ms` 调整（1000ms–600000ms），且初始值不得大于最大值。日志使用 `category=config`、`serial open`、`read/write timeout`、`serial I/O`、`protocol`、`output` 和 `notification` 区分故障，并为通信故障记录端口、重试次数、下一次等待和系统错误文本；日志不会包含邮件配置内容。
告警事件进入容量为 8 的队列，由单个可 join 的 worker 按“写入 `alarm_data`、执行通知脚本、恢复后清空快照”的顺序串行处理。通知期间主循环继续采样；队列满时丢弃新事件并记录错误。收到 SIGINT/SIGTERM 后不会生成通信故障告警，退出时先等待 worker 结束，再关闭串口并将 `data` 原子写为 `NONE\n`。实际邮件发送暂不纳入自动化测试。

### 邮件脚本

worker 调用 `/usr/local/libexec/im1281b/send_mail.sh`，参数只有事件编号和 `alarm_data` 快照路径；使用 `--no-notify` 可完全禁用邮件发送。

`send_mail.sh` 从 `/etc/im1281b/send_mail.env` 读取邮箱和工具配置，示例见 `send_mail.env.example`。脚本一次性读取快照，路径均正确引用；快照缺失会返回错误。事件 7 表示温度恢复，事件 8 表示功率恢复，事件 10 表示 IM1281B 通信故障，事件 13 表示通信恢复，旧事件 6 仅作兼容保留。脚本使用 GNU `timeout` 限制单次 `msmtp` 调用，默认 8 秒、强制终止等待 2 秒，不进行重试。

本阶段只运行 `bash -n` 和 ShellCheck，不发送或测试真实邮件。

### systemd 部署

默认 unit 为 `packaging/systemd/im1281b-home.service`，以 root 运行并将日志写入 journald。systemd 使用 `RuntimeDirectory=im1281b` 创建 `/run/im1281b/`；停止服务后该目录及其中的 `data`、`alarm_data` 会被删除。程序本身不会创建目录，也不会回退到 `/tmp`。不需要为 `/run/im1281b` 配置 tmpfiles.d。

先构建并安装：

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

unit 默认使用 `/dev/ttyS0`。设备名因发行版和开发板而异；如果实际设备不同，必须同时修改 `ExecStart` 和 `DeviceAllow`：

```bash
sudo systemctl edit --full im1281b-home.service
sudo systemctl daemon-reload
sudo systemctl enable --now im1281b-home.service
```

常用管理命令：

```bash
systemctl status im1281b-home.service
journalctl -u im1281b-home.service -f
sudo systemctl stop im1281b-home.service
sudo systemctl start im1281b-home.service
```

正常启动后可检查运行目录；默认应为 `root:root`、模式 `0755`：

```bash
stat -c '%U:%G %a %n' /run/im1281b
```

清零累计电能会永久修改真实模块寄存器，必须先停止服务并人工确认串口设备无误：
```bash
sudo systemctl stop im1281b-home.service
sudo /usr/local/bin/im1281b_home --clear-energy \
  --no-log --no-web --no-notify /dev/ttyS0
```

### 可选：普通用户运行
普通用户模式不是默认安装要求。先检查实际设备的所有者、属组和权限，不要假设所有系统都使用 `dialout` 或 `/dev/ttyS0`：

```bash
stat -c '%n owner=%U group=%G mode=%a' /dev/ttyS7
ls -l /dev/ttyS7
```

如果设备属组确实为 `dialout`，可将运行用户加入该组；修改后必须重新登录，再用 `id` 验证：
```bash
sudo usermod -aG dialout myuser
# 完全退出登录并重新登录
id myuser
```

然后创建 override。以下示例同时把设备改为 `/dev/ttyS7`；`RuntimeDirectory` 会自动归运行用户所有，模式收紧为 `0750`：

```ini
# sudo systemctl edit im1281b-home.service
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

普通用户还需要执行 `/usr/local/libexec/im1281b/send_mail.sh`，并读取 `/etc/im1281b/send_mail.env` 及其 `msmtp` 配置。如果不需要邮件，可在 override 的 `ExecStart` 中增加 `--no-notify`，避免授予这些额外权限。不要给运行用户无关目录的写权限。

如果设备节点权限由 udev 管理，可按准确设备名设置最小规则。例如确认目标确实是 `ttyS7` 后：

```udev
# /etc/udev/rules.d/99-im1281b-ttyS7.rules
SUBSYSTEM=="tty", KERNEL=="ttyS7", GROUP="dialout", MODE="0660"
```

```bash
sudo udevadm control --reload-rules
sudo udevadm trigger --subsystem-match=tty --sysname-match=ttyS7
```

规则中的设备名和属组必须按本机实际情况调整。不要长期使用 `chmod 666 /dev/tty*`。

### 架构

模块职责和数据流见 [docs/architecture.md](docs/architecture.md)。核心路径保持为：串口读取 → 协议解析 → 状态机 → 原子数据输出/有界通知队列 → 单通知 worker。

### 故障排查

- 启动时报 `data output directory ... is unavailable`：确认服务通过 `RuntimeDirectory=im1281b` 启动；直接运行程序前必须由部署工具准备 `/run/im1281b/`，程序不会自行创建或回退到 `/tmp`。
- 持续出现 `category=serial open`：核对设备名、设备节点权限、systemd `DeviceAllow=` 和运行用户所属设备组。
- 出现 `category=read/write timeout` 或 `category=protocol`：检查模块供电、TX/RX 接线、波特率和共地；日志中的 `retry`、`next_retry_ms` 与系统错误文本可用于判断恢复进度。
- `data` 为 `ERROR`：当前没有有效通信样本；恢复并连续取得确认样本后会重新发布测量值。正常停止后应为 `NONE`。
- 通知失败：检查 `/etc/im1281b/send_mail.env`、快照读取权限以及 `msmtp`/`timeout` 是否可执行。脚本正确引用包含空格的路径；快照缺失会返回错误，快照内容为 `ERROR` 时字段保持 `None`。`msmtp` 失败或超时会返回非零并记录错误，不会无限重试。

### 人工硬件验收

以下步骤必须人工执行，不属于 CI。除最后单独列出的清零步骤外，建议始终使用 `--no-notify`，避免发送真实邮件。

1. 用 `stat` 或 `ls -l` 确认实际串口及其权限，停止 systemd 服务，确认测试二进制、设备名和 `/run/im1281b/` 均正确。
2. 使用 `--no-log --no-web --no-notify` 启动监测，检查 `data` 的七个字段与模块实际电压、频率等读数相符。
3. 断开模块通信或供电，等待连续失败被确认；应只出现一次通信故障事件，日志显示有上限指数退避。恢复连接后，进程无需重启即可恢复数据，并只出现一次通信恢复事件。
4. 在禁用通知的前提下，临时使用安全的测试阈值触发电压、功率或温度事件，检查连续样本确认、恢复迟滞及 `alarm_data` 快照。测试后恢复默认阈值。
5. 发送 SIGTERM 或 SIGINT，确认进程正常退出且 `data` 为 `NONE`；可按需使用 Valgrind 检查完整运行和退出路径。

电能清零是独立且不可逆的人工测试，绝不能加入 CI。执行者必须先停止监测服务，核对真实串口，记录当前累计电能，并明确确认允许永久清零后，才可执行：

```bash
sudo /usr/local/bin/im1281b_home --clear-energy \
  --no-log --no-web --no-notify /dev/ttyS0
```

命令中的设备名必须替换为已人工确认的实际模块串口。
