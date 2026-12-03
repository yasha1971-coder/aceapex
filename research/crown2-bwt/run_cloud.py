#!/usr/bin/env python3
"""ace-core controller: one task-owned C4 SPOT attempt, preserve, then delete."""
import argparse
import datetime as dt
import hashlib
import json
import os
from pathlib import Path
import re
import subprocess
import tarfile
import time
import uuid
import cloud

INPUTS={
 'd2_text_en':(8388608,'046f85db05c0edd1febd35efc2da541dfe2df301463c0e2b157953228e733b86'),
 'd2_text_src':(8388608,'b736b80247d5ff42850ab4f739743577eec3a132355ec7fccaac801aa7fe875a'),
 'd2_x86':(8388608,'0524f1ff5dff38664a8d49ee34fb3be6062ef96b5c865ac197a9573c188b83fe'),
 'd2_table_sdf':(4194304,'95f2fed1bbb4cc09e1d15d64273696c34196c48780d7045fabb27cde0b44f1e2'),
 'd2_table_db':(4194304,'555aff149ccec419bdfd5479f86f49cab853a59349be33d776e3fd25f16c6de1'),
 'd2_image':(4194304,'45375150a801b0562e1ee934f71c16e70374b990ec3a0c526a9aff626f92d49b'),
 'd2_xml':(4194304,'45b8a5ad4442c4ad5fd70f38fafcf27bf9ba31e5be6f75fdfbe68afd347b2d46')}


def sha(path):
    h=hashlib.sha256()
    with Path(path).open('rb') as f:
        for b in iter(lambda:f.read(4*1024*1024),b''):h.update(b)
    return h.hexdigest()


