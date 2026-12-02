#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
软件模拟自测（不是实板验收证据）

用内存中的假串口模拟开发板：
  1. 周期发出真实格式的 ENV 文本
  2. 可注入一次 ERR，验证“保留旧值并标错”
  3. 故意在接收缓冲里留下 1 个残留字节，验证 0xFF 探测 + 补齐边界 +
     真实七字节日期包 + TIME,OK 的完整校时事务

运行：py selftest.py
"""

import threading
import time
from datetime import datetime

import server

WEEKDAY = ("Mon", "Tue", "Wed", "Thu", "Fri", "Sat", "Sun")


def valid(p):
    if len(p) != 7:
        return False
    yy, mo, dd, wd, hh, mi, ss = p
    if not (1 <= mo <= 12 and 1 <= wd <= 7):
        return False
    if not (0 <= hh <= 23 and 0 <= mi <= 59 and 0 <= ss <= 59):
        return False
    dim = [31, 29 if yy % 4 == 0 and (yy % 100 != 0 or yy % 400 == 0) else 28,
           31, 30, 31, 30, 31, 31, 30, 31, 30, 31]
    return 1 <= dd <= dim[mo - 1]


class FakeSerial:
    """假串口：write() 收到的字节由模拟设备处理，应答写回 read() 队列。"""

    def __init__(self):
        self.is_open = True
        self.rx = bytearray()
        self.lock = threading.RLock()   # write() 内会调用 emit()，需可重入
        self.packet = bytearray()
        self.ack = 0
        self.leftover = 0       # 模拟上一次事务残留的字节数
        self.initialized = False
        self.injected_err = False
        self.running = True
        self.seq = 0
        self.thread = threading.Thread(target=self._tick, daemon=True)
        self.thread.start()

    def read(self, n):
        with self.lock:
            if not self.rx:
                return b""
            data = bytes(self.rx[:n])
            del self.rx[:n]
            return data

    def write(self, data):
        with self.lock:
            for b in data:
                self._device_byte(b)
        return len(data)

    def flush(self):
        pass

    def close(self):
        self.is_open = False
        self.running = False

    def emit(self, text):
        with self.lock:
            self.rx.extend((text + "\n").encode("ascii"))

    def _device_byte(self, b):
        self.ack = (self.ack + 1) % 256
        self.emit("ACK,%d" % self.ack)
        self.packet.append(b)
        if len(self.packet) >= 7:
            p = list(self.packet[:7])
            del self.packet[:7]
            self.emit("TIME,OK" if valid(p) else "TIME,INVALID")

    def _tick(self):
        self.emit("Hello World")
        self.initialized = True
        while self.running:
            time.sleep(0.4)
            if self.injected_err:
                self.injected_err = False
                self.emit("ERR,DHT11,3")
            else:
                self.seq = (self.seq + 1) % 256
                self.emit("ENV,%d,23.6,56.0,OK" % self.seq)


def wait_for(pred, timeout=6.0):
    end = time.monotonic() + timeout
    while time.monotonic() < end:
        if pred():
            return True
        time.sleep(0.05)
    return False


def main():
    fake = FakeSerial()
    gw = server.Gateway("SIM", 115200, 8765)
    gw.ser = fake
    gw.open_port = lambda: None
    gw.close_port = lambda reason: None
    gw.start()

    ok_data = wait_for(lambda: gw.snapshot()["latest"] is not None)
    s = gw.snapshot()
    print("[1] ENV 解析：", "通过" if ok_data and s["sensor_status"] == "ok" else "失败",
          s["latest"])

    before = dict(gw.snapshot()["latest"])
    fake.injected_err = True
    ok_err = wait_for(lambda: gw.snapshot()["sensor_status"] == "error")
    after = gw.snapshot()
    preserved = before == after["latest"]
    print("[2] ERR 保留旧值并标错：", "通过" if ok_err and preserved else "失败",
          "status=", after["sensor_status"])

    # 模拟接收边界错位：设备缓冲里先放一个残留字节
    fake.packet.append(0x00)
    code, reply = gw.request_sync()
    print("[3] POST /api/sync：HTTP", code, reply)
    done = wait_for(lambda: gw.snapshot()["sync"]["status"] in ("ok", "fail"), 6.0)
    s = gw.snapshot()
    print("[4] 1 字节错位下的边界恢复：", "通过" if done and s["sync"]["status"] == "ok" else "失败")
    print("    校时详情：", s["sync"]["detail"])
    print("    相关事件：")
    for e in list(s["events"])[:6]:
        if "ACK" in e["text"] or "补发" in e["text"] or "发送电脑" in e["text"] or "校时" in e["text"]:
            print("     ", e["ts"], e["text"])

    gw.stop()
    passed = ok_data and ok_err and preserved and done and s["sync"]["status"] == "ok"
    print("\n软件模拟结论：", "全部通过" if passed else "存在失败项",
          "（该结果不作为实板验收证据）")
    return 0 if passed else 1


if __name__ == "__main__":
    raise SystemExit(main())
