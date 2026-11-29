"""Real staging with bounded snapshot lifetime; off/on and deterministic negative controls."""
import os,subprocess,tempfile
from pathlib import Path
from msvc_env import environ
root=Path(__file__).resolve().parents[1]
source=(root/'runtime/spu/spurs_job.c').read_text()
header=(root/'runtime/spu/spurs_job_snapshot.h').read_text()
controls={
 'overwrite_live':('header','s_snapshot_last ^ 1u','s_snapshot_last'),
 'wrong_handle':('header','s_snapshot_handle = handle;','s_snapshot_handle = handle ^ 1;'),
 'early_release':('source','    spu_mfc_release(ctx);\n    spu_coh_unregister(ctx);','    if (borrowed) spurs_snapshot_release();\n    spu_mfc_release(ctx);\n    spu_coh_unregister(ctx);')}
with tempfile.TemporaryDirectory(prefix='spurs-snapshot-') as temp:
    directory=Path(temp);env=environ()
    for name,change in [('off',None),('on',None),*controls.items()]:
        contents={'source':source,'header':header}
        if change:
            target,old,new=change;assert contents[target].count(old)==1;contents[target]=contents[target].replace(old,new)
        (directory/'spurs_job.c').write_text(contents['source'])
        (directory/'spurs_job_snapshot.h').write_text(contents['header'])
        binary=directory/(name+('.exe' if os.name=='nt' else ''))
        src=root/'runtime/spu/tests/test_spurs_job_snapshot.c'
        includes=[directory,root/'include',root/'runtime/spu',root/'runtime/platform']
        if os.name=='nt':
            cmd=[os.environ.get('CC','clang-cl'),'/nologo','/W3','/O2','/UNDEBUG','/D_CRT_SECURE_NO_WARNINGS',*['/I'+str(p) for p in includes],str(src),'/Fe:'+str(binary)]
        else:
            cmd=[os.environ.get('CC','cc'),'-std=gnu17','-O2','-UNDEBUG',*['-I'+str(p) for p in includes],str(src),str(root/'runtime/platform/win32_compat.c'),'-pthread','-lm','-o',str(binary)]
        subprocess.run(cmd,cwd=directory,env=env,check=True)
        runenv=dict(env,SPURS_JOB_LS_BORROW='0' if name=='off' else '1')
        p=subprocess.run([str(binary)],cwd=directory,env=runenv,capture_output=True,text=True,timeout=60)
        print(name,p.returncode,p.stdout.strip(),p.stderr[-1400:],flush=True)
        if (p.returncode==0)!=(change is None):raise RuntimeError('Unexpected snapshot result: '+name)
