import json,re,statistics as st,random,collections
act={}
for l in open('r2/tight/act.txt'):
    m=re.match(r'(\S+) CWACT share=(\S+) late=(\S+) max=(\S+)',l); act[m[1]]=(float(m[2]),float(m[3]),float(m[4]))
def load(f):
    d=collections.defaultdict(dict)
    for l in open(f): r=json.loads(l); d[(r['id'],r['seed'])][r['variant']]=r
    return d
def deltas(d,noinv=False):
    o=collections.defaultdict(list)
    for (i,s),v in d.items():
        if len(v)==2 and not(noinv and not all(r['valid'] for r in v.values())): o[i].append(v['cw']['points']-v['int']['points'])
    return {i:st.mean(x) for i,x in o.items()}
def ci(x):
    r=random.Random(1); b=sorted(st.mean(r.choices(x,k=len(x))) for _ in range(5000)); return f'n={len(x)} mean={st.mean(x):+.4f} [{b[125]:+.4f},{b[4874]:+.4f}] W/L {sum(a>1e-9 for a in x)}/{sum(a<-1e-9 for a in x)}'
D=deltas(load('r2/tight/i_rep.jsonl'))
print('rep all',ci(list(D.values())))
for n,c in [('share>=0.10',lambda a:a[0]>=.10),('0.01<=share<0.10',lambda a:.01<=a[0]<.10),('share<0.01',lambda a:a[0]<.01)]:
    k=[i for i in D if c(act[i])]
    if k: print(n,ci([D[i] for i in k]))
for i in sorted(D,key=lambda i:-act[i][0]): print(f'{i:32s} share={act[i][0]:.3f} max={act[i][2]:6.2f} d={D[i]:+.4f}')
B=load('r2/tight/i_bind.jsonl')
used=set(l.split('\t')[0] for f in('m16','m8') for l in open(f'r2/tight/{f}.tsv'))
for noinv in(False,True):
    D=deltas(B,noinv); print('bind noinv' if noinv else 'bind all',ci(list(D.values())))
    print('  used in m16 development',ci([D[i] for i in D if i in used])); print('  never used before',ci([D[i] for i in D if i not in used]))
    print('  stmt_cost only',ci([D[i] for i in D if 'stmt_cost' in i]),' other',ci([D[i] for i in D if 'stmt_cost' not in i]))
for k,v in B.items():
    if 'unlockhard' in k[0] or 'tester_rand' in k[0]: print(k,{n:(r['valid'],r['points']) for n,r in v.items()})
