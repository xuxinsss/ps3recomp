"""Exact-byte hash reuse against the existing decoder, including negative controls."""
import os, subprocess, tempfile
from pathlib import Path
from msvc_env import environ
root=Path(__file__).resolve().parents[1]
header=(root/'libs/video/rsx_fp_hash_cache.h').read_text()
controls={
    'skip_live_check':('if (memcmp(code + offset, entry->bytes + offset, 16)) break;', 'if (0) break;'),
    'branch_as_constant':('!(w2 & (1u << 31)) &&', '1 &&'),
    'hash_constants':('if (!(w2 & (1u << 31)) &&', 'if (0 && !(w2 & (1u << 31)) &&')}
with tempfile.TemporaryDirectory(prefix='fp-hash-cache-') as tmp:
    d=Path(tmp);env=environ()
    for name,change in [('oracle',None),*controls.items()]:
        source=header
        if change:
            old,new=change;assert source.count(old)==1;source=source.replace(old,new)
        (d/'rsx_fp_hash_cache.h').write_text(source)
        exe=d/(name+('.exe' if os.name=='nt' else ''))
        sources=[str(root/'libs/video/tests/test_fp_hash_cache.c'),str(root/'libs/video/rsx_fp_decompiler.c')]
        includes=[d,root/'include',root/'libs/video']
        if os.name=='nt':
            cmd=[os.environ.get('CC','clang-cl'),'/nologo','/W3','/O2','/D_CRT_SECURE_NO_WARNINGS',*['/I'+str(x) for x in includes],*sources,'/Fe:'+str(exe)]
        else:
            cmd=[os.environ.get('CC','cc'),'-std=gnu17','-O2',*['-I'+str(x) for x in includes],*sources,'-lm','-o',str(exe)]
        subprocess.run(cmd,cwd=d,env=env,check=True)
        run=subprocess.run([str(exe)],capture_output=True,text=True,timeout=30)
        print(name,run.returncode,run.stdout.strip(),run.stderr.strip(),flush=True)
        if (run.returncode==0)!=(change is None):raise RuntimeError(name+' unexpected result')
