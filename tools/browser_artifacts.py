"""Inspect disposable browser captures and keep recent numbered test images."""
import argparse
from pathlib import Path
import re
import subprocess
import time


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--prune", action="store_true", help="remove the listed ignored artifacts")
    parser.add_argument("--keep-images", type=int, default=2, help="number of newest images to keep, at least two")
    args = parser.parse_args()
    if args.keep_images < 2:
        parser.error("--keep-images must be at least two")
    project = Path(__file__).resolve().parent.parent
    folder = (project / ".storage-test/browser").resolve()
    if not folder.is_relative_to(project):
        raise SystemExit("Artifact directory is outside the project")
    if not folder.is_dir():
        print("No browser artifacts")
        return
    files = [p for p in folder.iterdir() if p.is_file() and not p.is_symlink()]
    images = sorted((p for p in files if re.fullmatch(r"webkit-[0-9]{3}\.img", p.name)),
                    key=lambda p: int(p.stem[-3:]), reverse=True)
    protected = set(images[:args.keep_images])
    protected.add(folder / "webkit-013.img")
    candidates = []
    for image in images:
        if image not in protected:
            candidates.append(image)
            launcher = folder / ("run-" + image.stem[-3:] + ".sh")
            if launcher.is_file() and not launcher.is_symlink():
                candidates.append(launcher)
    cutoff = time.time() - 3600
    for capture in files:
        png = capture.with_suffix(".png")
        if (capture.suffix == ".ppm" and capture.stat().st_mtime < cutoff
                and png.is_file() and not png.is_symlink() and png.stat().st_size):
            candidates.append(capture)
    if candidates:
        relative = [p.relative_to(project).as_posix() for p in candidates]
        result = subprocess.run(["git", "check-ignore", "-z", "--stdin"], cwd=project,
                                input=("\0".join(relative) + "\0").encode(),
                                stdout=subprocess.PIPE, check=False)
        if result.returncode not in (0, 1):
            raise SystemExit("Could not verify ignored artifacts")
        ignored = set(result.stdout.decode().split("\0"))
        candidates = [p for p in candidates if p.relative_to(project).as_posix() in ignored]
    total = 0
    for candidate in candidates:
        size = candidate.stat().st_size
        print(f"{candidate.relative_to(project)}  {size / 1024**2:.1f} MiB")
        total += size
        if args.prune:
            candidate.unlink()
    verb = "Freed" if args.prune else "Can free"
    print(f"{verb} {total / 1024**3:.2f} GiB from {len(candidates)} files")
    print("Kept the two newest numbered images, any additional requested images, and build 013")
    if not args.prune:
        print("Use --prune to remove the listed files")


if __name__ == "__main__":
    main()
