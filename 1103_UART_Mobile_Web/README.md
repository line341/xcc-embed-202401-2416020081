# 实验四　串口上报与手机网页监测（1103_UART_Mobile_Web）

星火 STM32F407ZET6 开发板采集 DHT11 温湿度，经 USART1（板载 USB 串口桥）以文本协议上报电脑；
电脑端 Python 上位机缓存最新样本并提供 HTTP 服务，手机浏览器接入同一热点即可实时查看温湿度、
连接状态、趋势曲线与更新时间，并可一键校时（电脑日期 → 板卡）。

本目录为可直接编译、可直接运行的完整提交包。

---

## 1. 目录结构

```
1103_UART_Mobile_Web/
├── 1103_UART_Mobile_Web.ioc          # CubeMX 工程配置（引脚/时钟/外设）
├── 1103_UART_Mobile_Web.mxproject    # CubeMX 版本与固件包记录
├── Core/
│   ├── Inc/                          # 应用头文件（app/dht11/lcd/font 等）
│   └── Src/                          # main.c、dht11.c、lcd.c、usart.c、tim.c、gpio.c、it.c、msp.c
├── Drivers/                          # STM32F4xx HAL + CMSIS（CubeMX 生成，未裁剪）
├── MDK-ARM/
│   ├── 1103_UART_Mobile_Web.uvprojx   # Keil 工程（双击打开）
│   ├── 1103_UART_Mobile_Web.uvoptx   # Keil 调试/下载配置（CMSIS-DAP）
│   ├── startup_stm32f407xx.s
│   ├── RTE/
│   └── 0301 Template/
│       ├── 1103_UART_Mobile_Web.hex   # 构建产物：可直接烧录
│       ├── 1103_UART_Mobile_Web.axf   # 构建产物：带调试信息
│       ├── 1103_UART_Mobile_Web.map   # 构建产物：链接映射表
│       └── 1103_UART_Mobile_Web.sct   # 分散加载文件
├── 上位机/
│   ├── server.py                     # 串口 → HTTP 网关（含缓存、校时、重连）
│   ├── selftest.py                   # 软件模拟自测（不接硬件）
│   ├── requirements.txt              # pyserial>=3.5
│   └── static/index.html             # 手机端页面（深色、大字号、趋势图）
├── docs/
│   ├── EVIDENCE.md                   # 实测证据：串口原文、API、时间线
│   ├── AI_ASSIST.md                  # 大模型辅助记录（采纳/修改/验证）
│   └── screenshots/                  # 电脑与手机截图（命名规范见该目录 README）
├── 报告/
│   └── 实验四_串口上报与手机网页监测.docx
└── 使用说明.txt                      # 逐步操作手册（从装依赖到排错）
```

---

## 2. 硬件连接

| 项目 | 连接 |
|---|---|
| 开发板 | 星火 STM32F407ZET6（Keil 器件型号 STM32F407ZETx） |
| LCD | 2.8" TFT 240×320，FSMC Bank1 NOR/SRAM（地址 0x6C000000） |
| DHT11 | 数据脚 **PC13**，外部中断双边沿 + DWT 测脉宽解码 |
| 串口 | **USART1：PA9(TX) / PA10(RX)**，115200 8N1，经板载 USB 转串口 |
| 按键 | **PE0**，上拉输入，下降沿中断（短按切调时对象，长按加 1） |
| 下载/调试 | 板载 CMSIS-DAP，SWD 接口 |

> 板子无需 Wi-Fi 模块。网络部分全部由电脑上位机承担，开发板只负责"采集 + 串口上报 + 接收校时"。

---

## 3. 串口协议（USART1，115200 8N1，每条以 `\n` 结尾）

| 方向 | 报文 | 含义 |
|---|---|---|
| 板 → 电脑 | `ENV,<seq>,<temp>,<hum>,OK` | 有效温湿度样本，seq 递增；如 `ENV,15,24.2,47.0,OK` |
| 板 → 电脑 | `ERR,DHT11,<code>` | 采集失败（校验错/超时/无应答），保留上次有效值 |
| 板 → 电脑 | `ACK,<累计计数>` | 每收到 1 字节回一条，用于组包边界探测 |
| 板 → 电脑 | `TIME,OK` / `TIME,INVALID` | 每收满 7 字节校时帧回一条 |
| 电脑 → 板 | 7 字节 `[年,月,日,星期,时,分,秒]` | 无帧头，靠 ACK 计数对齐边界 |

**为什么不能沿用旧版二进制 ACK 方式读取**：旧版上位机把回传当作单个原始字节计数，一旦
USB 插拔或上位机重启造成串口缓冲错位，读到的字节流与"ACK 计数"失去一一对应，之后每条
都错位，无法自恢复。本版把 ACK 改为文本行 `ACK,<n>\n`，上位机可以按行解析、按 `\n` 重新
同步；再用 `0xFF` 探测把 7 字节边界对齐后才发真实日期，从而做到"错位可检测、可恢复"。

---

