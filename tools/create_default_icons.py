#!/usr/bin/env python3
"""Author Wyzar's geometric PNG icon set. Optional artwork tool, never a build step.

The generated PNGs are checked-in runtime resources. Installed applications and
themes supply ordinary PNG files and never need this tool or an OS rebuild.
"""
from pathlib import Path
import math
import struct
import zlib
import argparse

ROOT = Path(__file__).resolve().parents[1] / 'assets/icons/hicolor'


def png(width, height, rgba):
    def chunk(tag, data):
        return struct.pack('>I', len(data)) + tag + data + struct.pack('>I', zlib.crc32(tag + data))
    rows = b''.join(b'\0' + rgba[y*width*4:(y+1)*width*4] for y in range(height))
    return (b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', width, height, 8, 6, 0, 0, 0))
            + chunk(b'IDAT', zlib.compress(rows, 9)) + chunk(b'IEND', b''))


def distance(x, y, line):
    ax, ay, bx, by = line
    dx, dy = bx-ax, by-ay
    t = max(0, min(1, ((x-ax)*dx+(y-ay)*dy)/(dx*dx+dy*dy)))
    return math.hypot(x-ax-t*dx, y-ay-t*dy)


def inside(x, y, points):
    odd = False
    for (ax, ay), (bx, by) in zip(points, points[1:] + points[:1]):
        if (ay > y) != (by > y) and x < ax + (bx-ax)*(y-ay)/(by-ay):
            odd = not odd
    return odd


def office_symbol(name, x, y):
    # Faceted silhouettes with a shared four-point Wyzar star.
    color = None
    if name == 'quill':
        if inside(x,y,[(10,54),(24,51),(49,51),(56,55),(48,58),(7,58)]):
            color = (104,69,191)
        if inside(x,y,[(12,48),(15,32),(22,21),(23,29),(27,16),(37,9),
                       (49,5),(61,4),(58,18),(54,26),(42,31),(51,31),
                       (40,41),(27,46)]):
            color = (119,74,223) if x+y>61 else (167,124,255)
            if x+y>72:
                color = (85,53,178)
        if inside(x,y,[(5,55),(26,31),(52,12),(30,35),(10,57)]):
            color = (251,246,255) if x>16 else (88,55,170)
        sx, sy = 12, 13
    else:
        # Bound workbook with offset cover, spine and rising columns.
        if max(0,abs(x-33.5)-18.5)**2+max(0,abs(y-36)-18)**2<=36:
            color = (12,95,102)
        if max(0,abs(x-30)-18)**2+max(0,abs(y-31.5)-18.5)**2<=36:
            color = (15,155,133) if x+y<67 else (10,132,120)
            if x<15:
                color = (17,107,116)
            if 15<=x<18:
                color = (74,211,180)
            if (22<=x<29 and 35<=y<48) or (32<=x<39 and 27<=y<48) or (42<=x<49 and 19<=y<48):
                color = (242,255,251)
        sx, sy = 52, 12
    dx,dy = abs(x-sx),abs(y-sy)
    if max(dx,dy)+2.4*min(dx,dy)<11:
        color = (255,190,61)
    return color


