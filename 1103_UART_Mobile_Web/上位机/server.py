#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
1103_UART_Mobile_Web 串口上报与手机网页监测 —— 电脑上位机（串口到 HTTP 网关）

职责：
  1. 后台独占串口，持续接收开发板发出的 Hello World / ENV / ERR / ACK / TIME
  2. 校验并缓存“最新有效样本”、接收时间、最近 180 条历史
  3. 用 HTTP 8765 提供页面和 /api/data；手机只读缓存，不碰串口
  4. POST /api/sync 只排队校时任务；真正的 0xFF 探测、补齐边界、七字节日期
     发送与 TIME 确认由后台事务线程完成，总时限 3 秒

启动：
  py -m pip install -r requirements.txt
  py server.py --list
  py server.py --port COM7
  浏览器：http://127.0.0.1:8765/   手机：http://电脑局域网IP:8765/
"""

import argparse
import json
import math
import queue
import socket
import sys
import threading
import time
from collections import deque
from datetime import datetime
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from urllib.parse import urlparse

try:
    import serial
    from serial.tools import list_ports
except ImportError:
    print("缺少 pyserial，请先执行：py -m pip install -r requirements.txt")
    sys.exit(1)

STALE_SECONDS = 7.0          # 超过 7 秒没有有效样本即标记过期
HISTORY_MAX = 180            # 历史最多 180 条，重启不保留
SYNC_DEADLINE = 3.0          # 探测 + 补齐 + 真实校时共用 3 秒
NO_DATA_DISCONNECT = 5.0     # 连续 5 秒收不到任何字节视为串口断开
RECONNECT_INTERVAL = 2.0
WEEKDAY = ("Mon", "Tue", "Wed", "Thu", "Fri", "Sat", "Sun")  # 1=Mon


def fmt_ts(ts):
    return datetime.fromtimestamp(ts).strftime("%Y-%m-%d %H:%M:%S") if ts else ""


class Transaction:
    """一次校时子阶段；只收集本阶段开始后收到的 ACK 与 TIME。"""

    def __init__(self, kind, deadline):
        self.kind = kind
        self.deadline = deadline
        self.acks = []
        self.times = []          # [(status, ack_index_at_time)]
        self.done = threading.Event()

    def remaining(self):
        return max(0.0, self.deadline - time.monotonic())


class Gateway:
    def __init__(self, port_name, baud, http_port):
        self.port_name = port_name
        self.baud = baud
        self.http_port = http_port
        self.ser = None
        self.thread = None
        self.sync_thread = None
        self.sync_queue = queue.Queue(maxsize=1)
        self.running = True
        self.lock = threading.RLock()
        self.tx = None

        self.connected = False
        self.last_byte_ts = 0.0
        self.last_open_attempt = 0.0
        self.latest = None       # {temp, hum, seq, recv_ts}
        self.sensor_status = "unknown"   # unknown / ok / error
        self.last_error = ""
        self.history = deque(maxlen=HISTORY_MAX)
        self.events = deque(maxlen=60)
        self.ack_count = 0
        self.last_seq = None
        self.sync_status = "idle"        # idle / running / ok / fail
        self.sync_detail = "尚未校时"
        self.sync_finished_ts = 0.0
        self.last_time_line = ""

    # --------------------------- 事件记录 ---------------------------
    def event(self, text):
        with self.lock:
            self.events.appendleft({"ts": fmt_ts(time.time()), "text": text})

    # --------------------------- 串口管理 ---------------------------
    def open_port(self):
        now = time.monotonic()
        if now - self.last_open_attempt < RECONNECT_INTERVAL:
            return
        self.last_open_attempt = now
        try:
            ser = serial.Serial(
                port=self.port_name,
                baudrate=self.baud,
                bytesize=serial.EIGHTBITS,
                parity=serial.PARITY_NONE,
                stopbits=serial.STOPBITS_ONE,
                timeout=0.2,
                write_timeout=1.0,
            )
        except Exception as exc:
            with self.lock:
                if self.connected:
                    self.event("串口断开：" + str(exc))
                self.connected = False
            return
        with self.lock:
            self.ser = ser
            self.connected = True
            self.last_byte_ts = time.monotonic()
            self.event("串口已打开：" + self.port_name)

    def close_port(self, reason):
        ser = None
        with self.lock:
            ser = self.ser
            self.ser = None
            if self.connected:
                self.event(reason)
            self.connected = False
        if ser is not None:
            try:
                ser.close()
            except Exception:
                pass

    def write_bytes(self, data):
        with self.lock:
            ser = self.ser
        if ser is None or not ser.is_open:
            raise RuntimeError("串口未连接，无法发送")
        ser.write(data)
        ser.flush()
        with self.lock:
            self.last_byte_ts = time.monotonic()

    # --------------------------- 行解析 ---------------------------
    def parse_line(self, raw):
        line = raw.strip()
        if not line:
            return
        if line.startswith("Hello World"):
            with self.lock:
                self.sync_status = "idle"
                self.sync_detail = "设备已复位，旧校时提示已清除"
                self.sync_finished_ts = 0.0
                self.last_seq = None
            self.event("收到开机信息 Hello World，清除旧校时提示")
            return

        if line.startswith("ENV,"):
            parts = line.split(",")
            if len(parts) != 5 or parts[4] != "OK":
                self.event("忽略格式错误的 ENV：" + line)
                return
            try:
                seq = int(parts[1])
                temp = float(parts[2])
                hum = float(parts[3])
            except ValueError:
                self.event("字段不是数值：" + line)
                return
            if not (math.isfinite(temp) and math.isfinite(hum)):
                self.event("收到非有限数值：" + line)
                return
            if not (-40.0 <= temp <= 80.0 and 0.0 <= hum <= 100.0):
                self.event("数值超出允许范围：" + line)
                return
            with self.lock:
                rebooted = self.last_seq is not None and seq < self.last_seq
                if rebooted:
                    self.sync_status = "idle"
                    self.sync_detail = "序号回退，清除旧校时提示"
                    self.sync_finished_ts = 0.0
                recv = time.time()
                self.last_seq = seq
                self.latest = {
                    "temp": temp, "hum": hum, "seq": seq,
                    "recv_ts": recv, "received_at": fmt_ts(recv),
                }
                self.sensor_status = "ok"
                self.last_error = ""
                self.history.append({
                    "ts": recv, "time": fmt_ts(recv),
                    "temp": temp, "hum": hum, "seq": seq,
                })
            return

        if line.startswith("ERR,"):
            with self.lock:
                self.sensor_status = "error"
                self.last_error = line
                # 保留上一次有效读数和它的接收时间，不刷新成“刚刚采集”
            self.event("采集失败：" + line)
            return

        if line.startswith("ACK,"):
            try:
                n = int(parts := line.split(",")[1])
            except (IndexError, ValueError):
                return
            with self.lock:
                self.ack_count = n
                if self.tx is not None:
                    self.tx.acks.append(time.monotonic())
            return

        if line.startswith("TIME,"):
            status = line.split(",")[1].strip().lower() if "," in line else ""
            if status not in ("ok", "invalid"):
                return
            with self.lock:
                self.last_time_line = line
                if self.tx is not None and self.tx.acks:
                    # 只有本阶段收到 ACK 之后的 TIME 才算本阶段的响应
                    self.tx.times.append((status, len(self.tx.acks)))
                    self.tx.done.set()
            self.event("收到 " + line)
            return

        self.event("未识别消息：" + line)

    # --------------------------- 串口读取线程 ---------------------------
    def serial_loop(self):
        buf = bytearray()
        while self.running:
            with self.lock:
                ser = self.ser
            if ser is None:
                self.open_port()
                time.sleep(0.1)
                continue
            try:
                data = ser.read(128)
            except Exception as exc:
                self.close_port("串口读取异常：" + str(exc))
                buf.clear()
                time.sleep(0.2)
                continue

            if data:
                with self.lock:
                    self.last_byte_ts = time.monotonic()
                buf.extend(data)
                while b"\n" in buf:
                    one, buf = buf.split(b"\n", 1)
                    self.parse_line(one.decode("utf-8", "replace").strip())
            else:
                with self.lock:
                    silent = time.monotonic() - self.last_byte_ts
                if silent > NO_DATA_DISCONNECT:
                    self.close_port("串口长时间无数据，判定设备断开")
                    buf.clear()
            time.sleep(0.005)

    # --------------------------- 校时事务 ---------------------------
    def new_tx(self, kind, deadline):
        with self.lock:
            self.tx = Transaction(kind, deadline)
            return self.tx

    def wait_tx(self, tx):
        tx.done.wait(tx.remaining())
        with self.lock:
            if self.tx is tx:
                self.tx = None
        return list(tx.times)

    def sync_worker(self):
        while self.running:
            self.sync_queue.get()
            self.do_sync()

    def do_sync(self):
        deadline = time.monotonic() + SYNC_DEADLINE
        with self.lock:
            self.sync_status = "running"
            self.sync_detail = "校时事务开始（3 秒截止）"
            self.sync_finished_ts = 0.0
        self.event("校时事务开始")

        # 阶段 1：7 个 0xFF 探测。0xFF 在每个字段都非法，不会写入混合日期。
        tx1 = self.new_tx("probe", deadline)
        try:
            self.write_bytes(bytes([0xFF] * 7))
        except Exception as exc:
            self.finish_sync(False, "发送探测失败：" + str(exc))
            return
        times1 = self.wait_tx(tx1)
        if not times1 or times1[0][0] != "invalid":
            self.finish_sync(False, "探测未收到预期 TIME,INVALID（边界未恢复）")
            return
        n_ack = times1[0][1]       # TIME,INVALID 出现在本次第几个 ACK 之后
        self.event("探测完成：TIME,INVALID 出现在第 %d 个 ACK 后" % n_ack)

        # 阶段 2：补发 n_ack % 7 个 0xFF，清空下一包的组包边界
        pad = n_ack % 7
        if pad:
            tx2 = self.new_tx("pad", deadline)
            try:
                self.write_bytes(bytes([0xFF] * pad))
            except Exception as exc:
                self.finish_sync(False, "补齐边界失败：" + str(exc))
                return
            self.wait_tx(tx2)
            self.event("已补发 %d 个 0xFF 对齐接收边界" % pad)

        if time.monotonic() >= deadline:
            self.finish_sync(False, "3 秒截止：边界恢复阶段已超时")
            return

        # 阶段 3：读取电脑本地时间，发送真正七字节日期包
        now = datetime.now()
        payload = bytes([
            now.year % 100, now.month, now.day, now.isoweekday(),
            now.hour, now.minute, now.second,
        ])
        self.event("发送电脑本地时间 %s（星期%d）" %
                   (now.strftime("%Y-%m-%d %H:%M:%S"), now.isoweekday()))
        tx3 = self.new_tx("real", deadline)
        try:
            self.write_bytes(payload)
        except Exception as exc:
            self.finish_sync(False, "发送日期包失败：" + str(exc))
            return
        times3 = self.wait_tx(tx3)
        if not times3:
            self.finish_sync(False, "真实日期包未收到 TIME 确认（3 秒截止）")
            return
        if times3[0][0] == "ok":
            self.finish_sync(True, "实际日期包已确认：TIME,OK，板卡时钟已更新")
        else:
            self.finish_sync(False, "实际日期包被拒绝：TIME,INVALID，板卡保持原时间")

    def finish_sync(self, ok, detail):
        with self.lock:
            self.sync_status = "ok" if ok else "fail"
            self.sync_detail = detail
            self.sync_finished_ts = time.time()
            self.tx = None
        self.event("校时结束：" + detail)

    def request_sync(self):
        with self.lock:
            busy = self.sync_status == "running" or not self.sync_queue.empty()
        if busy:
            return 202, {"queued": False, "detail": "校时事务进行中，未重复排队"}
        try:
            self.sync_queue.put_nowait(1)
        except queue.Full:
            return 202, {"queued": False, "detail": "已有排队任务"}
        return 202, {"queued": True, "detail": "校时任务已排队，请等待板卡 TIME 确认"}

    # --------------------------- 快照 ---------------------------
    def snapshot(self):
        with self.lock:
            now = time.time()
            connected = self.connected
            status = self.sensor_status
            last_error = self.last_error
            latest = dict(self.latest) if self.latest else None
            history = [dict(h) for h in self.history]
            events = [dict(e) for e in list(self.events)[:30]]
            ack = self.ack_count
            sync = {
                "status": self.sync_status,
                "detail": self.sync_detail,
                "finished_at": fmt_ts(self.sync_finished_ts),
            }
            last_time_line = self.last_time_line

        stale = True
        age = None
        if latest:
            age = max(0.0, now - latest["recv_ts"])
            stale = age > STALE_SECONDS
        return {
            "server_time": fmt_ts(now),
            "server_ts": now,
            "port": self.port_name,
            "connected": connected,
            "sensor_status": status,
            "last_error": last_error,
            "stale": stale,
            "stale_seconds": STALE_SECONDS,
            "age": round(age, 1) if age is not None else None,
            "latest": latest,
            "history": history,
            "ack_count": ack,
            "sync": sync,
            "events": events,
            "last_time_line": last_time_line,
        }

    def start(self):
        self.thread = threading.Thread(target=self.serial_loop, name="serial-reader", daemon=True)
        self.thread.start()
        self.sync_thread = threading.Thread(target=self.sync_worker, name="sync-worker", daemon=True)
        self.sync_thread.start()

    def stop(self):
        self.running = False
        self.close_port("服务停止")
        try:
            self.sync_queue.put_nowait(0)
        except queue.Full:
            pass


def lan_addresses():
    result = []
    try:
        for info in socket.getaddrinfo(socket.gethostname(), None, socket.AF_INET):
            addr = info[4][0]
            if addr not in result and not addr.startswith("127."):
                result.append(addr)
    except Exception:
        pass
    if not result:
        try:
            s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
            s.connect(("8.8.8.8", 80))
            result.append(s.getsockname()[0])
            s.close()
        except Exception:
            pass
    return result


def make_handler(gateway, root_dir):
    class Handler(BaseHTTPRequestHandler):
        def log_message(self, fmt, *args):
            sys.stderr.write("[HTTP] " + (fmt % args) + "\n")

        def send_json(self, code, obj):
            body = json.dumps(obj, ensure_ascii=False).encode("utf-8")
            self.send_response(code)
            self.send_header("Content-Type", "application/json; charset=utf-8")
            self.send_header("Content-Length", str(len(body)))
            self.send_header("Cache-Control", "no-store")
            self.end_headers()
            self.wfile.write(body)

        def do_GET(self):
            path = urlparse(self.path).path
            if path == "/api/data":
                self.send_json(200, gateway.snapshot())
            elif path == "/" or path == "/index.html":
                page = root_dir / "static" / "index.html"
                if not page.exists():
                    self.send_error(500, "缺少 static/index.html")
                    return
                body = page.read_bytes()
                self.send_response(200)
                self.send_header("Content-Type", "text/html; charset=utf-8")
                self.send_header("Content-Length", str(len(body)))
                self.send_header("Cache-Control", "no-store")
                self.end_headers()
                self.wfile.write(body)
            elif path == "/favicon.ico":
                self.send_response(204)
                self.end_headers()
            else:
                self.send_error(404)

        def do_POST(self):
            path = urlparse(self.path).path
            if path == "/api/sync":
                code, obj = gateway.request_sync()
                self.send_json(code, obj)
            else:
                self.send_error(404)

    return Handler


def main():
    parser = argparse.ArgumentParser(description="1103 UART_Mobile_Web USB 串口 -> HTTP 网关")
    parser.add_argument("--list", action="store_true", help="列出串口后退出")
    parser.add_argument("--port", help="开发板串口，例如 COM7")
    parser.add_argument("--baud", type=int, default=115200)
    parser.add_argument("--http-port", type=int, default=8765)
    args = parser.parse_args()

    if args.list:
        found = list(list_ports.comports())
        if not found:
            print("没有发现串口设备")
        for p in found:
            print("%s  %s" % (p.device, p.description))
        return

    if not args.port:
        parser.error("请用 --port 指定串口；先运行 py server.py --list 查看")

    gateway = Gateway(args.port, args.baud, args.http_port)
    gateway.event("服务启动，串口 %s，HTTP 端口 %d" % (args.port, args.http_port))
    gateway.start()
    handler = make_handler(gateway, Path(__file__).resolve().parent)
    server = ThreadingHTTPServer(("0.0.0.0", args.http_port), handler)

    print("服务已启动，监听 0.0.0.0:%d" % args.http_port)
    print("电脑本机： http://127.0.0.1:%d/" % args.http_port)
    for ip in lan_addresses():
        print("手机浏览器： http://%s:%d/   （请确认这是与手机互通的网卡 IP）" % (ip, args.http_port))
    print("按 Ctrl+C 停止服务")
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        print("\n正在停止服务...")
    finally:
        gateway.stop()
        server.server_close()


if __name__ == "__main__":
    main()
