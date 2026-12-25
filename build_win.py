# Plavno 2.5.1 — сборка Plavno.exe на Windows:   python build_win.py
# Нужен Python 3.8+. Zig 0.13.0 (как в build.sh) ставится из PyPI (пакет ziglang), если его ещё нет.
import glob, os, subprocess, sys
if hasattr(sys.stdout, 'reconfigure'):
    sys.stdout.reconfigure(encoding='utf-8', errors='replace')
os.chdir(os.path.dirname(os.path.abspath(__file__)))
try:
    import ziglang  # noqa: F401
except ImportError:
    print('Zig не найден — ставлю ziglang==0.13.0 из PyPI…', flush=True)
    subprocess.check_call([sys.executable, '-m', 'pip', 'install', 'ziglang==0.13.0'])
cache = os.path.join(os.environ.get('LOCALAPPDATA') or os.getcwd(), 'plavno-zig')
libs = ('-lc -lc++ -ld2d1 -ld3d11 -ldxgi -ldcomp -ldwrite -lwindowscodecs -lwinhttp -lbcrypt -lcrypt32 -lole32 '
        '-loleaut32 -luuid -ldwmapi -lshell32 -luser32 -lgdi32 -lpsapi -lavrt -lshlwapi -ladvapi32 -lws2_32 -liphlpapi').split()
faad = sorted(glob.glob('third_party/faad/libfaad/*.c'))
if not faad:
    sys.exit('Не нашёл third_party/faad/libfaad/*.c — запусти скрипт из папки Plavno-2.5.1')
cmd = [sys.executable, '-m', 'ziglang', 'build-exe', '-target', 'x86_64-windows-gnu', '-O', 'ReleaseSmall', '-fstrip',
       '--subsystem', 'windows', '--cache-dir', cache, '--global-cache-dir', cache + '-global',
       '-cflags', '-std=c++17', '-fno-exceptions', '-fno-rtti', '-fno-threadsafe-statics', '-Wno-unused-function',
       '-Wno-unused-variable', '-Wno-missing-braces', '-Wno-c99-designator', '-Wno-writable-strings', *sys.argv[1:], '--',
       'src/main.cpp', 'res/plavno.rc',
       '-cflags', '-std=c99', '-DHAVE_INTTYPES_H=1', '-DHAVE_MEMCPY=1', '-DHAVE_STRING_H=1', '-DHAVE_STRINGS_H=1',
       '-DHAVE_SYS_TYPES_H=1', '-DHAVE_SYS_STAT_H=1', '-DHAVE_LRINTF=1', '-DPACKAGE_VERSION="2.11.4"', '-DLC_ONLY_DECODER',
       '-Ithird_party/faad', '-Ithird_party/faad/libfaad', '-Wno-everything', '--',
       *faad, *libs, '--name', 'Plavno-new']

print('Собираю Plavno.exe (первый раз — 1–3 минуты)…', flush=True)
rc = subprocess.call(cmd)
if rc == 0 and os.path.exists('Plavno-new.exe'):
    if os.path.exists('Plavno.exe'):
        import shutil
        shutil.copy2('Plavno.exe', 'Plavno-before-update.exe')
    os.replace('Plavno-new.exe', 'Plavno.exe')
    print('Готово: %s (%d байт)' % (os.path.abspath('Plavno.exe'), os.path.getsize('Plavno.exe')))
else:
    sys.exit('Сборка не удалась (код %d) — пришли вывод выше' % rc)