def desktop_symbol(name, x, y):
    """Full-size desktop silhouettes, without a padded background tile."""
    color = None
    if name in ('quill', 'ledger'):
        return office_symbol(name,x,y)
    if name == 'browser':
        # A shaded globe with a tilted orbit and one bright satellite.
        dx, dy = x-32, y-32
        r = math.hypot(dx, dy)
        u, v = .8*dx-.6*dy, .6*dx+.8*dy
        orbit = abs(math.hypot(u/31, v/11)-1) < .15
        if r < 24:
            t = (dy+24)/48
            color = (round(44+78*t), round(195-130*t), round(224-20*t))
            if abs(math.hypot(dx*2, dy)-24)<1.75 or abs(dy)<1.45:
                color = (159,222,252)
        if orbit and (r>=24 or v>0):
            color = (245,240,255)
        if math.hypot(x-56,y-13)<4.75:
            color = (255,201,103)
        return color
    if name == 'wifi_check':
        radius = math.hypot(x-32, y-54)
        if y < 49 and abs(x-32) <= (54-y)*1.15 and any(abs(radius-r) < 3.2 for r in (18,31,44)):
            t = max(0,min(1,(y-8)/42))
            color = (round(102+29*t),round(206-89*t),round(229-31*t))
        if math.hypot(x-32,y-54) < 4.5:
            color = (164,137,213)
        return color
    if name == 'https':
        # Download tray and a broad arrow, with a gold lock for verified HTTPS.
        # Match the native app set's shaded silhouettes and transparent margin.
        tray = [(5,40),(12,40),(12,51),(49,51),(49,40),(56,40),(56,55),(52,59),(9,59),(5,55)]
        if inside(x,y,tray):
            color = (116,96,160) if y < 54 else (80,65,121)
        if 8 <= x <= 53 and 54 <= y <= 56:
            color = (166,145,207)
        arrow = [(23,6),(35,6),(35,25),(46,25),(29,44),(12,25),(23,25)]
        if inside(x,y,arrow):
            t = max(0,min(1,(y-6)/38))
            color = (round(113-53*t),round(211-61*t),round(224-40*t))
        if 24 <= x <= 26 and 8 <= y <= 27:
            color = (169,236,240)
        shackle = math.hypot(x-49,y-37)
        if y <= 40 and 5 <= shackle <= 8:
            color = (239,214,158) if x < 49 else (180,145,87)
        if inside(x,y,[(39,39),(59,39),(61,41),(61,57),(59,59),(39,59),(37,57),(37,41)]):
            t = max(0,min(1,(y-39)/20))
            color = (round(255-31*t),round(217-53*t),round(138-63*t))
        if 40 <= x <= 58 and 40 <= y <= 42:
            color = (255,234,179)
        if math.hypot(x-49,y-48) < 2.2 or (48 <= x <= 50 and 48 <= y <= 53):
            color = (91,72,75)
        return color
    if name == 'file_search':
        color = desktop_symbol('explorer', x, y)
        radius = math.hypot(x-39, y-35)
        if distance(x, y, (48, 44, 59, 56)) < 4:
            color = (109, 82, 155)
        if radius <= 15:
            color = (232, 239, 255) if radius > 11 else (64, 108, 155)
        if radius < 9 and x < 38 and y < 34:
            color = (119, 171, 206)
        return color
    if name == 'archive_manager':
        if inside(x, y, [(8, 17), (32, 7), (56, 17), (56, 50), (32, 59), (8, 50)]):
            color = (172, 125, 74)
        if inside(x, y, [(8, 17), (32, 27), (56, 17), (32, 7)]):
            color = (239, 194, 125)
        if inside(x, y, [(32, 27), (56, 17), (56, 50), (32, 59)]):
            color = (200, 150, 91)
        if 28 <= x <= 36 and 27 <= y <= 55:
            color = (64, 58, 76)
            if (int((y-27)/4) % 2 == 0 and x < 32) or (int((y-27)/4) % 2 == 1 and x >= 32):
                color = (231, 226, 237)
        if 28 <= x <= 36 and 38 <= y <= 45:
            color = (239, 205, 113) if x < 30 or x > 34 or y < 40 or y > 43 else (64, 58, 76)
        return color
    if name == 'settings':
        for row, knob in ((16, 23), (32, 42), (48, 28)):
            if 6 <= x <= 58 and abs(y-row) <= 2:
                color = (168, 151, 196)
            radius = (x-knob)**2 + (y-row)**2
            if radius <= 49:
                color = (137, 100, 181) if radius > 25 else (226, 207, 248)
        return color
    if name == 'explorer':
        if inside(x, y, [(4, 13), (7, 9), (25, 9), (31, 16), (57, 16), (60, 20), (59, 54), (5, 54)]):
            color = (209, 140, 35)
        if inside(x, y, [(7, 13), (24, 13), (30, 20), (56, 20), (56, 48), (7, 48)]):
            color = (255, 215, 115)
        if 11 <= x <= 55 and 22 <= y <= 36:
            color = (79, 158, 219)
        if 14 <= x <= 55 and 26 <= y <= 38:
            color = (236, 245, 253)
        if inside(x, y, [(3, 29), (61, 29), (57, 55), (7, 55)]):
            t = (y-29)/26
            color = (255-round(t*15), 205-round(t*31), 85-round(t*36))
        if inside(x, y, [(3, 29), (61, 29), (60.5, 31), (3.5, 31)]):
            color = (255, 229, 155)
        if inside(x, y, [(7, 53), (57.3, 53), (57, 55), (7, 55)]):
            color = (220, 151, 36)
    elif name == 'video_player':
        if 5 <= x <= 59 and 10 <= y <= 54:
            color = (65, 71, 96)
        if 11 <= x <= 53 and 14 <= y <= 50:
            color = (29, 34, 54)
        if any(a <= y <= a+5 for a in (14,25,36,47)) and (6 <= x <= 9 or 55 <= x <= 58):
            color = (205, 214, 231)
        if inside(x, y, [(25,21),(25,43),(43,32)]):
            color = (215, 186, 255)
    elif name == 'music_player':
        # A navy record with silver rim and warm play badge. Use the same
        # full-canvas, shaded silhouettes as the other native app icons.
        radius = math.hypot(x-29, y-29)
        if math.hypot(x-30, y-31) <= 26:
            color = (40, 59, 82)
        if radius <= 26:
            color = (190, 209, 227) if y < 29 else (117, 147, 176)
        if radius <= 23:
            color = (34, 53, 78)
            if any(abs(radius-r) < .45 for r in (14, 17, 20)):
                color = (60, 82, 109)
            if y < 27 and -3 < x-y < 8:
                color = (71, 98, 127)
        if radius <= 10:
            color = (155, 134, 209) if y < 29 else (110, 88, 166)
        if radius <= 2.5:
            color = (223, 232, 243)
        if math.hypot(x-47, y-47) <= 14:
            color = (143, 91, 31)
        if math.hypot(x-46, y-45) <= 13:
            color = (255, 216-round((y-32)*1.8), 128-round(y-32))
        if inside(x, y, [(43, 38), (43, 52), (53, 45)]):
            color = (70, 60, 85)
    elif name == 'image_viewer':
        if 5 <= x <= 59 and 10 <= y <= 55:
            color = (210, 219, 238)
        if 8 <= x <= 56 and 13 <= y <= 51:
            color = (44, 73, 116)
        if 12 <= x <= 52 and 17 <= y <= 47:
            color = (105, 168, 210)
            if math.hypot(x-42, y-25) <= 5:
                color = (255, 222, 140)
            if inside(x, y, [(12, 43), (24, 26), (38, 47), (12, 47)]):
                color = (210, 235, 233)
            if inside(x, y, [(25, 47), (40, 32), (52, 43), (52, 47)]):
                color = (99, 160, 141)
    elif name == 'task_manager':
        if inside(x, y, [(7, 9), (58, 9), (61, 12), (61, 48), (58, 51), (7, 51), (4, 48), (4, 12)]):
            color = (38, 70, 101)
        if 26 <= x <= 39 and 48 <= y <= 56:
            color = (111, 146, 175) if x < 32 else (79, 116, 150)
        if inside(x, y, [(22, 54), (43, 54), (48, 58), (17, 58)]):
            color = (161, 187, 208) if y < 56 else (84, 121, 153)
        if inside(x, y, [(6, 7), (57, 7), (60, 10), (60, 46), (57, 49), (6, 49), (3, 46), (3, 10)]):
            color = (165, 197, 222)
        if 6 <= x <= 57 and 8 <= y <= 10:
            color = (221, 237, 248)
        if 7 <= x <= 56 and 12 <= y <= 44:
            t = (y-12)/32
            color = (19, 43-round(t*7), 62-round(t*7))
            if any(abs(x-col) < .4 for col in (16, 24, 32, 40, 48)) or any(abs(y-row) < .4 for row in (20, 28, 36)):
                color = (35, 73, 89)
            trace = [(9, 33), (17, 33), (23, 25), (28, 37), (34, 18), (39, 30), (45, 30), (50, 24), (54, 24)]
            if any(distance(x, y, (*a, *b)) < 1.05 for a, b in zip(trace, trace[1:])):
                color = (105, 235, 214)
        if 7 <= x <= 56 and 46 <= y <= 47:
            color = (111, 156, 191)
        if 51 <= x <= 54 and 46 <= y <= 47:
            color = (122, 224, 202)
    else:
        if 9 <= x <= 55 and 6 <= y <= 59:
            color = (33, 102, 163)
        if 13 <= x <= 54 and 5 <= y <= 56:
            color = (222, 235, 247)
        if 17 <= x <= 53 and 6 <= y <= 55:
            color = (248, 251, 255)
        if 13 <= x <= 54 and 5 <= y <= 16:
            color = (100, 182, 238) if y < 8 else (62, 155, 222)
        if 13 <= x <= 16 and 16 < y <= 56:
            color = (169, 211, 242)
        if 21 <= x <= 48 and any(abs(y-row) < .75 for row in (24, 31, 38, 45)):
            color = (127, 169, 197)
        for ring in (17, 25, 33, 41, 49):
            if distance(x, y, (ring, 3, ring, 11)) < 1.3:
                color = (54, 86, 112)
            if distance(x, y, (ring-.4, 3, ring-.4, 10)) < .45:
                color = (205, 225, 242)
    return color


