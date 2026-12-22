# B = cheapest cost seen by either build in a 4 s cost-only probe (seeds 1,2) x (1 + slack)
import subprocess,sys,os,re
A='../../bin/base_3e2f4bb'; C='./csa5'
for f in sys.argv[1:]:
    b=os.path.basename(f)[:-3]; t=open(f).read(); h,rest=t.split('\n',1); n,l0,B=h.split(); B=int(B); best=None; rec=[]
    for exe in (A,C):
        for s in ('1','2'):
            e=dict(os.environ,FB_COSTMIN='1',MERGED_SEED=s)
            r=subprocess.run(['taskset','-c','0',exe],stdin=open(f),capture_output=True,text=True,env=e).stderr
            x=float(re.search(r'COSTMIN excess=([-0-9.]+)',r).group(1)); c=B*(1+x/100); rec.append(round(c/B,5)); best=c if best is None else min(best,c)
    print(b,'cost/B base',rec[:2],'new',rec[2:],flush=True)
    for sl in (0.5,2,4): open(f'slack/{b}_sl{sl}.in','w').write(f'{n} {l0} {int(best*(1+sl/100))+1}\n'+rest)
