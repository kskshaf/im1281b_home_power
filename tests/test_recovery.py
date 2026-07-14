#!/usr/bin/env python3
import os
import shlex
import shutil
import signal
import subprocess
import sys
import threading
import time


def wait_until(predicate, description, timeout=8):
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        if predicate():
            return
        time.sleep(0.05)
    raise AssertionError(f"timed out waiting for {description}")


def write_mode(path, mode):
    temporary = path + ".new"
    with open(temporary, "w", encoding="ascii") as output:
        output.write(mode + "\n")
    os.replace(temporary, path)


def read_starts_with(path, prefix):
    try:
        with open(path, encoding="ascii") as source:
            return source.read().startswith(prefix)
    except FileNotFoundError:
        return False


def main():
    program, output_dir = sys.argv[1:]
    shutil.rmtree(output_dir, ignore_errors=True)
    os.mkdir(output_dir)
    control = os.path.join(output_dir, "fake_serial")
    write_mode(control, "valid")
    runner = shlex.split(os.environ.get("IM1281B_TEST_RUNNER", ""))
    process = subprocess.Popen(
        runner + [program, "--no-log", "--no-web", "--no-notify",
         "--timeout-ms", "20", "--confirmation-samples", "2",
         "--reconnect-initial-ms", "100", "--reconnect-max-ms", "1000",
         control],
        stdout=subprocess.DEVNULL, stderr=subprocess.PIPE, text=True,
    )
    logs = []

    def read_logs():
        for line in process.stderr:
            logs.append(line)

    reader = threading.Thread(target=read_logs, daemon=True)
    reader.start()
    data_path = os.path.join(output_dir, "data")

    try:
        wait_until(lambda: read_starts_with(data_path, "U=230.0"),
                   "initial valid measurement")

        write_mode(control, "bad_crc")
        wait_until(lambda: sum("communication fault" in line for line in logs) == 1,
                   "one communication fault")

        write_mode(control, "timeout")
        wait_until(lambda: any("category=read/write timeout" in line for line in logs),
                   "timeout diagnostic")

        open_errors_before = sum("category=serial open" in line and
                                 "error=open failed" in line for line in logs)
        write_mode(control, "disconnected")
        wait_until(lambda: sum("category=serial open" in line and
                               "error=open failed" in line for line in logs)
                   >= open_errors_before + 3,
                   "bounded reconnect attempts")
        open_errors_after = sum("category=serial open" in line and
                                "error=open failed" in line for line in logs)
        assert open_errors_after - open_errors_before <= 4
        assert any("next_retry_ms=100" in line for line in logs)
        assert any("next_retry_ms=200" in line for line in logs)
        assert any("next_retry_ms=400" in line for line in logs)

        write_mode(control, "valid")
        wait_until(lambda: sum("communication recovered" in line for line in logs) == 1,
                   "one communication recovery")
        wait_until(lambda: read_starts_with(data_path, "U=230.0"),
                   "measurement after reopen")
        assert process.poll() is None, "daemon exited instead of recovering"
        assert sum("communication fault" in line for line in logs) == 1
        assert sum("communication recovered" in line for line in logs) == 1
        assert any("retry=" in line and f"port={control}" in line for line in logs)
    except Exception:
        sys.stderr.write("".join(logs))
        raise
    finally:
        if process.poll() is None:
            process.send_signal(signal.SIGTERM)
        process.wait(timeout=5)
        reader.join(timeout=1)

    assert process.returncode == 0, "daemon did not stop cleanly"
    with open(data_path, encoding="ascii") as source:
        assert source.read() == "NONE\n"
    print("recovery integration test passed")


if __name__ == "__main__":
    main()