def icon_pixels(name, size):
    colors = {'terminal': (59, 116, 195), 'application-default': (81, 116, 198),
              'visual-test': (39, 153, 151), 'rainbow': (143, 89, 191),
              'boot-log': (76, 132, 159), 'counter': (194, 126, 47), 'win_test': (39, 153, 151),
              'explorer': (91, 67, 132), 'notepad': (76, 115, 146)}
    lines = {
        'notepad': [(21, 18, 43, 18), (43, 18, 43, 46), (43, 46, 21, 46),
                    (21, 46, 21, 18), (26, 26, 38, 26), (26, 33, 38, 33), (26, 40, 34, 40)],
        'terminal': [(19, 23, 28, 31), (28, 31, 19, 39), (34, 40, 45, 40)],
        'boot-log': [(22, 21, 42, 21), (22, 29, 42, 29), (22, 37, 42, 37), (22, 45, 34, 45)],
        'counter': [(23, 21, 23, 43), (32, 21, 32, 43), (20, 28, 44, 28), (20, 36, 44, 36)],
        'application-default': [(20, 21, 44, 21), (20, 21, 20, 43), (44, 21, 44, 43),
                                (20, 43, 44, 43), (20, 27, 44, 27)],
        'explorer': [(19, 25, 27, 25), (27, 25, 30, 29), (30, 29, 45, 29),
                     (19, 25, 19, 43), (19, 43, 45, 43), (45, 29, 45, 43)],
    }
    pixels = bytearray()
    for py in range(size):
        for px in range(size):
            sums = [0, 0, 0, 0]
            for sy in range(4):
                for sx in range(4):
                    x, y = (px+(sx+.5)/4)*64/size, (py+(sy+.5)/4)*64/size
                    if name in ('quill', 'ledger', 'explorer', 'notepad', 'task_manager', 'image_viewer', 'music_player', 'video_player', 'settings', 'file_search', 'archive_manager', 'https', 'wifi_check', 'browser'):
                        color = desktop_symbol(name, x, y)
                        if color is not None:
                            for i in range(3): sums[i] += color[i]
                            sums[3] += 255
                        continue
                    # Rounded tile, with a transparent margin for every theme.
                    dx, dy = max(abs(x-32)-17, 0), max(abs(y-32)-17, 0)
                    if dx*dx+dy*dy > 9*9:
                        continue
                    color = colors[name]
                    if name == 'explorer':
                        white = False
                        # A connected, sloping tab above the front panel.
                        if 19 <= x <= 45 and 24 <= y <= 43:
                            color = (204, 156, 77)
                        if 19 <= x <= 31 and 20 <= y < 26 and y >= 20 + max(0, x-27):
                            color = (227, 181, 100)
                        if 18 <= x <= 46 and 28 <= y <= 44:
                            color = (239, 194, 117)
                        if 19 <= x <= 45 and 28 <= y < 30:
                            color = (255, 220, 153)
                    elif name in ('visual-test', 'win_test'):
                        white = 19 <= x <= 45 and 19 <= y <= 45 and (int((x-19)/13)+int((y-19)/13)) % 2 == 0
                    elif name == 'rainbow':
                        white = False
                        radius = math.hypot(x-32, y-39)
                        if y <= 39 and 13 <= radius <= 22:
                            color = [(255, 176, 131), (255, 222, 143), (148, 230, 209)][min(2, int((22-radius)/3))]
                    else:
                        white = any(distance(x, y, line) < 1.65 for line in lines[name])
                    if white:
                        color = (245, 249, 255)
                    for i in range(3): sums[i] += color[i]
                    sums[3] += 255
            alpha = (sums[3]+8)//16
            samples = sums[3]//255
            pixels.extend([*(round(sums[i]/samples) if samples else 0 for i in range(3)), alpha])
    return pixels


