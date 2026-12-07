WyzarOS Video Player 0.1

Open local MP4 videos from Explorer, the Start menu or Ctrl+O.
Supported: 8-bit H.264 YUV 4:2:0 up to 1920x1080, optional mono/stereo AAC
at 8-48 kHz. Compatible Baseline, Main and High I/P clips automatically try
Intel decoding on the ThinkPad E470. B-frames use software decoding.
After an offscreen test, the Intel render engine can convert and scale video
from either decoder. Fullscreen controls temporarily use software rendering.
In /home/video-status.txt, vcs_frames counts hardware-decoded pictures and
rcs_completed counts GPU images published to the window.

Space: play/pause. Left/Right: seek five seconds. M: app mute. S: stop.
Click the seek bar for another position, or the volume bar for app volume.
Video retains its aspect ratio. Late frames can be dropped to follow audio.
Resize or maximize for sharp native controls and filtered source-detail video.
F / F11 or double-click the picture: fullscreen. Esc: restore the prior window.
Fullscreen controls and pointer hide during playback; move the pointer to show.
The shared OS mixer allows other sound applications to keep playing.
Playback prebuffers sound and pictures, services sound before video, and shares
a read cache between independent tracks. Baseline SSE2 accelerates decoding and
conversion; AVX is not used. Stop, EOF and close export /home/video-status.txt
with continuity and I/O timings for troubleshooting on physical hardware.

GPL-2.0-or-later application, reusing the native Doom runtime under that license.
FFmpeg 7.1.6 decoder/demuxer subset: LGPL-2.1-or-later. No GPL FFmpeg components.
musl 1.2.5 math and UTC helpers: MIT and notices in MUSL-COPYRIGHT.txt.
Complete buildable source and link rules are supplied in the OS repository:
user/video, third_party/ffmpeg, third_party/musl-math, tools/vendor_video_codecs.py.
See COPYING, FFMPEG-LGPL.txt and MUSL-COPYRIGHT.txt.
