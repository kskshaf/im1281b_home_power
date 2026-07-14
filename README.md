# im1281b_home_power
使用 IM1281B 模块和 Linux 系统(开发板)来监测家里的电源状态。
<br>
实时数据默认写入 `/run/im1281b/data`，告警快照路径为`/run/im1281b/alarm_data`。程序要求 `/run/im1281b/` 已存在且可写，不会自行创建该目录或回退到 `/tmp`。当前数据格式：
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

`alarm_data` 使用与 `data` 完全相同的测量序列化格式。状态机确认状态转换后，将测量副本交给单个通知 worker；worker 串行写入快照并调用通知脚本。恢复时先覆盖恢复样本，通知脚本返回后再原子替换为空文件。通信故障没有新测量时，告警快照为 `ERROR\n`。

### 参考/使用的项目:
- https://github.com/sigrokproject/libserialport
- https://github.com/tree-water/acac
- https://github.com/rxi/log.c

### 构建依赖

需要 C 编译器、GNU Make、pkg-config 和 libserialport 开发包。构建系统通过`pkg-config --cflags --libs libserialport` 查找依赖，不要求安装到 `/usr/local`。

以 Debian/Ubuntu 为例：

```bash
sudo apt install build-essential pkg-config libserialport-dev
```

### 构建和测试

```bash
# 默认生产构建：动态链接 libserialport，输出 build/im1281b_home
make

# 开发构建：使用 -O0 -g3，输出 build/im1281b_home-debug
make debug

# 运行不访问真实串口的 CLI/配置测试及后续协议/状态机测试
make test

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
  --no-web \
  /dev/ttyS0
```

电压阈值必须满足 `power-off < low < high`，所有数值选项均会检查格式和范围。`--clear-energy` 是唯一接受的清零选项；旧的 `clear`、`1`、`true` 等别名不再接受。
状态转换默认需要两个连续的相同候选样本。可通过`--confirmation-samples`、`--voltage-hysteresis`、`--power-hysteresis`和 `--temp-hysteresis` 调整确认次数与恢复迟滞。电压边界固定为：`120V=POWER_OFF`、`190V=NORMAL`、`260V=HIGH`。
告警事件进入容量为 8 的队列，由单个可 join 的 worker 按“写入 `alarm_data`、执行通知脚本、恢复后清空快照”的顺序串行处理。通知期间主循环继续采样；队列满时丢弃新事件并记录错误。收到 SIGINT/SIGTERM 后不会生成通信故障告警，退出时先等待 worker 结束，再关闭串口并将 `data` 原子写为 `NONE\n`。实际邮件发送暂不纳入自动化测试。

### 邮件脚本

worker 调用 `/usr/local/libexec/im1281b/send_mail.sh`，参数只有事件编号和 `alarm_data` 快照路径；使用 `--no-notify` 可完全禁用邮件发送。

`send_mail.sh` 从 `/etc/im1281b/send_mail.env` 读取邮箱和工具配置，示例见 `send_mail.env.example`。脚本一次性读取快照，路径均正确引用；快照缺失会返回错误。事件 7 表示温度恢复，事件 8 表示功率恢复，旧事件 6 仅作兼容保留。脚本使用 GNU `timeout` 限制单次 `msmtp` 调用，默认 8 秒、强制终止等待 2 秒，不进行重试。

本阶段只运行 `bash -n` 和 ShellCheck，不发送或测试真实邮件。
