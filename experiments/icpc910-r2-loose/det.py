#!/usr/bin/env python3
# det.py OUT MANIFEST SEEDS name=bin[:K=V,..] ... : work-clock (load independent) runs on core 0
import sys,os,subprocess,json,re
S='/tmp/claude-0/s/497404932109/scratchpad/icpc910'; sys.path.insert(0,S); import run
out,m,seeds=sys.argv[1:4]
for r in run.read_manifest(m):
    for s in seeds.split(','):
        for v in sys.argv[4:]:
            n,rest=v.split('=',1); b,_,e=rest.partition(':'); env=dict(os.environ,MERGED_DETERMINISTIC='1',MERGED_HARD_WALL='100',MERGED_LOG='1')
            if e: env.update(kv.split('=',1) for kv in e.split(','))
            if s!='default': env['MERGED_SEED']=s
            o=f'/tmp/claude-0/s/497404932109/scratchpad/icpc910/r2/loose/det_{os.getpid()}.out'
            p=subprocess.run(['taskset','-c','0',b],stdin=open(r['path']),stdout=open(o,'w'),stderr=subprocess.PIPE,env=env,text=True)
            row=dict(id=r['id'],family=r['family'],n=int(r['n']),seed=s,variant=n,wall_s=0,rc=p.returncode); row.update(run.score(r['path'],o))
            x=re.search('REFINE.*',p.stderr); row['rf']=x.group(0) if x else ''
            open(out,'a').write(json.dumps(row)+'\n')