def icon(name, size):
    return png(size, size, icon_pixels(name, size))


def office_header():
    """Embed the same artwork for controls which cannot load PNGs at runtime."""
    lines = ['// Generated by tools/create_default_icons.py from the package artwork.',
             '#pragma once', '#include <stdint.h>', 'namespace office_art {']
    for name in ('quill', 'ledger'):
        pixels = icon_pixels(name, 32)
        colors = {}
        indices = []
        for r, g, b, a in struct.iter_unpack('BBBB', pixels):
            color = (a << 24) | (r << 16) | (g << 8) | b
            indices.append(colors.setdefault(color, len(colors)))
        lines.append(f'constexpr uint32_t {name}_colors[] = {{')
        lines.extend('    ' + ','.join(f'0x{c:08x}' for c in list(colors)[i:i+8]) + ','
                     for i in range(0, len(colors), 8))
        lines.extend(['};', f'constexpr uint8_t {name}[32][32] = {{'])
        lines.extend('    {' + ','.join(map(str, indices[i:i+32])) + '},'
                     for i in range(0, len(indices), 32))
        lines.append('};')
    lines.append('}')
    return '\n'.join(lines) + '\n'



def main():
    names = ('quill', 'ledger', 'terminal', 'application-default', 'visual-test', 'rainbow', 'boot-log', 'counter', 'win_test', 'explorer', 'notepad', 'task_manager', 'image_viewer', 'music_player', 'video_player', 'settings', 'file_search', 'archive_manager', 'https', 'wifi_check', 'browser')
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--only', choices=names, help='Regenerate one icon family')
    args = parser.parse_args()
    if args.only in (None, 'quill', 'ledger'):
        header = Path(__file__).resolve().parents[1] / 'user/office_art.h'
        header.write_bytes(office_header().encode('ascii'))
    for size in (16, 24, 32, 48, 64, 128, 256):
        folder = ROOT / f'{size}x{size}/apps'
        folder.mkdir(parents=True, exist_ok=True)
        for name in ((args.only,) if args.only else names):
            (folder / f'{name}.png').write_bytes(icon(name, size))


if __name__ == '__main__':
    main()
