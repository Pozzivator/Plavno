from pathlib import Path
import subprocess
p=Path(__file__).resolve().parent.parent
ns={'__file__':str(p/'build_win.py')}
text=(p/'build_win.py').read_text('utf-8').split("print('Собираю")[0]
exec(compile(text,str(p/'build_win.py'),'exec'),ns)
cmd=ns['cmd'];cmd[cmd.index('src/main.cpp')]='tests/ether_profile_test.cpp';cmd[cmd.index('--subsystem')+1]='console';cmd[cmd.index('--name')+1]='ether_profile_test'
subprocess.run(cmd,cwd=p,check=True)
r=subprocess.run([str(p/'ether_profile_test.exe')],cwd=p,text=True,capture_output=True,timeout=45)
(p/'ether-profile-results.txt').write_text(r.stdout+r.stderr,encoding='utf-8');print(r.stdout+r.stderr,flush=True);raise SystemExit(r.returncode)
