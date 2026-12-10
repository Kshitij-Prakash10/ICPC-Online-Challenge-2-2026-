import sys,subprocess,time,resource,os,csv,glob
# usage: bench.py BIN SCORER OUTCSV LABEL inst...
binp,scorer,outcsv,label=sys.argv[1:5]; insts=sys.argv[5:]
new=not os.path.exists(outcsv)
with open(outcsv,'a') as fh:
    w=csv.writer(fh)
    if new: w.writerow(['inst','solver','valid','points','wall','maxrss_mb'])
    for f in insts:
        out=f+'.'+label+'.out'
        r0=resource.getrusage(resource.RUSAGE_CHILDREN).ru_maxrss
        t=time.time()
        with open(f) as i, open(out,'w') as o: subprocess.run([binp],stdin=i,stdout=o,stderr=subprocess.DEVNULL)
        wall=time.time()-t
        rss=resource.getrusage(resource.RUSAGE_CHILDREN).ru_maxrss/1024
        s=subprocess.run([scorer,f,out],capture_output=True,text=True).stdout
        v=int('valid: yes' in s); p=[l.split()[1] for l in s.splitlines() if l.startswith('points')][0]
        w.writerow([os.path.basename(f).replace('.in',''),label,v,p,'%.3f'%wall,'%.1f'%rss]); fh.flush()
