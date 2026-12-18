import json,shlex,subprocess
from pathlib import Path
root=Path('/tmp/hesiod-599-streaming');build=root/'build';hm=root/'external/HighMap'
entries=json.loads((build/'compile_commands.json').read_text())
entry=next(e for e in entries if e['file'].endswith('/export/export_asset.cpp'))
probe=next(e for e in entries if e['file'].endswith('/test_stream_asset.cpp'))
base=Path('/tmp/586-baseline-export.cpp')
base.write_text(subprocess.check_output(['git','show','origin/dev:HighMap/src/export/export_asset.cpp'],cwd=hm,text=True))
for mode in ('fixed',):
    objects=[]
    for name,src,template in [('export',base if mode=='baseline' else hm/'HighMap/src/export/export_asset.cpp',entry),('probe',hm/'tests/export_memory/probe.cpp',probe)]:
        cmd=shlex.split(template['command']);obj=f'/tmp/586-{mode}-{name}.o';objects.append(obj)
        cmd[cmd.index('-o')+1]=obj;cmd[cmd.index('-c')+1]=str(src)
        cmd+=['-fsanitize=address,undefined','-fno-omit-frame-pointer','-O1','-g','-I/tmp/assimp-586/include','-I/tmp/assimp-586-build-clean/include','-fno-fast-math']
        if mode=='fixed':cmd+=['-DHIGHMAP_ASSIMP_INPLACE_EXPORT']
        subprocess.run(cmd,cwd=build,check=True)
    link=shlex.split(Path('/tmp/783-stream-link.txt').read_text());link=link[link.index('&&')+1:]
    link=[a for a in link if a not in ('&&',':') and not a.startswith('-Wl,--dependency-file=')]
    old='external/HighMap/tests/stream_asset/CMakeFiles/test_stream_asset.dir/test_stream_asset.cpp.o'
    i=link.index(old);link[i:i+1]=objects
    link[link.index('-o')+1]=f'/tmp/586-sanitize-{mode}-probe'
    libdir='/tmp/586-stock-lib' if mode=='baseline' else '/tmp/assimp-586-asan/bin'
    link=[str(Path(libdir)/'libassimpd.so') if 'libassimp.so' in a or a.endswith('/libassimp.a') else a for a in link]
    link.insert(1,'-Wl,-rpath,'+libdir)
    link+=['-fsanitize=address,undefined']
    subprocess.run(link,cwd=build,check=True)
