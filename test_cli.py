"""ZeroSensorBLE CLI 자동 테스트 스크립트"""
import argparse
import json
import re
import sys
import time
from pathlib import Path

import serial
from serial.tools import list_ports

APP_NAME = "ZeroSensorBLE"
BAUD = 115200
TIMEOUT = 2
OPEN_DELAY = 2.0

PORT_KEYWORDS = (
    "esp32",
    "espressif",
    "jtag",
    "usb serial",
    "serial",
    "wch",
    "ch340",
    "silicon labs",
    "cp210",
)

VERSION_FILE = Path(__file__).resolve().parent / "VERSION"


def load_expected_version():
    try:
        version = VERSION_FILE.read_text(encoding="utf-8").strip()
    except OSError:
        return None
    if re.match(r"^[0-9]+\.[0-9]+\.[0-9]+$", version):
        return version
    return None


EXPECTED_VERSION = load_expected_version()


def send_cmd(ser, cmd):
    """명령 전송 후 응답 수신"""
    ser.reset_input_buffer()
    ser.write((cmd + "\r\n").encode())
    time.sleep(0.5)
    resp = ser.read(ser.in_waiting or 1024).decode(errors="replace").strip()
    # 여러 줄이 올 수 있으므로 마지막 JSON 줄 추출
    lines = [l.strip() for l in resp.split("\n") if l.strip()]
    for line in reversed(lines):
        # 부팅 로그 등이 JSON 앞에 붙을 수 있으므로 '{' 위치부터 추출
        idx = line.find("{")
        if idx >= 0:
            return line[idx:]
    return resp

def check_json(resp, expected_result="ok"):
    """JSON 파싱 및 result 필드 확인"""
    try:
        data = json.loads(resp)
        return data.get("result") == expected_result, data
    except json.JSONDecodeError:
        return False, {"raw": resp}

def parse_args():
    parser = argparse.ArgumentParser(description="ZeroSensorBLE CLI test")
    parser.add_argument("--port", help="직접 지정할 시리얼 포트 (예: COM12)")
    parser.add_argument(
        "--list-ports",
        action="store_true",
        help="탐지된 시리얼 포트 목록만 출력",
    )
    return parser.parse_args()


def port_score(port_info):
    text = " ".join(
        str(v).lower()
        for v in (
            port_info.device,
            port_info.description,
            port_info.manufacturer,
            port_info.product,
            port_info.hwid,
        )
        if v
    )
    score = 0
    for kw in PORT_KEYWORDS:
        if kw in text:
            score += 1
    return score


def list_candidate_ports():
    ports = list(list_ports.comports())
    ports.sort(key=lambda p: (-port_score(p), p.device))
    return ports


def print_ports(ports):
    if not ports:
        print("No serial ports found.")
        return
    print("Detected serial ports:")
    for p in ports:
        score = port_score(p)
        desc = p.description or "n/a"
        manuf = p.manufacturer or "n/a"
        print(f"  - {p.device:<8} score={score} desc={desc} manufacturer={manuf}")


def open_serial(port_name):
    ser = serial.Serial(port_name, BAUD, timeout=TIMEOUT)
    time.sleep(OPEN_DELAY)
    ser.reset_input_buffer()
    return ser


def probe_port(port_name):
    try:
        ser = open_serial(port_name)
    except Exception as exc:
        return None, f"open failed: {exc}"

    try:
        resp = send_cmd(ser, "about")
        ok, data = check_json(resp)
        if ok and data.get("app") == APP_NAME:
            return ser, data
        ser.close()
        return None, f"unexpected response: {data}"
    except Exception as exc:
        try:
            ser.close()
        except Exception:
            pass
        return None, f"probe failed: {exc}"


def resolve_serial():
    args = parse_args()
    ports = list_candidate_ports()

    if args.list_ports:
        print_ports(ports)
        sys.exit(0)

    if args.port:
        print(f"Trying explicit port: {args.port}")
        ser, info = probe_port(args.port)
        if ser is None:
            print(f"FAIL: Cannot verify {args.port}: {info}")
            sys.exit(1)
        return args.port, ser

    print_ports(ports)
    print("")

    for p in ports:
        print(f"Probing {p.device} ...")
        ser, info = probe_port(p.device)
        if ser is not None:
            print(f"Matched {APP_NAME} on {p.device}: {info}")
            return p.device, ser
        print(f"  skip: {info}")

    print(f"FAIL: Could not find {APP_NAME} on any serial port.")
    sys.exit(1)


