"""Refresh one release after verifying both sets of archives. Never replace a release or tag."""
import hashlib, json, os, shutil, subprocess, time
from pathlib import Path

def require(ok, why):
    if not ok: raise RuntimeError(why)

def request(path, method='GET', **changes):
    cmd = ['gh','api','repos/'+cfg['repo']+path,'--method',method]
    data = None
    if changes:
        cmd += ['--input','-']
        data = json.dumps(changes).encode()
    response = subprocess.check_output(cmd,input=data)
    return json.loads(response) if response else None

def upload(path):
    subprocess.run(['gh','release','upload',cfg['tag'],str(path),'--repo',cfg['repo']],check=True)

def identity():
    repo = request('')
    require(repo['id']==cfg['id'] and repo['full_name']==cfg['repo'] and
            repo['visibility']=='public' and not repo['private'], 'Wrong repository')
    ref = request('/git/ref/tags/'+cfg['tag'])['object']
    require(ref['type']=='tag' and ref['sha']==cfg['tag_id'],'Tag moved')
    obj = request('/git/tags/'+cfg['tag_id'])['object']
    require(obj['type']=='commit' and obj['sha']==cfg['commit'],'Wrong tag commit')
    require(request('/releases/tags/'+cfg['tag'])['id']==cfg['release'],'Release changed')

def latest():
    data = request('/releases/latest')
    require(data['id']==cfg['release'] and data['tag_name']==cfg['tag'] and
            data['name']==cfg['title'] and not data['draft'] and
            not data['prerelease'] and not data.get('immutable'),'Wrong latest release')
    return data

def verify(assets,body):
    for i in range(7):
        data = latest()
        actual = {a['name']:[a['id'],a.get('digest')] for a in data['assets'] if a['state']=='uploaded'}
        if actual == assets and len(data['assets'])==len(assets) and data['body']==body: return
        time.sleep(2)
    raise RuntimeError('Release assets or notes differ from expected state')

def rename(asset,name):
    changed = request('/releases/assets/'+str(asset[0]),'PATCH',name=name)
    require(changed['id']==asset[0] and changed['name']==name and changed['digest']==asset[1],
            'Asset rename failed')

def swap():
    identity()
    before, incoming, final = cfg['before'], {}, dict(cfg['before'])
    verify(before,cfg['old_notes'])
    endpoint = '/releases/'+str(cfg['release'])
    prefix = str(os.environ['GITHUB_RUN_ID']) + '-'
    prev, temp = 'previous-'+prefix, 'pending-'+prefix
    for name,digest in cfg['changes'].items():
        path = Path(name)
        require(name in before and path.name==name and path.is_file() and not path.is_symlink(),name)
        with path.open('rb') as stream:
            require('sha256:'+hashlib.file_digest(stream,'sha256').hexdigest()==digest,name)
        shutil.copyfile(path,temp+name)
    for name,digest in cfg['changes'].items():
        upload(temp+name)
        for i in range(10):
            asset = next((a for a in latest()['assets'] if a['name']==temp+name),None)
            if asset and asset.get('digest') and asset['state']=='uploaded': break
            time.sleep(2)
        require(asset and asset['state']=='uploaded' and asset['digest']==digest, name)
        incoming[temp+name] = final[name] = [asset['id'],digest]
    identity()
    verify({**before,**incoming},cfg['old_notes'])
    backups = {prev+name:before[name] for name in cfg['changes']}
    try:
        for name in cfg['changes']:
            rename(before[name],prev+name)
            rename(final[name],name)
        verify({**final,**backups},cfg['old_notes'])
        request(endpoint,'PATCH',body=cfg['notes'])
        verify({**final,**backups},cfg['notes'])
        identity()
    except Exception:
        # Restore by original asset IDs even if a request succeeded but its response was lost.
        data = latest()
        current = {a['id']:a['name'] for a in data['assets']}
        for name in reversed(cfg['changes']):
            if current.get(final[name][0])==name: rename(final[name],temp+name)
            if current.get(before[name][0])==prev+name: rename(before[name],name)
        if data['body']==cfg['notes']: request(endpoint,'PATCH',body=cfg['old_notes'])
        raise
    for name,asset in backups.items():
        old = request('/releases/assets/'+str(asset[0]))
        require(old['id']==asset[0] and old['name']==name and old['digest']==asset[1],name)
        request('/releases/assets/'+str(asset[0]),'DELETE')
    verify(final,cfg['notes'])
    print('Verified release',cfg['release'],cfg['commit'],final)

if __name__=='__main__':
    cfg = json.loads(Path('release.json').read_text())
    require(os.environ['GITHUB_REPOSITORY']==cfg['repo'] and
            os.environ['GITHUB_REF']=='refs/heads/'+cfg['branch'] and
            subprocess.check_output(['git','rev-parse','HEAD'],text=True).strip()==os.environ['GITHUB_SHA'],
            'Unexpected checkout')
    swap()
