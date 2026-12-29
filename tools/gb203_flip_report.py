"""Summarize the 5080 USB trace without treating shell redraws as GPU flips."""
import argparse
from pathlib import Path
import re


def summarize(trace):
    header = re.match(r"WyzarOS RTX 5080 Phase (12[\w.]+|13AB|13B\.1|13CD(?:\.1)?|13E|15A|15BCD|16A(?:\.1)?|17[ABC]) trace v1", trace)
    if not header:
        raise ValueError("expected a Phase 12, 13, 15, 16 or 17 trace")
    build = header[1]
    # The combined image retains 15A names for existing performance counters.
    phase = "15A" if build in ("15BCD", "16A", "16A.1", "17A", "17B", "17C") else build
    desktop = phase in ("13CD", "13CD.1", "13E", "15A")
    native = "12D confirmed A, B and origin" in trace
    path = "native flips enabled" if native else "native flips unconfirmed"
    yield f"Phase {build}  {path}"
    values = {}
    points = []
    cpu_samples = []
    compositor = None
    slow_times = []
    start = None
    operation = None
    for line in trace.splitlines():
        match = re.fullmatch(r"([0-9A-Fa-f]{8}) (.*)", line)
        if not match:
            continue
        tick, message = int(match[1], 16), match[2]
        if build in ("16A.1", "17A", "17B", "17C") and message.startswith("16A.1 "):
            if message.startswith("16A.1 firmware text | "):
                yield message
            elif message.startswith("16A.1 Xid: 0x"):
                xid = re.fullmatch(r"16A\.1 Xid: 0x([a-fA-F0-9]+)", message)
                if xid:
                    yield f"Firmware reported Xid {int(xid[1], 16)}"
            else:
                yield message
            continue
        if message.startswith("10A live desktop"):
            start = tick
        # Lock rows carry CPU observation times in microseconds.
        row = re.match(r"Lock \d+ (\d+) ", message)
        if row:
            slow_times.append(int(row[1]))
        metric = re.fullmatch(r"(.+): 0x([0-9A-Fa-f]+)", message)
        if metric:
            key, number = metric[1], int(metric[2], 16)
            values[key] = number
            if key in ("15D idle checks", "15D pointer only", "15D moving with damage",
                       "15D desktop updates", "15D animated updates"):
                operation = key
            elif key == "15D active us" and operation:
                values[operation + " us"] = number
                operation = None
            if start is not None and key == "15A compositor CPU busy per mille":
                compositor = number
            if start is not None and key == "15A presenter CPU busy per mille" and compositor is not None:
                cpu_samples.append((tick - start, compositor, number))
                compositor = None
            if key == phase + " copies" and start is not None:
                points.append((tick - start, number))
    if build in ("15BCD", "16A", "16A.1", "17A", "17B", "17C"):
        for event in ("15B CA7A hardware cursor active", "15B software cursor fallback",
                      "15B runtime software cursor fallback", "15B original cursor state restored"):
            if event in trace:
                yield event
        for key in ("15B CA7A advertised", "15B cursor moves", "15B cursor images",
                    "15C skipped clean snapshots", "15C heartbeat snapshots",
                    "15D wait overhead us", "15D notifier reads", "15A fixed status reads"):
            if key in values:
                yield f"{key} = {values[key]}"
        for key in ("15D idle checks", "15D pointer only", "15D moving with damage",
                    "15D desktop updates", "15D animated updates"):
            n = values.get(key)
            if n and key + " us" in values:
                yield f"{key}   {n} samples   {values[key + ' us']/n:.1f} active us per update"
    if build in ("16A", "16A.1", "17A", "17B", "17C"):
        for key, number in values.items():
            if key.startswith(("15B.1 ", "15E ", "15F ", "16A ", "17B ", "17C ")):
                value = hex(number) if key.startswith("15B.1 ") else number
                yield f"{key} = {value}"
    if build in ("17B", "17C"):
        if f"{build} sampled private gradients" in trace:
            yield "Integrated startup used row samples and the RAM splash."
        elif f"{build} exhaustive gradient" in trace:
            yield "Diagnostic startup used full readback."
    if build == "17C" and "17C shutdown trace in RAM" in trace:
        for action in ("shutdown", "restart"):
            if f"17C {action} requested while accelerated" in trace:
                yield f"Requested {action} with GPU presentation active."
                break
        else:
            yield "No active-driver power request recorded."
    if cpu_samples:
        elapsed = comp = pres = 0
        for ms, c, p in cpu_samples:
            if ms <= elapsed or max(c, p) > 1000:
                continue
            yield (f"{elapsed/1000:6.2f} to {ms/1000:6.2f} s   "
                   f"compositor core {c/10:.1f}%   presenter core {p/10:.1f}%")
            comp += (ms - elapsed) * c
            pres += (ms - elapsed) * p
            elapsed = ms
        if elapsed:
            yield (f"Mean core utilization   compositor {comp/elapsed/10:.1f}%   "
                   f"presenter {pres/elapsed/10:.1f}%")
    if "10B desktop target Hz" in values:
        yield f"Target {values['10B desktop target Hz']} Hz"
    if phase == "15A":
        for key in ("9 display measured period us", "14A measured refresh Hz", "14A period spread us",
                    "14B compositor period us", "15A private startup frames", "15A late threshold us",
                    "15A gaps near target", "15A gaps over target", "15A late animation gaps"):
            if key in values:
                yield f"{key} = {values[key]}"
        if "15A both banks match captured desktop" in trace:
            yield "Both private scanout banks matched the captured desktop."
    if desktop and points:
        yield "Desktop flips include idle time. App windows present only on change."
    if points and "10A live ms" in values:
        # Final statistics print after restoration. Exclude that delay.
        points[-1] = (values["10A live ms"], points[-1][1])
    last_ms = last_frames = 0
    for ms, frames in points:
        if ms > last_ms and frames >= last_frames:
            fps = 1000 * (frames - last_frames) / (ms - last_ms)
            unit = "flips/s" if desktop else "FPS"
            yield f"{last_ms/1000:6.2f} to {ms/1000:6.2f} s   {fps:6.1f} {unit}   {frames} cumulative frames"
            last_ms, last_frames = ms, frames
    if native:
        mode = values.get(phase + " interval mode")
        if mode is not None:
            names = ["measuring interval 1", "testing interval 0", "kept interval 1", "kept interval 0"]
            yield names[mode] if mode < len(names) else f"Unknown mode {mode}"
        if (desktop or phase in ("12E.2","13AB","13B.1")) and mode in (1, 2, 3):
            n = values.get(phase + " comparison samples")
            ref = values.get(phase + " reference misses")
            trial = values.get(phase + " trial misses")
            if n == 160 and ref is not None and trial is not None:
                yield f"Missed refreshes in 160 gaps each   interval 1 = {ref}   interval 0 = {trial}"
            else:
                yield "No complete pair of 160-gap measurements."
        good = values.get(phase + " gaps 4-6 ms", 0)
        slow = values.get(phase + " gaps >=6 ms", 0)
        if good + slow:
            yield f"Animation gaps   {good} at 4 to under 6 ms   {slow} at 6 ms or longer"
        if desktop:
            apps = values.get(phase + " app frames")
            hits = values.get(phase + " app cache hits")
            failed = values.get(phase + " failed layer pass")
            if phase + " app backdrop cache disabled" in trace:
                yield "Resolved app backdrop cache disabled."
            if failed is not None:
                name = {0:"base", 1:"horizontal", 2:"vertical", 3:"alpha"}.get(failed, str(failed))
                command = values.get(phase + " failed layer command", "?")
                yield f"Layer dispatch failed at {name} pass, command {command}."
            for label in ("GR submit or fence failure at", "CE raster, submit or fence failure at"):
                if label in values:
                    yield f"{label} {values[label]:#x}"
            for reason in ("fence timeout", "fence poll limit", "session deadline during fence",
                           "fence page selection failed", "completion guard mismatch", "queue publish failed"):
                if phase + " " + reason in trace:
                    yield f"Completion check failed ({reason})."
            for label in ("failed app scene", "failed layer pane", "failed layer step", "failed layer pixels",
                          "failed layer slot", "doorbell sent", "fence elapsed us", "fence polls",
                          "descriptor mismatch at step", "layer upload failed at pane", "capture mismatch at pane",
                          "layer mismatch X", "layer mismatch Y", "layer expected pixel", "layer observed pixel"):
                if phase + " " + label in values:
                    yield f"{label} = {values[phase + ' ' + label]}"
            for part in ("low","high"):
                expected = values.get(phase + " fence expected " + part)
                observed = values.get(phase + " fence observed " + part)
                if expected is not None and observed is not None:
                    yield f"Fence {part} expected {expected:#010x}, observed {observed:#010x}"
            if apps is None:
                yield "App counters unavailable."
            elif not apps:
                yield "No app-only GPU frames completed."
            elif hits is not None:
                yield f"App desktop   {apps} updates   {hits} cached ({hits/apps:.1%})   {apps-hits} rebuilds"
            else:
                yield f"App desktop   {apps} updates"
            for label in ("app alpha frames", "app blur frames", "app peak panes", "app idle skips", "app passes avoided",
                          "app pass Mpix saved", "app cache mean prep us", "app rebuild mean prep us"):
                if phase + " " + label in values:
                    yield f"{label} = {values[phase + ' ' + label]}"
        if desktop or phase in ("13AB","13B.1"):
            frames = values.get(phase + " layered frames")
            gap = values.get(phase + " mean gap us")
            if frames is None:
                yield "Layer counters unavailable."
            elif not frames:
                yield "No layered Rainbow frames recorded."
            else:
                if gap and values.get(phase + " intervals"):
                    yield f"Layered animation averaged {1_000_000 / gap:.1f} FPS across consecutive layered frames."
                if not values.get(phase + " multiple blurs"):
                    yield "The trace has no frames with multiple blur panes."
            for group, name in (("single","One blur"), ("multi","Two or more blurs"),
                                ("below","Alpha below all blurs"), ("between","Alpha between blurs"),
                                ("above","Alpha above all blurs"), ("mixed","Mixed alpha order")):
                key = f"{phase} {group} "
                n = values.get(key + "intervals")
                gap = values.get(key + "mean gap us")
                late = values.get(key + "late")
                if n and gap and late is not None:
                    wait = values.get(key + "handoff us")
                    extra = f"   mean handoff {wait} us" if wait is not None else ""
                    yield f"{name}   {1_000_000/gap:.1f} FPS   {late}/{n} late ({late/n:.1%}){extra}"
        if phase == "12E.1" and len(slow_times) >= 4:
            repeated = sum(abs(b-a-100000) <= 500 for a, b in zip(slow_times, slow_times[3:]))
            yield f"100 ms recurrence in CPU detail rows   {repeated}/{len(slow_times)-3}"
        for label in ("valid display gaps", "uncalibrated gaps", "slow spacing 20 ms",
                      "slow spacing 40 ms", "third slow gap at 100 ms", "renders before notifier check",
                      "partial bank copies", "bank copy MiB avoided", "mean private CE us",
                      "transparent app over pane frames", "overlay intervals", "overlay mean gap us",
                      "overlay peak gap us", "overlay late intervals", "stacking frames",
                      "layered frames", "with alpha", "multiple blurs", "peak panes", "extra grids",
                      "fused bottom", "clipped bottom", "filter Mpix avoided", "layered SM MHz",
                      "descriptors prepared during dispatch", "mean descriptor us", "pickups during notifier wait",
                      "mean base us", "mean horizontal us", "mean vertical us", "mean alpha us",
                      "capture KiB", "intervals", "late", "peak gap us", "mean gap us"):
            key = f"{phase} {label}"
            if key in values:
                yield f"{label} = {values[key]}"
        for key in ("12E live flips confirmed", "12E early snapshot releases", "12E notification failures",
                    phase + " gaps >=7500 us", phase + " late with early PUT",
                    phase + " mean PUT to confirmation us", phase + " F10 desktop samples matched"):
            if key in values:
                yield f"{key} = {values[key]}"
    if "Trace complete, worker returned" not in trace:
        yield "Incomplete trace. Shutdown is unconfirmed."
    elif "10A live desktop" not in trace:
        yield "No live desktop measurements."
    elif build in ("16A.1", "17A", "17B", "17C") and "16A.1 display fault, returning to software presentation" in trace:
        if "8D post-RM frame presented" in trace:
            yield "GPU session failed. Software desktop recovery verified."
        else:
            yield "GPU session failed. Software desktop recovery unconfirmed."
    elif f"NVIDIA {build} PASS" in trace and "8D post-RM frame presented" in trace:
        yield "Driver reported PASS and a desktop frame after recovery."
    else:
        yield "Check shutdown. Driver PASS or desktop recovery is missing."


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("logs", type=Path, nargs="+")
    for log in parser.parse_args().logs:
        try:
            print(*summarize(log.read_text(encoding="utf-8-sig")), sep="\n")
        except (OSError, ValueError) as error:
            parser.error(f"{log} - {error}")
