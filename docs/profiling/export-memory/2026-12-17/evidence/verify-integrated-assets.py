import importlib.util,json,hashlib
from pathlib import Path
script=Path('/tmp/hesiod-599-streaming/external/HighMap/tests/export_memory/compare.py')
spec=importlib.util.spec_from_file_location('comparison',script);m=importlib.util.module_from_spec(spec);spec.loader.exec_module(m)
root=Path('/tmp/586-integrated-comparison');r=json.loads((root/'results.json').read_text())
for c in r:
 fmt=int(c['case'].split('-')[0]);mode=c['case'].split('-')[1]
 for label,out in zip(('baseline','candidate'),c['outputs']):
  out['hashes']={p.name:m.asset_hash(p,fmt) for p in (root/label/c['case']).glob('asset.*')}
 a,b=c['outputs'];same_bytes=bool(a['hashes']) and a['hashes']==b['hashes']
 c['match']= (a['exit']==b['exit'] and (same_bytes or (a['exit']==0 and isinstance(a['snapshot'],dict) and a['snapshot']==b['snapshot'] and (not a['snapshot'].get('exported') or a['snapshot'].get('imported'))))) or (mode in ('empty','isolated') and b['exit']==0 and b['snapshot']=={'exported':False} and not b['hashes'])
print(sum(c['match'] for c in r),'/',len(r))
print([c['case'] for c in r if not c['match']])
Path('/tmp/586-integrated-verified.json').write_text(json.dumps({'process_run_results':str(root/'results.json'),'process_run_results_sha256':hashlib.sha256((root/'results.json').read_bytes()).hexdigest(),'comparison_source_sha256':hashlib.sha256(script.read_bytes()).hexdigest(),'cases':r},indent=2)+'\n')
assert len(r)==266 and all(c['match'] for c in r)