def main():
    p=argparse.ArgumentParser();p.add_argument('--source-sha',required=True)
    p.add_argument('--stage',choices=('h21','h22','h22b','h22c','h23-s0','h23','h24'),default='h21')
    p.add_argument('--calibration-commit',help='required preregistration ancestor for every non-H21 stage');args=p.parse_args()
    assert re.fullmatch('[0-9a-f]{40}',args.source_sha)
    assert os.uname().nodename=='ace-core'
    os.sched_setaffinity(0,{15});os.nice(15)
    here=Path(__file__).resolve().parent;repo=here.parent.parent
    def git(*a):return subprocess.check_output(['git','-C',str(repo),*a]).decode().strip()
    assert git('rev-parse','HEAD')==args.source_sha and not git('status','--porcelain')
    if args.stage!='h21':
        assert args.calibration_commit and re.fullmatch('[0-9a-f]{40}',args.calibration_commit),'non-H21 stage requires full calibration commit'
        subprocess.run(['git','-C',str(repo),'merge-base','--is-ancestor',args.calibration_commit,args.source_sha],check=True)
    configured_blocks=os.environ.get('CROWN2_DEV2_BLOCKS')
    assert configured_blocks,'CROWN2_DEV2_BLOCKS must name the absolute frozen DEV-2 blocks directory'
    source_dir=Path(configured_blocks)
    assert source_dir.is_absolute() and source_dir.is_dir() and source_dir.resolve()==source_dir, \
        'CROWN2_DEV2_BLOCKS must be an existing canonical absolute directory'
    reference_silesia=None
    if args.stage=='h23-s0':
        configured_reference=os.environ.get('CROWN2_SILESIA')
        assert configured_reference,'reference-only S0 requires CROWN2_SILESIA'
        reference_silesia=Path(configured_reference)
        assert reference_silesia.is_absolute() and reference_silesia.is_file() and not reference_silesia.is_symlink()
        assert reference_silesia.resolve()==reference_silesia and reference_silesia.stat().st_size==211947520
        assert sha(reference_silesia)=='a667bac80089b3d04d5496772149e632f0758974b0579d743cd8d6e5e0d63eb2'
    token=uuid.uuid4().hex[:20];stamp=dt.datetime.now(dt.timezone.utc).strftime('%m%d%H%M%S')
    name='crown2-bwt-'+args.stage+'-'+token[:8]+'-'+stamp
    work=here/'_local'/name
    assert not work.exists() and work.resolve()==work,'cloud work path must be fresh and canonical'
    assert not work.is_relative_to(source_dir) and not source_dir.is_relative_to(work), \
        'cloud work must not overlap the frozen DEV-2 blocks directory'
    if os.environ.get('CROWN2_DEV2_ROOT'):
        dev2_root=Path(os.environ['CROWN2_DEV2_ROOT'])
        assert dev2_root.is_absolute() and dev2_root.resolve()==dev2_root and source_dir.is_relative_to(dev2_root), \
            'CROWN2_DEV2_ROOT must canonically contain CROWN2_DEV2_BLOCKS'
        assert not work.is_relative_to(dev2_root) and not dev2_root.is_relative_to(work), \
            'cloud work must not overlap the protected DEV-2 root'
    work.mkdir(parents=True,exist_ok=False)
    control=cloud.Controller(name,token,work/'cloud.jsonl')
    identity={'name':name,'token':token,'source_sha':args.source_sha}
    if args.stage!='h21':identity.update(stage=args.stage,calibration_commit=args.calibration_commit)
    (work/'identity.json').write_text(json.dumps(identity,indent=2)+'\n')
    source_archive=work/'source.tar'
    with source_archive.open('wb') as f:subprocess.run(['git','-C',str(repo),'archive',args.source_sha,'research/crown2-bwt'],stdout=f,check=True)
    inputs={'source_sha':args.source_sha,'source_archive_sha256':sha(source_archive),'inputs':{}}
    if args.stage!='h21':inputs['calibration_commit']=args.calibration_commit
    if args.stage in ('h22b','h22c','h23-s0','h23','h24'):inputs['stage']=args.stage
    with tarfile.open(work/'inputs.tar','w') as tar:
        for piece,(size,digest) in INPUTS.items():
            f=source_dir/piece;assert f.is_file() and not f.is_symlink()
            assert f.stat().st_size==size and sha(f)==digest,piece
            inputs['inputs'][piece]={'bytes':size,'sha256':digest};tar.add(f,arcname=piece,recursive=False)
        if reference_silesia is not None:
            inputs['inputs']['reference_silesia']={'bytes':211947520,'sha256':sha(reference_silesia)}
            tar.add(reference_silesia,arcname='reference_silesia',recursive=False)
    (work/'input-manifest.json').write_text(json.dumps(inputs,sort_keys=True,indent=2)+'\n')
    key=work/'ssh-key'
    subprocess.run(['ssh-keygen','-q','-t','ed25519','-N','','-C',name,'-f',str(key)],check=True)
    ssh_metadata=work/'ssh-public-metadata'
    ssh_metadata.write_text('ubuntu:'+Path(str(key)+'.pub').read_text())
    prefix=['sudo','-n','env','CLOUDSDK_CONFIG='+cloud.CONFIG,'CLOUDSDK_CORE_DISABLE_PROMPTS=1','CLOUDSDK_PAGER=',cloud.GCLOUD]
    common=['--project='+cloud.PROJECT,'--zone='+cloud.ZONE,'--quiet','--ssh-key-file='+str(key)]
    counter=0
    def sdk(kind,extra,required=True,timeout=300):
        nonlocal counter
        counter+=1;label='%03d-%s'%(counter,kind)
        argv=prefix+['compute',kind]+extra+common
        r=subprocess.run(argv,capture_output=True,timeout=timeout)
        # CLI/remote output stays in this own private attempt, never credentials
        # in the publication. Primary probe logs are inside artifacts.tar.gz.
        (work/(label+'.stdout')).write_bytes(r.stdout)
        (work/(label+'.stderr')).write_bytes(r.stderr)
        control.emit('transfer_or_job',label=label,returncode=r.returncode,
                     stdout_sha256=hashlib.sha256(r.stdout).hexdigest(),
                     stderr_sha256=hashlib.sha256(r.stderr).hexdigest())
        if required and r.returncode:raise RuntimeError(label+' failed')
        return r
    def ssh(command,required=True,timeout=300):
        return sdk('ssh',['ubuntu@'+name,'--ssh-flag=-oUserKnownHostsFile='+str(work/'known_hosts'),
                          '--ssh-flag=-oStrictHostKeyChecking=accept-new','--ssh-flag=-oConnectTimeout=10',
                          '--ssh-flag=-oConnectionAttempts=1','--command='+command],required,timeout)
    def scp(src,dst,required=True):
        return sdk('scp',[str(src),str(dst),'--scp-flag=-oUserKnownHostsFile='+str(work/'known_hosts'),
                          '--scp-flag=-oStrictHostKeyChecking=accept-new','--scp-flag=-oConnectTimeout=10',
                          '--scp-flag=-oConnectionAttempts=1'],required)
    created=False;job_status=None;fetched=False
    try:
        if args.stage!='h21':
            control.emit(args.stage+'_registration_verified',source_sha=args.source_sha,
                         calibration_commit=args.calibration_commit,
                         input_manifest_sha256=sha(work/'input-manifest.json'))
        control.create(here/'cloud_startup.sh',args.source_sha,ssh_metadata);created=True
        ready=False
        for attempt in range(40):
            r=ssh('test -f /var/lib/crown2-startup.ready',required=False)
            if r.returncode==0:ready=True;break
            failed=ssh('test -f /var/lib/crown2-startup.failed',required=False)
            if failed.returncode==0:raise RuntimeError('cloud startup failed')
            control.emit('waiting_for_startup',poll=attempt);time.sleep(15)
        if not ready:raise RuntimeError('cloud startup admission timeout')
        for f in [source_archive,work/'inputs.tar',work/'input-manifest.json']:
            scp(f,'ubuntu@'+name+':/work/crown2/'+f.name)
        ssh('mkdir -p /work/crown2/source /work/crown2/inputs && tar -xf /work/crown2/source.tar -C /work/crown2/source && tar -xf /work/crown2/inputs.tar -C /work/crown2/inputs')
        job={'h21':'cloud_job.py','h22':'cloud_entropy_job.py','h22b':'cloud_entropy_v2_job.py',
             'h22c':'cloud_entropy_v3_job.py','h23-s0':'cloud_h23_s0_job.py',
             'h23':'cloud_h23_job.py','h24':'cloud_h24_job.py'}[args.stage]
        result=ssh('python3 /work/crown2/source/research/crown2-bwt/'+job+' --source-sha '+args.source_sha,required=False,timeout=3600)
        job_status=result.returncode
        scp('ubuntu@'+name+':/work/crown2/artifacts.tar.gz',work/'artifacts.tar.gz')
        fetched=True
        control.emit('artifacts_retained_before_delete',path=str(work/'artifacts.tar.gz'),sha256=sha(work/'artifacts.tar.gz'),bytes=(work/'artifacts.tar.gz').stat().st_size,job_returncode=job_status)
        if job_status:raise RuntimeError('cloud method/build failed; evidence retained; stop for diagnosis')
    finally:
        if created:
            # Retain startup evidence even if compilation or method failed.
            try:
                ssh('sudo cat /var/log/crown2-startup.log',required=False)
            except Exception as error:
                control.emit('startup_log_unavailable',error_type=type(error).__name__)
            finally:
                control.delete()
    assert fetched and job_status==0
    print(json.dumps({'event':'cloud_attempt_complete','work':str(work),'artifact_sha256':sha(work/'artifacts.tar.gz'),'status':'PASS'}),flush=True)


if __name__=='__main__':main()
