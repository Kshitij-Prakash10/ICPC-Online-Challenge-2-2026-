import numpy as np
from scipy.optimize import nnls
names="BUILD FB_EVAL FB_EDF SLACK GREEDY_SLOT CLOSURE LOAD SWEEP_CALL SWEEP_STEP DP_STATES SLOT_PICK AN_EVAL AN_EDF LOOKAHEAD MOVE_SCAN MOVE_APPLY PROPOSE PARSE DP_LIVE LEGAL EXP".split()
K=len(names)
floor={"BUILD":1000,"FB_EVAL":1000,"FB_EDF":1500,"SLACK":300,"GREEDY_SLOT":300,"LOAD":1000,"SWEEP_STEP":300,"DP_STATES":30,"AN_EVAL":1000,"AN_EDF":1500,"MOVE_APPLY":500,"EXP":2000}
F=np.array([floor.get(n,0) for n in names],float)*1e-12
calib=set(l.strip().split("/")[-1][:-3] for l in open("calib_instances.txt"))
def load(fn,keep=None):
    T=[];X=[];N=[];tags=[]
    for l in open(fn):
        p=l.split()
        if keep and not keep(p): continue
        n=int(p[4].split("=")[1]); c=np.array([float(v) for v in p[5:]])
        T.append(float(p[3].split("=")[1])); X.append(c); N.append(n); tags.append(p[0]+"@"+p[1])
    return np.array(T),np.array(X),np.array(N),tags
T,X,N,tags=load("dump_fit3.txt",lambda p:p[0] in calib)
Xf=np.hstack([X,X*(N[:,None]/500.0)])
resid=T-X@F
w,_=nnls(Xf/T[:,None],resid/T)
A=F+w[:K]; Bv=w[K:]
def ratios(fn,keep=None,sc=1.0):
    T2,X2,N2,t2=load(fn,keep)
    pred=(X2@A+(X2*(N2[:,None]/500.0))@Bv)*sc
    return pred/T2,t2
r1,_=ratios("dump_fit3.txt"); r2,_=ratios("dump_val3.txt")
mn=min(r1.min(),r2.min()); sc=0.97/mn
print("scale",sc)
for fn in ["dump_fit3.txt","dump_val3.txt"]:
    r,t=ratios(fn,None,sc); print(fn,"min %.3f p5 %.3f med %.3f p95 %.3f max %.3f"%(r.min(),np.percentile(r,5),np.median(r),np.percentile(r,95),r.max()),t[int(r.argmax())])
Ai=[int(round(x*1e12*sc)) for x in A]; Bi=[int(round(x*1e12*sc)) for x in Bv]
print("A",",".join(map(str,Ai))); print("B",",".join(map(str,Bi)))
