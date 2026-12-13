#!/usr/bin/env python3
"""Build the E470 S3 image with an original, hardware-compatible video in /home."""
import argparse
import hashlib
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output', type=Path, default=ROOT / 'wyzar-e470-video-resume.img')
    parser.add_argument('--ffmpeg')
    args = parser.parse_args()
    output = args.output.resolve()
    if output.exists():
        parser.error('Output already exists; choose a new name to preserve the previous test image')
    ffmpeg = args.ffmpeg or shutil.which('ffmpeg') or next(
        (ROOT / '.storage-test/media-port').glob('ffmpeg-*-amd64-static/ffmpeg'), None)
    if not ffmpeg:
        parser.error('Supply --ffmpeg with a build containing libx264 and AAC')
    clip = ROOT / '.storage-test/e470-video-sleep-test.mp4'
    subprocess.run([str(ffmpeg), '-v', 'error', '-y', '-f', 'lavfi', '-i',
                    'testsrc2=size=1280x720:rate=30', '-f', 'lavfi', '-i',
                    'sine=frequency=440:sample_rate=48000', '-t', '120',
                    '-c:v', 'libx264', '-preset', 'fast', '-crf', '28',
                    '-profile:v', 'main', '-pix_fmt', 'yuv420p', '-refs', '1',
                    '-threads', '2', '-g', '60', '-bf', '0', '-x264-params',
                    'weightp=0:cabac=1', '-c:a', 'aac', '-ac', '2', '-b:a',
                    '128k', '-movflags', '+faststart', str(clip)], check=True)
    subprocess.run([sys.executable, str(ROOT / 'tools/make_usb_image.py'),
                    '--debug', '--e470-sleep', '--output', str(output)], cwd=ROOT, check=True)
    with tempfile.TemporaryDirectory(prefix='e470-video-', dir=ROOT / '.storage-test') as directory:
        partition = Path(directory) / 'root.img'
        with output.open('rb') as disk, partition.open('wb') as root:
            disk.seek(446 + 16 + 8)
            start, sectors = struct.unpack('<II', disk.read(8))
            if not start or not sectors or (start + sectors) * 512 > output.stat().st_size:
                raise RuntimeError('Invalid system partition')
            disk.seek(start * 512)
            shutil.copyfileobj(disk, root)
        destination = '/home/e470-video-sleep-test.mp4'
        subprocess.run(['debugfs', '-w', '-R', f'write "{clip}" {destination}', str(partition)], check=True)
        saved = subprocess.check_output(['debugfs', '-R', 'cat ' + destination, str(partition)],
                                        stderr=subprocess.DEVNULL)
        if hashlib.sha256(saved).digest() != hashlib.sha256(clip.read_bytes()).digest():
            raise RuntimeError('Packaged test clip does not match source')
        subprocess.run(['e2fsck', '-fn', str(partition)], check=True, capture_output=True)
        with output.open('r+b') as disk, partition.open('rb') as root:
            disk.seek(start * 512)
            shutil.copyfileobj(root, disk)
    print(f'Created {output.name} with {destination} (120 s, 720p H.264 I/P + AAC)')


if __name__ == '__main__':
    main()
