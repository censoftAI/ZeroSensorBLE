"""ZeroSensorBLE BLE 광고 및 GATT 커맨드 검증 스크립트

요구사항:
    pip install bleak

검증 기준:
    1. 10초 스캔 내에 "ZeroSensorBLE" 이름의 기기 발견
    2. RSSI -90 dBm 이상
    3. GATT 연결 후 "about" 명령 전송 → notify 응답 수신 및 JSON 파싱
    4. GATT "sen dht" 명령 전송 → notify 응답 수신 (ok 또는 no data yet)
    5. GATT "config dump" 명령 전송 → notify 응답 수신 및 설정 JSON 파싱
    6. GATT "config set interval <current>" 명령 전송 → notify 응답 수신 및 값 유지 확인
"""

import asyncio
import json
import sys
from bleak import BleakScanner, BleakClient

TARGET_NAME  = "ZeroSensorBLE"
SCAN_TIMEOUT = 10.0
MIN_RSSI     = -90

# 커스텀 GATT UUID (ble.c와 동일)
CMD_WRITE_UUID = "0000fff1-0000-1000-8000-00805f9b34fb"
CMD_RESP_UUID  = "0000fff2-0000-1000-8000-00805f9b34fb"

GATT_TIMEOUT   = 5.0   # 응답 대기 시간 (초)


async def scan_for_device():
    print(f"Scanning for '{TARGET_NAME}' ({SCAN_TIMEOUT}s)...\n")
    found = None

    def callback(device, advertisement_data):
        nonlocal found
        if device.name == TARGET_NAME:
            found = (device, advertisement_data)

    async with BleakScanner(detection_callback=callback):
        await asyncio.sleep(SCAN_TIMEOUT)

    return found


async def gatt_send_and_wait(client, response_queue: asyncio.Queue[str],
                             command: str, timeout: float = GATT_TIMEOUT):
    """command를 write하고 notify 큐에서 응답을 기다려 반환한다."""
    while not response_queue.empty():
        try:
            response_queue.get_nowait()
        except asyncio.QueueEmpty:
            break

    await client.write_gatt_char(
        CMD_WRITE_UUID,
        (command + "\r\n").encode(),
        response=False,
    )
    try:
        return await asyncio.wait_for(response_queue.get(), timeout=timeout)
    except asyncio.TimeoutError:
        return None


