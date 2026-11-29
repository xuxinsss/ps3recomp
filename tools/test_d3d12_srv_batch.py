"""Exercise source-descriptor lifetime and detect three deliberately broken caches."""
import os,subprocess,tempfile
from pathlib import Path
from msvc_env import environ
root=Path(__file__).resolve().parents[1]
header=(root/'libs/video/rsx_d3d12_srv_batch.h').read_text()
controls={
 'collision':('if (current && e->draw==draw)return unit;','if (0)return unit;'),
 'generation':('if (++c->generation == 0)','if (c->generation == 0)'),
 'view_key':(' && a.mapping==b.mapping','')}
with tempfile.TemporaryDirectory(prefix='srv-batch-') as tmp:
 directory=Path(tmp);env=environ()
 for name,change in [('baseline',None),*controls.items()]:
  h=header
  if change:
   old,new=change
   assert h.count(old)==1;h=h.replace(old,new)
  (directory/'rsx_d3d12_srv_batch.h').write_text(h)
  binary=directory/(name+('.exe' if os.name=='nt' else ''))
  src=root/'libs/video/tests/test_d3d12_srv_batch.c'
  if os.name=='nt':
   cmd=[os.environ.get('CC','clang-cl'),'/nologo','/W4','/O2','/I'+str(directory),str(src),'/Fe:'+str(binary)]
  else:cmd=[os.environ.get('CC','cc'),'-std=c11','-Wall','-Wextra','-O2','-I'+str(directory),str(src),'-o',str(binary)]
  subprocess.run(cmd,cwd=directory,env=env,check=True)
  p=subprocess.run([str(binary)],cwd=directory,capture_output=True,text=True,timeout=30)
  print(name,p.stdout.strip(),p.stderr.strip(),flush=True)
  if (p.returncode==0)!=(change is None):raise RuntimeError('Unexpected control result: '+name)

if os.name=='nt':
 with tempfile.TemporaryDirectory(prefix='srv-batch-gpu-') as tmp:
  directory=Path(tmp);binary=directory/'test.exe'
  subprocess.run([os.environ.get('CC','clang-cl'),'/nologo','/W4','/EHsc',
   '/I'+str(root/'libs/video'),str(root/'libs/video/tests/test_d3d12_srv_batch_gpu.cpp'),
   '/Fe:'+str(binary)],cwd=directory,env=environ(),check=True)
  subprocess.run([str(binary)],cwd=directory,check=True,timeout=60)
