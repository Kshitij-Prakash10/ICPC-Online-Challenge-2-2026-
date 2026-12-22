import json,random,statistics as st,collections
def load(fs,b):
    d=collections.defaultdict(dict)
    for f in fs:
        for l in open(f'r2/tight/{f}.jsonl'):
            r=json.loads(l)
            if r['variant'] in('int',b): d[(r['id'],r['seed'])][r['variant']]=r
    o=collections.defaultdict(list)
    for (i,s),v in d.items():
        if len(v)==2: o[i].append(v[b]['points']-v['int']['points'])
    return {i:(st.mean(x),len(x)) for i,x in o.items()}
def ci(x):
    r=random.Random(1); b=sorted(st.mean(r.choices(x,k=len(x))) for _ in range(5000)); return f'n={len(x)} {st.mean(x):+.4f} [{b[125]:+.4f},{b[4874]:+.4f}] W/L {sum(a>1e-9 for a in x)}/{sum(a<-1e-9 for a in x)}'
FE={'tester_rand_n200_s1_ut','unlockhard_n200_s2_ut'}
def show(n,D,f=lambda i:True): x=[v[0] for i,v in D.items() if f(i) and i not in FE]; print(f'{n:34s}',ci(x) if x else '-')
for b,fs in(('cw',['i_bind','i_g']),('g3',['i_g'])):
    D=load(fs,b); show(b+' bind (excl 2 front-end)',D); show('   stmt_cost',D,lambda i:'stmt_cost' in i); show('   other',D,lambda i:'stmt_cost' not in i)
for b,fs in(('cw',['i_rep']),('cw',['i_part']),('g3',['i_partg'])):
    D=load(fs,b); show(b+' '+fs[0],D)
    late={'C_unif_tight_n300_s9822','C_unif_tight_n500_s9823','L_log_tight_n200_s9834','L_log_tight_n500_s9835','stress_zeroout_n300_s9836','stress_skew_n400_s9838'}
    show('   rep, active after 0.3',D,lambda i:i in late); show('   rep, not active after 0.3',D,lambda i:i not in late and '_it' not in i and '_sl0' not in i); show('   zeroout+skew',D,lambda i:'zeroout' in i or 'skew' in i)
    for i,v in sorted(D.items()):
        if i in late or 'zeroout' in i or 'skew' in i: print('      ',i,f'{v[0]:+.4f} k={v[1]}')