async def run_tests():
    results = []

    # ── Test 1: BLE Advertising ───────────────────────────
    print("[Test 1] BLE Advertising")
    found = await scan_for_device()
    if found is None:
        print(f"  FAIL : '{TARGET_NAME}' not found within {SCAN_TIMEOUT}s")
        results.append(("advertising", False))
        return results

    device, adv = found
    print(f"  Found : {device.name}  addr={device.address}  RSSI={adv.rssi} dBm")
    results.append(("advertising", True))
    print("  PASS\n")

    # ── Test 2: RSSI strength ─────────────────────────────
    print("[Test 2] RSSI strength")
    rssi_ok = adv.rssi >= MIN_RSSI
    results.append(("rssi", rssi_ok))
    if rssi_ok:
        print(f"  PASS : RSSI {adv.rssi} dBm >= {MIN_RSSI} dBm\n")
    else:
        print(f"  FAIL : RSSI {adv.rssi} dBm < {MIN_RSSI} dBm\n")

    # ── Test 3: GATT "about" 명령 ─────────────────────────
    print("[Test 3] GATT connect + 'about' command")
    try:
        client_kwargs = {}
        if sys.platform == "win32":
            client_kwargs["winrt"] = {"use_cached_services": False}

        async with BleakClient(device.address, **client_kwargs) as client:
            response_queue: asyncio.Queue[str] = asyncio.Queue()

            def notify_handler(sender, data):
                try:
                    raw = data.decode("utf-8", errors="replace").strip()
                except Exception:
                    raw = ""
                response_queue.put_nowait(raw)

            await client.start_notify(CMD_RESP_UUID, notify_handler)
            try:
                raw = await gatt_send_and_wait(client, response_queue, "about")
                if raw is None:
                    print("  FAIL : no notify response within timeout")
                    results.append(("gatt about", False))
                    results.append(("gatt sen dht", False))
                    results.append(("gatt config dump", False))
                    results.append(("gatt config set interval", False))
                    return results

                try:
                    data = json.loads(raw)
                    passed = (data.get("result") == "ok" and
                              data.get("app") == TARGET_NAME and
                              "version" in data)
                except json.JSONDecodeError:
                    data   = {"raw": raw}
                    passed = False

                results.append(("gatt about", passed))
                print(f"  Response: {data}")
                print(f"  {'PASS' if passed else 'FAIL'}\n")

                # ── Test 4: GATT "sen dht" 명령 ───────────────
                print("[Test 4] GATT 'sen dht' command")
                try:
                    raw = await gatt_send_and_wait(client, response_queue, "sen dht")
                except Exception as exc:
                    print(f"  FAIL : BLE command error: {exc}")
                    results.append(("gatt sen dht", False))
                    results.append(("gatt config dump", False))
                    results.append(("gatt config set interval", False))
                    return results

                if raw is None:
                    print("  FAIL : no notify response within timeout")
                    results.append(("gatt sen dht", False))
                    results.append(("gatt config dump", False))
                    results.append(("gatt config set interval", False))
                    return results

                try:
                    data = json.loads(raw)
                    # ok (데이터 있음) 또는 fail + ms=no data yet 둘 다 정상 응답
                    passed = ("pin" in data and
                              data.get("result") in ("ok", "fail"))
                except json.JSONDecodeError:
                    data   = {"raw": raw}
                    passed = False

                results.append(("gatt sen dht", passed))
                print(f"  Response: {data}")
                print(f"  {'PASS' if passed else 'FAIL'}\n")

                # ── Test 5: GATT "config dump" 명령 ───────────
                print("[Test 5] GATT 'config dump' command")
                try:
                    raw = await gatt_send_and_wait(client, response_queue, "config dump")
                except Exception as exc:
                    print(f"  FAIL : BLE command error: {exc}")
                    results.append(("gatt config dump", False))
                    results.append(("gatt config set interval", False))
                    return results

                if raw is None:
                    print("  FAIL : no notify response within timeout")
                    results.append(("gatt config dump", False))
                    results.append(("gatt config set interval", False))
                    return results

                try:
                    data = json.loads(raw)
                    passed = (
                        data.get("result") == "ok"
                        and isinstance(data.get("ms"), dict)
                    )
                except json.JSONDecodeError:
                    data = {"raw": raw}
                    passed = False

                results.append(("gatt config dump", passed))
                print(f"  Response: {data}")
                print(f"  {'PASS' if passed else 'FAIL'}\n")

                # ── Test 6: GATT "config set interval" 명령 ───
                print("[Test 6] GATT 'config set interval <current>' command")
                current_interval = None
                if isinstance(data, dict):
                    cfg = data.get("ms")
                    if isinstance(cfg, dict):
                        interval_value = cfg.get("interval")
                        if interval_value is not None:
                            current_interval = str(interval_value)

                if not current_interval:
                    print("  FAIL : config dump did not contain interval")
                    results.append(("gatt config set interval", False))
                    return results

                try:
                    raw = await gatt_send_and_wait(
                        client,
                        response_queue,
                        f"config set interval {current_interval}",
                    )
                except Exception as exc:
                    print(f"  FAIL : BLE command error: {exc}")
                    results.append(("gatt config set interval", False))
                    return results

                if raw is None:
                    print("  FAIL : no notify response within timeout")
                    results.append(("gatt config set interval", False))
                    return results

                try:
                    data = json.loads(raw)
                    passed = data.get("result") == "ok"
                except json.JSONDecodeError:
                    data = {"raw": raw}
                    passed = False

                if passed:
                    raw = await gatt_send_and_wait(client, response_queue, "config get interval")
                    if raw is None:
                        print("  FAIL : no notify response within timeout")
                        results.append(("gatt config set interval", False))
                        return results

                    try:
                        verify = json.loads(raw)
                        passed = (
                            verify.get("result") == "ok"
                            and verify.get("value") == current_interval
                        )
                        data = {
                            "set": data,
                            "verify": verify,
                        }
                    except json.JSONDecodeError:
                        data = {
                            "set": data,
                            "verify_raw": raw,
                        }
                        passed = False

                results.append(("gatt config set interval", passed))
                print(f"  Response: {data}")
                print(f"  {'PASS' if passed else 'FAIL'}\n")
            finally:
                try:
                    await client.stop_notify(CMD_RESP_UUID)
                except Exception as exc:
                    print(f"  WARN : stop_notify cleanup failed: {exc}")

    except Exception as exc:
        print(f"  FAIL : BLE connection error: {exc}")
        results.append(("gatt about",   False))
        results.append(("gatt sen dht", False))
        results.append(("gatt config dump", False))
        results.append(("gatt config set interval", False))

    return results


def main():
    print(f"=== {TARGET_NAME} BLE Test ===\n")
    results = asyncio.run(run_tests())

    print("=" * 40)
    total  = len(results)
    passed = sum(1 for _, p in results if p)
    for name, p in results:
        print(f"  {'PASS' if p else 'FAIL'} : {name}")
    print(f"\nResult: {passed}/{total} passed")
    sys.exit(0 if passed == total else 1)


if __name__ == "__main__":
    main()

