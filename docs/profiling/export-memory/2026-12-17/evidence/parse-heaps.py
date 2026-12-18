import concurrent.futures,json,subprocess,time
from pathlib import Path
root=Path('/tmp/586-heap')
printer='/nix/store/p9yk0m6yyvazl05x04vffss1ndw3ikvv-heaptrack-1.5.0-unstable-2025-07-21/bin/heaptrack_print'
def parse(folder):
 cmd=[printer,'--file',str(folder/'heaptrack.zst'),'--merge-backtraces=0','--flamegraph-cost-type=peak','--print-flamegraph',str(folder/'peak.txt')]
 with (folder/'peak-summary.txt').open('w') as log:
  subprocess.run(cmd,stdout=log,stderr=subprocess.STDOUT,check=True)
 totals={'all':0,'join':0,'scene_copy':0}
 for line in (folder/'peak.txt').read_text().splitlines():
  stack,n=line.rsplit(' ',1);n=int(n);totals['all']+=n
  if 'JoinVerticesProcess' in stack:totals['join']+=n
  elif 'SceneCombiner::Copy' in stack:totals['scene_copy']+=n
 return {'case':folder.name,'bytes_live_at_global_peak':totals}
# Only completed runs have result.json and a finalized capture.
r=json.loads((root/'runs.json').read_text())
folders=[root/f"{v['size']}-{v['mask']}-{v['repeat']}-{v['mode']}" for v in r]
with concurrent.futures.ThreadPoolExecutor(max_workers=2) as pool:
 results=list(pool.map(parse,folders))
(root/'peak-results.json').write_text(json.dumps(results,indent=2)+'\n')
print(json.dumps(results,indent=2))
