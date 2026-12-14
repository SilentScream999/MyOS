"""Wait for actual shell/task readiness instead of racing QEMU boot rendering."""
import time

def wait_shell(number,symbols):
    deadline=time.monotonic()+20
    while time.monotonic()<deadline:
        if number(symbols['g_terminal_shell_ready'],1):return
        time.sleep(.1)
    raise AssertionError('Shell did not reach its first input request')

def wait_task(number,memory,symbols,next_at,exec_at,path):
    deadline=time.monotonic()+20
    while time.monotonic()<deadline:
        head=number(symbols['g_task_list']);candidate=head
        for _ in range(100):
            if memory(candidate+exec_at,256).split(b'\0')[0]==path.encode():return candidate
            candidate=number(candidate+next_at)
            if candidate==head:break
        time.sleep(.1)
    raise AssertionError('Probe did not launch: '+path)
