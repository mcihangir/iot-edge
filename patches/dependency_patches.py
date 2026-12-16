"""Offline dependency installer and exact export from the reviewed Git workspace."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import subprocess
import tempfile
from datetime import datetime
from zipfile import ZipFile, ZIP_DEFLATED

HERE = Path(__file__).resolve().parent
HAL = 'hal_stm32'
Z = 'zephyr'
BASE = {Z:'41d10b59730', HAL:'c9550199186236d610092f4005f8c9bae2a6bfcf'}
IMPORTS = ['fc5c4f7767c','978a90ef13a','11a85577446','7575a57773ba758dbd2cff6c3d5f1a3e3655fb37']

def require(ok, msg):
    if not ok:
        raise RuntimeError(msg)

def git(repo, *args, env=None, raw=False):
    data = subprocess.check_output(['git','-C',str(repo),*args], env=env)
    return data if raw else data.decode('utf-8','replace').strip()

def sha(p):
    return hashlib.sha256(p.read_bytes()).hexdigest()

def resolve(repo, rev):
    return git(repo,'rev-parse','--verify',rev+'^{commit}')

def replay(repo, base, files):
    with tempfile.TemporaryDirectory() as tmp:
        env = dict(os.environ,GIT_INDEX_FILE=str(Path(tmp)/'index'))
        git(repo,'read-tree',base,env=env)
        for p in files:
            git(repo,'apply','--cached','--whitespace=nowarn',str(p),env=env)
        return git(repo,'write-tree',env=env)

def working(repo):
    require(not git(repo,'ls-files','--others','--exclude-standard'),f'Untracked files in {repo}')
    with tempfile.TemporaryDirectory() as tmp:
        env = dict(os.environ,GIT_INDEX_FILE=str(Path(tmp)/'index'))
        git(repo,'read-tree',git(repo,'write-tree'),env=env)
        git(repo,'add','-u','--',env=env)
        return git(repo,'write-tree',env=env)

def load():
    m=json.loads((HERE/'manifest.json').read_text(encoding='utf-8-sig'))
    require(m['schema']==2 and len(m['patches'])==14,'Bad manifest')
    for n,e in enumerate(m['patches'],1):
        name=e['file']
        require(Path(name).name==name and name.startswith(f'{n:02d}_') and name.endswith('.patch')
                and e['repository']==(HAL if n in (8,12) else Z),'Unexpected patch order')
        require(sha(HERE/name)==e['sha256'],'Checksum mismatch '+name)
    return m

def check_targets(repo, key, tree, m):
    for e in m['targets']:
        if e['repository']==key:
            require(git(repo,'rev-parse',tree+':'+e['path'])==e['blob'],'Source mismatch '+e['path'])

def verify_files(repos, manifest):
    """Compare tracked source content without requiring the original Git history."""
    failures = []
    for entry in manifest['targets']:
        path = repos[entry['repository']] / entry['path']
        if not path.is_file():
            failures.append('Missing ' + str(path))
            continue
        data = path.read_bytes().replace(b'\r\n', b'\n')
        blob = hashlib.sha1(b'blob %d\0' % len(data) + data).hexdigest()
        if blob != entry['blob']:
            failures.append('Different ' + str(path))
    require(not failures, '\n'.join(failures))
    print('PASS', len(manifest['patches']), 'patch checksums and',
          len(manifest['targets']), 'target files (LF normalized)')


def run(root, mode):
    require(not os.environ.get('GIT_INDEX_FILE'),'Unset GIT_INDEX_FILE before use')
    m=load()
    repos={Z:root/'deps/zephyr',HAL:root/'deps/modules/hal/stm32'}
    if mode == 'verify':
        verify_files(repos, m)
        return
    plans=[]
    exact=mode=='export'
    with tempfile.TemporaryDirectory() as td:
        stage=Path(td)
        for key,repo in repos.items():
            require(repo.is_dir() and Path(git(repo,'rev-parse','--show-toplevel')).resolve()==repo.resolve(),str(repo))
            base=resolve(repo,BASE[key])
            require(resolve(repo,m[key+'_base'])==base,'Base mismatch')
            head=resolve(repo,'HEAD')
            current=working(repo)
            branch='telit-usb-host-patched' if key==Z else 'telit-hal-patched'
            if exact and key==Z:
                chain=[base]+[resolve(repo,r) for r in IMPORTS]
                for parent,child in zip(chain,chain[1:]):
                    require(resolve(repo,child+'^')==parent,'Unexpected import ancestry')
                require(head==chain[-1],'Export from original feature/usb-host HEAD')
                m['local_import_commits']=chain[1:]
            if exact and key==HAL:
                require(head==base,'Unexpected HAL export HEAD')
            files=[]
            for i,e in enumerate(m['patches'],1):
                if e['repository']!=key:
                    continue
                path=stage/e['file']
                if exact and 3<=i<=5:
                    path.write_bytes(git(repo,'diff','--full-index','--binary','--no-ext-diff',
                                         '--no-textconv',chain[i-2],chain[i-1],'--',raw=True))
                    e['sha256']=sha(path)
                else:
                    path.write_bytes((HERE/e['file']).read_bytes())
                require(sha(path)==e['sha256'],'Staged patch changed')
                files.append(path)
            target=replay(repo,base,files)
            check_targets(repo,key,target,m)
            if exact:
                require(target==current,'Working tree differs from replay in '+key)
                m[key+'_base']=base
                m[key+'_target_tree']=target
            elif key+'_target_tree' in m:
                require(m[key+'_target_tree']==target,'Unexpected target tree')
            if current==target:
                print(key,'already matches',target)
                continue
            require(head==base and not git(repo,'status','--porcelain'),'Need clean base in '+key)
            active=git(repo,'branch','--show-current')
            require(active==branch or not git(repo,'branch','--list',branch),'Branch exists '+branch)
            plans.append((repo,branch,active,files,target,base))
            print(key,'preflight passed',target)
        if exact:
            m['provenance']='03-05 exported from original Git objects. Both target trees matched the original workspace.'
            (stage/'manifest.json').write_text(json.dumps(m,indent=2)+'\n',encoding='utf-8')
            for name in ['README.md','HANDOFF.md','apply_patches.ps1','export_patches.ps1','dependency_patches.py','patch_helpers.ps1','.gitattributes']:
                (stage/name).write_bytes((HERE/name).read_bytes())
            out=Path.home()/'Downloads'
            out.mkdir(exist_ok=True)
            dest=out/datetime.now().strftime('patches-verified-%Y%m%d-%H%M%S-%f.zip')
            with ZipFile(dest,'x',ZIP_DEFLATED) as archive:
                for p in sorted(stage.iterdir()):
                    archive.write(p,'patches/'+p.name)
            print(dest)
        elif mode=='apply':
            for repo,branch,active,files,target,base in plans:
                require(resolve(repo,'HEAD')==base and not git(repo,'status','--porcelain'),'Workspace changed')
                if active!=branch:
                    git(repo,'switch','-c',branch)
                for p in files:
                    git(repo,'apply','--index','--whitespace=nowarn',str(p))
                require(git(repo,'write-tree')==working(repo)==target,'Post-apply mismatch')
                print(repo,'changes staged')
        else:
            print('Check only. No branch or tracked file changed.')

if __name__=='__main__':
    parser=argparse.ArgumentParser()
    parser.add_argument('mode',choices=['verify','check','apply','export'])
    parser.add_argument('root',type=Path)
    opts=parser.parse_args()
    run(opts.root.resolve(),opts.mode)