def main():
    print(f"=== {APP_NAME} CLI Test ===")
    if EXPECTED_VERSION:
        print(f"Expected version: {EXPECTED_VERSION}")
    port, ser = resolve_serial()
    print(f"\nUsing port: {port}, Baud: {BAUD}\n")

    results = []

    # --- Test 1: about ---
    print("[Test 1] about")
    resp = send_cmd(ser, "about")
    ok, data = check_json(resp)
    version_ok = (EXPECTED_VERSION is None) or (data.get("version") == EXPECTED_VERSION)
    passed = ok and data.get("app") == APP_NAME and "chipid" in data and version_ok
    results.append(("about", passed))
    print(f"  Response: {data}")
    print(f"  {'PASS' if passed else 'FAIL'}\n")

    # --- Test 2: config clear ---
    print("[Test 2] config clear")
    resp = send_cmd(ser, "config clear")
    ok, data = check_json(resp)
    results.append(("config clear", ok))
    print(f"  Response: {data}")
    print(f"  {'PASS' if ok else 'FAIL'}\n")

    # --- Test 3: config dump (should be empty) ---
    print("[Test 3] config dump (after clear)")
    resp = send_cmd(ser, "config dump")
    ok, data = check_json(resp)
    is_empty = ok and data.get("ms") == {}
    results.append(("config dump (empty)", is_empty))
    print(f"  Response: {data}")
    print(f"  {'PASS' if is_empty else 'FAIL'}\n")

    # --- Test 4: config set ---
    print("[Test 4] config set name TestDevice")
    resp = send_cmd(ser, "config set name TestDevice")
    ok, data = check_json(resp)
    results.append(("config set", ok))
    print(f"  Response: {data}")
    print(f"  {'PASS' if ok else 'FAIL'}\n")

    # --- Test 5: config get ---
    print("[Test 5] config get name")
    resp = send_cmd(ser, "config get name")
    ok, data = check_json(resp)
    val_ok = ok and data.get("value") == "TestDevice"
    results.append(("config get", val_ok))
    print(f"  Response: {data}")
    print(f"  {'PASS' if val_ok else 'FAIL'}\n")

    # --- Test 6: config set number ---
    print("[Test 6] config set interval 5000")
    resp = send_cmd(ser, "config set interval 5000")
    ok, data = check_json(resp)
    results.append(("config set (num)", ok))
    print(f"  Response: {data}")
    print(f"  {'PASS' if ok else 'FAIL'}\n")

    # --- Test 7: config get number ---
    print("[Test 7] config get interval")
    resp = send_cmd(ser, "config get interval")
    ok, data = check_json(resp)
    val_ok = ok and data.get("value") == "5000"
    results.append(("config get (num)", val_ok))
    print(f"  Response: {data}")
    print(f"  {'PASS' if val_ok else 'FAIL'}\n")

    # --- Test 8: config dump (with data) ---
    print("[Test 8] config dump (with data)")
    resp = send_cmd(ser, "config dump")
    ok, data = check_json(resp)
    results.append(("config dump (data)", ok))
    print(f"  Response: {data}")
    print(f"  {'PASS' if ok else 'FAIL'}\n")

    # --- Test 9: unknown command ---
    print("[Test 9] unknown command")
    resp = send_cmd(ser, "foobar")
    ok, data = check_json(resp, expected_result="fail")
    results.append(("unknown cmd", ok))
    print(f"  Response: {data}")
    print(f"  {'PASS' if ok else 'FAIL'}\n")

    # --- Test 10: config get nonexistent key ---
    print("[Test 10] config get nonexistent")
    resp = send_cmd(ser, "config get nokey")
    ok, data = check_json(resp, expected_result="fail")
    results.append(("config get (miss)", ok))
    print(f"  Response: {data}")
    print(f"  {'PASS' if ok else 'FAIL'}\n")

    # --- Test 11: sen dht ---
    print("[Test 11] sen dht")
    resp = send_cmd(ser, "sen dht")
    ok, data = check_json(resp)
    # 아직 측정값이 없으면 result=fail도 정상 응답으로 간주
    passed = (ok or data.get("result") == "fail") and "pin" in data
    results.append(("sen dht", passed))
    print(f"  Response: {data}")
    print(f"  {'PASS' if passed else 'FAIL'}\n")

    # --- Test 12: sen a1 ---
    print("[Test 12] sen a1")
    resp = send_cmd(ser, "sen a1")
    ok, data = check_json(resp)
    passed = ok and "raw" in data
    results.append(("sen a1", passed))
    print(f"  Response: {data}")
    print(f"  {'PASS' if passed else 'FAIL'}\n")

    # --- Test 13: act D1 on ---
    print("[Test 13] act D1 on")
    resp = send_cmd(ser, "act D1 on")
    ok, data = check_json(resp)
    passed = ok and data.get("pin") == "D1" and data.get("state") == "on"
    results.append(("act D1 on", passed))
    print(f"  Response: {data}")
    print(f"  {'PASS' if passed else 'FAIL'}\n")

    # --- Test 14: act D1 off ---
    print("[Test 14] act D1 off")
    resp = send_cmd(ser, "act D1 off")
    ok, data = check_json(resp)
    passed = ok and data.get("pin") == "D1" and data.get("state") == "off"
    results.append(("act D1 off", passed))
    print(f"  Response: {data}")
    print(f"  {'PASS' if passed else 'FAIL'}\n")

    ser.close()

    # --- Summary ---
    print("=" * 40)
    total = len(results)
    passed = sum(1 for _, p in results if p)
    for name, p in results:
        print(f"  {'PASS' if p else 'FAIL'} : {name}")
    print(f"\nResult: {passed}/{total} passed")

    sys.exit(0 if passed == total else 1)

if __name__ == "__main__":
    main()

