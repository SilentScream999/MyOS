#!/usr/bin/env python3
import subprocess
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
names='malloc calloc realloc free memcpy memmove memset memcmp strlen strcpy strncpy strcat strchr strrchr strstr strdup strcmp strncmp strcasecmp strncasecmp toupper tolower isspace isdigit isalpha isprint isalnum atoi abs strtol atof fabs atan getenv system exit abort fopen fclose fflush fseek feof ferror ftell fread fwrite fgetc fputc putchar puts fgets printf fprintf vfprintf snprintf vsnprintf sprintf sscanf remove rename mkdir access fileno isatty errno stdin stdout stderr'.split()
def main():
    out=ROOT/'.storage-test';out.mkdir(exist_ok=True)
    subprocess.run(['clang','-std=gnu11','-O1','-g','-no-pie','-fno-builtin','-fsanitize=address,undefined','-I.',
        *['-D'+n+'=doom_rt_'+n for n in names],'tests/doom_runtime_test.c','-o',str(out/'doom-runtime-test')],cwd=ROOT,check=True)
    subprocess.run([str(out/'doom-runtime-test')],cwd=ROOT,check=True)
    subprocess.run(['clang','-std=gnu11','-O1','-g','-no-pie','-fno-builtin','-fsanitize=address,undefined',
        '-I.','-Iuser/doom/libc','-Ithird_party/doomgeneric',*['-D'+n+'=doom_rt_'+n for n in names],
        'tests/doom_wad_test.c','-o',str(out/'doom-wad-test')],cwd=ROOT,check=True)
    subprocess.run([str(out/'doom-wad-test')],cwd=ROOT,check=True)
    subprocess.run(['clang++','-std=c++20','-O1','-g','-no-pie','-fsanitize=address,undefined','-I.',
        'tests/game_keys_test.cpp','-o',str(out/'game-keys-test')],cwd=ROOT,check=True)
    subprocess.run([str(out/'game-keys-test')],cwd=ROOT,check=True)
    subprocess.run(['clang++','-std=c++20','-O1','-g','-no-pie','-fsanitize=address,undefined','-I.',
        'tests/doom_iwad_test.cpp','-o',str(out/'doom-iwad-test')],cwd=ROOT,check=True)
    subprocess.run([str(out/'doom-iwad-test')],cwd=ROOT,check=True)
    subprocess.run(['clang','-std=gnu11','-O1','-g','-no-pie','-fno-builtin','-fsanitize=address,undefined',
        '-I.','-Iuser/doom/libc','-Ithird_party/doomgeneric','tests/doom_sound_test.c','-o',str(out/'doom-sound-test')],cwd=ROOT,check=True)
    subprocess.run([str(out/'doom-sound-test')],cwd=ROOT,check=True)
    subprocess.run(['clang','-std=gnu11','-O1','-g','-no-pie','-fno-builtin','-fsanitize=address,undefined',
        '-I.','-Iuser/doom/libc','-Ithird_party/doomgeneric',*['-D'+n+'=doom_rt_'+n for n in names],
        'tests/doom_io_audio_test.c','-o',str(out/'doom-io-audio-test')],cwd=ROOT,check=True)
    subprocess.run([str(out/'doom-io-audio-test')],cwd=ROOT,check=True)
    subprocess.run(['clang','-std=gnu11','-O1','-g','-no-pie','-fno-builtin','-fsanitize=address,undefined',
        '-I.','-Iuser/doom/libc','-Ithird_party/doomgeneric','tests/doom_audio_budget_test.c',
        '-o',str(out/'doom-audio-budget-test')],cwd=ROOT,check=True)
    subprocess.run([str(out/'doom-audio-budget-test')],cwd=ROOT,check=True)
    subprocess.run(['clang','-std=gnu11','-O1','-g','-no-pie','-fno-builtin','-fsanitize=address,undefined',
        '-I.','-Iuser/doom/libc','-Ithird_party/doomgeneric','tests/doom_music_test.c',
        'third_party/opal/opal.c','-o',str(out/'doom-music-test')],cwd=ROOT,check=True)
    wad=out/'freedoom1.wad'
    subprocess.run([str(out/'doom-music-test'),*([str(wad)] if wad.exists() else [])],cwd=ROOT,check=True)
    subprocess.run(['clang','-std=gnu11','-O1','-g','-no-pie','-fno-builtin','-fsanitize=address,undefined',
        '-I.','-Iuser/doom/libc','-Ithird_party/doomgeneric',*['-D'+n+'=doom_rt_'+n for n in names],
        'tests/doom_gm_test.c','third_party/opal/opal.c','-lm','-o',str(out/'doom-gm-test')],cwd=ROOT,check=True)
    subprocess.run([str(out/'doom-gm-test'),str(ROOT/'third_party/timgm6mb/TimGM6mb.sf2')],cwd=ROOT,check=True)
if __name__=='__main__':main()
