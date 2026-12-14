"""Exercise the production EC IRQ finish routine with counted port I/O."""
from pathlib import Path
import subprocess

root=Path(__file__).resolve().parents[1]
out=root/'.storage-test'
out.mkdir(exist_ok=True)
source=(root/'src/drivers/battery_acpi.h').read_text()
start=source.index('static void finish_ec_events(')
end=source.index('static uint32_t failed_address',start)
(out/'ec_irq_idle_under_test.h').write_text(source[start:end])
for diagnostics in (0,1):
    binary=out/f'ec-irq-idle-test-{diagnostics}'
    subprocess.run(['clang++','-std=c++20','-O1','-g','-no-pie',
                    '-fsanitize=address,undefined',f'-DPOWER_DIAGNOSTICS={diagnostics}',
                    '-I.',str(root/'tests/ec_irq_idle_test.cpp'),'-o',str(binary)],
                   cwd=root,check=True)
    subprocess.run([str(binary)],check=True)
print('PASS: idle SCI avoids writes; IRQ, suspend, failed EC and external-mask rearming preserved')
