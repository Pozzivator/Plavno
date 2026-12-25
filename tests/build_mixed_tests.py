from pathlib import Path
import subprocess
p=Path(__file__).resolve().parent.parent
namespace={'__file__':str(p/'build_win.py')}
text=(p/'build_win.py').read_text('utf-8');text=text[:text.index("print('Собираю")]
exec(compile(text,str(p/'build_win.py'),'exec'),namespace)
cmd=namespace['cmd'];cmd[cmd.index('src/main.cpp')]='tests/mixed_wave_test.cpp';cmd[cmd.index('--subsystem')+1]='console';cmd[cmd.index('--name')+1]='mixed_wave_test'
subprocess.run(cmd,cwd=p,check=True)
r=subprocess.run([str(p/'mixed_wave_test.exe'),'--live'],cwd=p,text=True,capture_output=True,timeout=240)
(p/'mixed-wave-results.txt').write_text(r.stdout+r.stderr,encoding='utf-8');print(r.stdout+r.stderr,flush=True);raise SystemExit(r.returncode)
