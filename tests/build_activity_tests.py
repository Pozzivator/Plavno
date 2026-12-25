from pathlib import Path
import subprocess
p=Path(__file__).resolve().parent.parent
ns={'__file__':str(p/'build_win.py')};s=(p/'build_win.py').read_text('utf-8');exec(compile(s[:s.index("print('Собираю")],str(p/'build_win.py'),'exec'),ns)
cmd=ns['cmd'];cmd[cmd.index('src/main.cpp')]='tests/native_activity_test.cpp';cmd[cmd.index('--subsystem')+1]='console';cmd[cmd.index('--name')+1]='native_activity_test'
subprocess.run(cmd,cwd=p,check=True)
r=subprocess.run([str(p/'native_activity_test.exe')],cwd=p,capture_output=True,text=True,timeout=180);(p/'native-activity-results.txt').write_text(r.stdout+r.stderr,encoding='utf-8');print(r.stdout+r.stderr,flush=True);raise SystemExit(r.returncode)