## 4. 编译（Keil MDK）

1. 双击 `MDK-ARM/1103_UART_Mobile_Web.uvprojx`。
2. 工具链：**ARM Compiler 5（V5.06 update 3）**，C99，勾选 MicroLIB。
3. `Project → Rebuild all target files`。
4. 期望输出：

```
Program Size: Code=12358 RO-data=16938 RW-data=120 ZI-data=1912
"1103_UART_Mobile_Web.axf" - 0 Error(s), 0 Warning(s).
```

5. 生成物路径：`MDK-ARM/0301 Template/1103_UART_Mobile_Web.hex`（本包已附该产物，可跳过编译直接烧录）。

> 若换电脑编译：Keil 需装 `Keil.STM32F4xx_DFP`（本工程使用 2.14.0）与 ARMCC 5；
> 器件选 STM32F407ZETx，否则会提示 device not found。

---

## 5. 烧录

**方式 A：Keil 图形界面**
1. USB 线连接板子（同时供电与串口）。
2. `Flash → Download`，调试器选 **CMSIS-DAP**（不要选 ST-LINK）。
3. 下载完按一下复位键。

**方式 B：命令行 pyocd（Keil 下载异常时）**
```bash
python -m pip install pyocd
python -m pyocd list
python -m pyocd flash --target stm32f412xe "MDK-ARM/0301 Template/1103_UART_Mobile_Web.hex"
```
> 实测 F407 板用 `stm32f412xe` 目标可正常烧录（同为 1MB Flash 的 F4 算法）；
> 若你的 pyocd 版本报错，请在 Keil 里下载。

---

## 6. 上位机运行（启动参数）

```bash
cd 上位机
python -m pip install -r requirements.txt      # 只装 pyserial

# 1) 先查串口
python server.py --list

# 2) 启动服务（把 COM7 换成实际端口）
python server.py --port COM7
```

| 参数 | 默认值 | 说明 |
|---|---|---|
| `--list` | — | 列出可用串口后退出 |
| `--port` | 无（必填） | 开发板串口，如 `COM7` |
| `--baud` | `115200` | 波特率，与固件一致 |
| `--http-port` | `8765` | HTTP 监听端口 |

启动成功会打印三行：
```
服务已启动，监听 0.0.0.0:8765
电脑本机： http://127.0.0.1:8765/
手机浏览器： http://<电脑局域网IP>:8765/
```

**访问地址**
- 电脑本机：`http://127.0.0.1:8765/`
- 手机：`http://<电脑在当前热点的 IPv4>:8765/`

> 本次实测：**手机开热点、电脑连热点**，电脑 WLAN 地址 `10.69.247.225`，
> 手机访问 `http://10.69.247.225:8765/`。IP 由热点重新分配，换网络必须重查。

查 IP（Windows）：
```bash
ipconfig
```
看**正在连接热点的那个网卡**（WLAN / 无线局域网适配器）的 IPv4 地址，不要用 VMware、
VirtualBox、VPN 等虚拟网卡的地址——这是本次实际踩过的坑，见 `REPORT.md` 排错案例。

---

## 7. 页面功能

- 大字号温湿度、采集状态、串口在线状态、数据新鲜度、最后更新时间
- 近 180 条历史趋势（内存缓存，重启清空）
- 「发送校时请求」按钮：POST `/api/sync` 返回 **202 仅表示排队**，页面继续轮询直到
  `校时成功`（板卡回 `TIME,OK`）才算完成
- 每 2 秒采样一次，网页每秒读一次**缓存**，不会因为刷新页面而重开串口或重新采样

---

## 8. 复现步骤（最短路径）

1. 烧录 `MDK-ARM/0301 Template/1103_UART_Mobile_Web.hex`，复位。
2. LCD 应显示日期时间与温湿度，2 秒刷新一次。
3. 电脑 `python server.py --list` 查端口 → `python server.py --port COMx`。
4. 电脑浏览器开 `127.0.0.1:8765`，确认温湿度与 LCD 一致。
5. 手机连同一热点，浏览器开 `http://<电脑IP>:8765`。
6. 点校时，确认 HTTP 202 → 数秒后 `校时成功` 且 LCD 时间跳到电脑时间。
7. 拔 USB 再插回，确认页面先显示离线、随后自动重连并出现新样本。

逐项验收结果与证据见 **[REPORT.md](REPORT.md)**，原始日志见 **[docs/EVIDENCE.md](docs/EVIDENCE.md)**。

---

## 9. 已知边界（按实验要求如实标注）

- 未使用 RTC：复位回到初值，日期不自动跨日、断电不保持。
- 数码管保持上电默认"六个 8"，本实验未实现扫描驱动（TIM7 用于 1 ms 调度）。
- 七字节校时帧无帧头，靠上位机 `0xFF` 探测对齐；端口号变化需带新 `--port` 重启。
- 历史 180 条为内存缓存，服务重启即清空。
- `selftest.py` 是软件模拟，只证明解析与校时逻辑，不能替代实板验收。
