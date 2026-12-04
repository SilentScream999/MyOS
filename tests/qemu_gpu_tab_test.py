"""Verify the installed Task Manager GPU tab and return to the process view."""
import subprocess
import time

import qemu_storage_smoke as smoke


def main():
    lines = subprocess.check_output(["nm", "-n", "-C", "wyzar"], text=True).splitlines()
    symbols = {cols[-1]: int(cols[0], 16) for line in lines if len(cols := line.split()) >= 3}
    smoke.BOOT_ISO = True
    q = smoke.Qemu(storage=False, resolution=(1280, 800), extra_args=["-smp", "4", "-cpu", "max"])
    try:
        path = smoke.OUT / "gpu-tab-state.bin"

        def read(address, size):
            if q.monitor(f'memsave 0x{address:x} {size} "{path}"'):
                return b""
            return path.read_bytes()

        def wait(test, seconds, message):
            deadline = time.monotonic() + seconds
            while time.monotonic() < deadline:
                if test():
                    return
                time.sleep(.25)
            raise AssertionError(message)

        wait(lambda: read(symbols["g_terminal_shell_ready"], 1) == b"\x01", 90, "Shell did not start")
        q.monitor("sendkey ctrl-shift-esc")

        def pixels():
            image = smoke.OUT / "gpu-tab.ppm"
            q.command("screendump", {"filename": str(image)})
            return image.read_bytes().split(b"\n", 3)[3]

        def shows_table():
            frame = pixels()
            offset = 3*(325*1280 + 150)
            return frame[offset:offset+3] == bytes.fromhex("2b273b")

        wait(shows_table, 15, "Task Manager process view did not open")
        q.monitor("sendkey g")

        def shows_software_status():
            frame = pixels()
            offset = 3*(325*1280 + 150)
            return (frame[offset:offset+3] == bytes.fromhex("1a1925") and
                    any(bytes.fromhex("eeebf8") in frame[3*(y*1280+158):3*(y*1280+350)]
                        for y in range(159, 184)))

        wait(shows_software_status, 10, "Software rendering status did not appear")
        q.monitor("sendkey g")
        wait(shows_table, 10, "Could not return to the process view")
        print("Task Manager GPU tab opened, showed software rendering, and returned to processes.")
    finally:
        q.close()


if __name__ == "__main__":
    main()
