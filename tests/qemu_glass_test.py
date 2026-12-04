"""Boot the installed glass package and compare the actual scanout before/after Space."""
import struct
import subprocess
import time

import qemu_storage_smoke as smoke

def main():
    symbols = {line.split()[-1]: int(line.split()[0], 16)
               for line in subprocess.check_output(['nm', '-n', '-C', 'wyzar'], text=True).splitlines()
               if len(line.split()) >= 3}
    smoke.BOOT_ISO = True
    q = smoke.Qemu(storage=False, resolution=(1280, 800),
                   extra_args=['-smp', '4', '-cpu', 'max'])

    q.sock.settimeout(20)
    def read(address, size):
        path = smoke.OUT / 'glass-memory.bin'
        error = q.monitor(f'memsave 0x{address:x} {size} "{path}"')
        if error:
            raise ValueError(error)
        return path.read_bytes()

    def value(name):
        return int.from_bytes(read(symbols[name], 4), 'little')

    def glass():
        for i in range(value('g_window_count')):
            ptr = int.from_bytes(read(symbols['g_window_list'] + 8*i, 8), 'little')
            if read(ptr+4, 64).split(b'\0')[0] == b'Glass Test':
                return struct.unpack('<iiii', read(ptr+324, 16))

    def move_to(target):
        for _ in range(80):
            mx, my = value('g_mouse_x'), value('g_mouse_y')
            dx, dy = target[0]-mx, target[1]-my
            if dx == dy == 0:
                break
            q.monitor(f'mouse_move {max(-80,min(80,dx))} {max(-80,min(80,dy))}')
            time.sleep(.05)
        else:
            raise AssertionError('Could not reach pointer target')

    def snapshot(label, rect):
        path = smoke.OUT / ('glass-' + label + '.ppm')
        q.command('screendump', {'filename': str(path)})
        data = path.read_bytes().split(b'\n', 3)
        w, h = map(int, data[1].split())
        x, y, rw, rh = rect
        assert 0 <= x < x+rw <= w and 0 <= y < y+rh <= h
        return b''.join(data[3][3*(py*w+x+3):3*(py*w+x+rw-3)] for py in range(y+3, y+rh-3))

    try:
        for _ in range(180):
            time.sleep(.5)
            try:
                ready = read(symbols['g_terminal_shell_ready'], 1)
            except ValueError:
                continue  # Firmware has not mapped the kernel yet.
            if ready == b'\x01':
                break
        else:
            raise AssertionError('Console did not boot')
        q.type('help\n', pause=.5)
        q.type('run /bin/glass_test.wiz\n', pause=1)
        for _ in range(40):
            rect = glass()
            if rect:
                break
            time.sleep(.25)
        assert rect, 'Glass Test package did not launch'
        x, y, w, h = rect
        # Focus the title bar, leaving the pointer outside the sampled client.
        target = x+w//2, y-10
        move_to(target)
        q.monitor('mouse_button 1')
        time.sleep(.15)
        q.monitor('mouse_button 0')
        move_to((32, 75))  # Keep the entire pointer sprite outside the reference pixels.
        time.sleep(.7)
        blurred = snapshot('blurred', rect)
        q.type(' ', pause=.8)
        clear = snapshot('clear', rect)
        q.type(' ', pause=.8)
        restored = snapshot('restored', rect)
        changed = sum(a != b for a, b in zip(blurred, clear))
        assert changed > 100, f'Only {changed} color channels changed on toggle'
        assert restored == blurred, 'Repeated blur accumulated or the backdrop changed'
        # Both images have the same uniform tint inside the bevel. Averaging
        # the clear scanout should reproduce the blurred one within the two
        # integer filter passes and the source-over rounding.
        stride = (w-6)*3
        for y in range(5, h-11, 9):
            for x in range(5, w-11, 9):
                for channel in range(3):
                    offset = y*stride + x*3 + channel
                    expected = sum(clear[offset + dy*stride + dx*3]
                                   for dy in range(-4, 5) for dx in range(-4, 5))/81
                    assert abs(blurred[offset]-expected) <= 3, (x, y, channel, expected)
        print(f'Glass Test launched on four logical CPUs. {changed} color channels changed on toggle; restored frame matched exactly.')
    finally:
        q.close()


if __name__ == '__main__':
    main()
