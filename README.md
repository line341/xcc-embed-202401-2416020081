# 嵌入式系统实验（xcc-embed-202401-2416020081）

- 姓名 / 学号：韩远涛 / 2416020081
- 专业班级：2024 级电子信息工程 1 班
- 课程：嵌入式系统
- 平台：星火 STM32F407ZET6 + Keil MDK 5.21a（ARMCC 5.06）+ STM32CubeMX 6.18.1

## 实验索引

| 实验 | 目录 | 内容 | 状态 |
|---|---|---|---|
| 实验一 | [`0501 LEDWater`](0501%20LEDWater/) | GPIO 输出 + SysTick 延时，PF0–PF7 低电平点亮，PE0 外部中断暂停/恢复流水 | 已完成 |
| 实验二 | [`0602 Matrixkey`](0602%20Matrixkey/) | 3×4 矩阵键盘行扫描、16 ms 消抖、键值 1–12 数码管显示 | 已完成 |
| 实验三 | — | PWM 调光与按键控制呼吸灯（工程由组员提供，暂未纳入本仓库） | 待补 |
| 实验四 | [`1103_UART_Mobile_Web`](1103_UART_Mobile_Web/) | DHT11 + USART1 上报 + 电脑 HTTP 网关 + 手机网页监测与校时 | 已完成 |

## 实验四快速入口

- 说明与复现：[`1103_UART_Mobile_Web/README.md`](1103_UART_Mobile_Web/README.md)
- 逐项验收（输入/预期/实际/证据/结论）：[`1103_UART_Mobile_Web/REPORT.md`](1103_UART_Mobile_Web/REPORT.md)
- 实测日志与协议原文：[`1103_UART_Mobile_Web/docs/EVIDENCE.md`](1103_UART_Mobile_Web/docs/EVIDENCE.md)
- 大模型辅助记录：[`1103_UART_Mobile_Web/docs/AI_ASSIST.md`](1103_UART_Mobile_Web/docs/AI_ASSIST.md)
- 可直接烧录固件：[`1103_UART_Mobile_Web/MDK-ARM/0301 Template/1103_UART_Mobile_Web.hex`](1103_UART_Mobile_Web/MDK-ARM/0301%20Template/1103_UART_Mobile_Web.hex)

## 通用构建方式

1. 安装 Keil MDK 5（含 ARM Compiler 5）与 `Keil.STM32F4xx_DFP`（2.14.0）。
2. 双击各实验 `MDK-ARM/*.uvprojx`，`Rebuild all target files`。
3. 调试器选 **CMSIS-DAP**（SWD），器件 `STM32F407ZETx`。

> 各实验的编译产物（hex/axf/map）均已随仓库提交，可直接烧录验证；
> 编译中间文件（`*.o`、`*.d`、`*.crf` 等）已由 `.gitignore` 排除。
