import json,os,subprocess,shutil
from pathlib import Path
root=Path('/tmp/586-sanitized-exports');root.mkdir(exist_ok=True)
results=[]
for fmt in range(19):
 for mode in ('unmasked','optimized','empty','isolated','sparse','holes','dense'):
  for fit in (0,1):
   case=f'{fmt}-{mode}-{fit}';folder=root/case;folder.mkdir(exist_ok=False)
   for name in ('color.png','normal.png'):
    shutil.copyfile(Path('/tmp/586-compatibility-verified/candidate')/case/name,folder/name)
   env=dict(os.environ,LD_LIBRARY_PATH='/tmp/assimp-586-asan/bin',ASAN_OPTIONS='detect_leaks=1:halt_on_error=1',UBSAN_OPTIONS='halt_on_error=1',OMP_NUM_THREADS='1')
   with (folder/'process.log').open('w') as log:
    run=subprocess.run(['/tmp/586-sanitize-fixed-probe',str(folder),str(fmt),mode,str(fit),'17','11','0'],env=env,stdout=log,stderr=subprocess.STDOUT,timeout=60)
   snapshot=json.loads((folder/'result.json').read_text()) if (folder/'result.json').exists() else None
   ok=run.returncode==0 and snapshot=={'exported':mode not in ('empty','isolated')}
   results.append(dict(case=case,exit=run.returncode,snapshot=snapshot,passed=ok))
   (root/'results.json').write_text(json.dumps(results,indent=2)+'\n')
   if not ok: print(case,run.returncode,snapshot,flush=True)
print(sum(r['passed'] for r in results),'/',len(results),flush=True)
