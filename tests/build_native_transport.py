from pathlib import Path
import sys,subprocess
p=Path(__file__).resolve().parent.parent
namespace={'__file__':str(p/'build_win.py')}
text=(p/'build_win.py').read_text('utf-8');text=text[:text.index("print('Собираю")]
exec(compile(text,str(p/'build_win.py'),'exec'),namespace)
cmd=namespace['cmd'];cmd[cmd.index('src/main.cpp')]='tests/native_room_transport.cpp'
cmd[cmd.index('--subsystem')+1]='console';cmd[cmd.index('--name')+1]='room_transport_native'
subprocess.run(cmd,cwd=p,check=True)
r=subprocess.run([str(p/'room_transport_native.exe')],cwd=p,text=True,capture_output=True,timeout=90)
(p/'native-transport-results.txt').write_text(r.stdout+r.stderr,encoding='utf-8')
print(r.stdout+r.stderr);sys.exit(r.returncode)
