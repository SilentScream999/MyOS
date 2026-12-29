"""Extract the SM120 probe compiled by CUDA 12.8.93 ptxas -O3 -arch=sm_120."""
import struct
import sys
from pathlib import Path

source = {(): "probe", ("--gradient",): "gradient", ("--motion",): "motion", ("--rainbow",): "rainbow", ("--layers",): "layers"}[tuple(sys.argv[2:])]
data = Path(sys.argv[1]).read_bytes()
assert data[:6] == b"\x7fELF\x02\x01"
assert struct.unpack_from("<H", data, 18)[0] == 190
assert struct.unpack_from("<I", data, 48)[0] == 0x06007802
offset = struct.unpack_from("<Q", data, 40)[0]
size, count, index = struct.unpack_from("<HHH", data, 58)
sections = [struct.unpack_from("<IIQQQQIIQQ", data, offset+i*size) for i in range(count)]
names = data[sections[index][4]:]
by_name = {names[s[0]:].split(b"\0", 1)[0]: s for s in sections}
code = by_name[b".text.probe"]
assert code[5] == {"probe":384,"gradient":896,"motion":1024,"rainbow":10496,"layers":8192}[source] and not any(s[1] in (4, 9) and s[7] == sections.index(code) for s in sections)
const = by_name[b".nv.constant0.probe"]
assert const[5] == (952 if source in ("rainbow","layers") else 900 if source=="motion" else 896) and not any(data[const[4]:const[4]+const[5]])
words = struct.unpack_from(f"<{code[5]//4}I", data, code[4])
print(f"// Generated from tools/gb203_{source}.ptx with CUDA 12.8.93 ptxas for SM120.")
for i in range(0, len(words), 4):
    print("    " + ", ".join(f"0x{w:08x}" for w in words[i:i+4]) + ",")
