# compare.py OLD NEW [RUNS] [STEPS]
#
# Presses the same random buttons in two builds made by build.sh. Every picture,
# every file on the card and the log must match, so a tidy-up that changes
# nothing can prove it.
import random,subprocess,sys,os,hashlib,shutil,concurrent.futures as cf
A,B=sys.argv[1:3]; N=int(sys.argv[3]) if len(sys.argv)>3 else 40; LEN=int(sys.argv[4]) if len(sys.argv)>4 else 120
import run
HERE=os.path.dirname(os.path.abspath(__file__))
def script(seed):
    r=random.Random(seed); o=['wait 30']
    if seed%3==0: o.insert(0,'wait 1')
    for i in range(LEN):
        k=r.random()
        if k<.16: o.append('icon '+r.choice(list(run.IC)))
        elif k<.34: o.append('click %d %d'%(r.randrange(256),r.randrange(192)))
        elif k<.46: o.append('dbl %d %d'%(r.randrange(40,230),r.randrange(30,150)))
        elif k<.56: o+=['click %d 5'%r.choice([6,24,48,70,95,127,200,248]),'click %d %d'%(r.randrange(10,140),r.randrange(12,160))]
        elif k<.68: o.append('type '+''.join(r.choice('abcdefghij klmnopqrstuvwxyzABC0123456789\n\b') for _ in range(r.randrange(1,9))).replace('\n','\\n').replace('\b','\\b'))
        elif k<.78: o.append('tap %d %d %d'%(r.randrange(256),r.randrange(192),r.choice([2,3,40])))
        elif k<.88: o.append('key %s %d'%(r.choice(['A','B','Y','SELECT','START','L+R','LEFT','DOWN','A+B','R','LID']),r.choice([2,2,3,35,60])))
        elif k<.94: o+=['move %d %d'%(r.randrange(40,230),r.randrange(30,150)),'down','dragto %d %d'%(r.randrange(256),r.randrange(192)),'up']
        elif k<.97: o+=['move %d %d'%run.IC[r.choice(list(run.IC))],'down','dragto %d %d'%(r.randrange(256),r.randrange(192)),'up','wait 30']
        else: o.append('wait %d'%r.choice([10,60,200]))
        if i%4==3: o.append('shot %04d'%i)
    return run.expand('\n'.join(o))
def go(bin,seed,tag):
    c=f'cards/f{tag}{seed}'; d=f'out/f{tag}{seed}'; shutil.rmtree(d,ignore_errors=True); os.makedirs(d)
    subprocess.run([sys.executable,os.path.join(HERE,'mkcard.py'),c]); 
    if seed%4==1: open(c+'/_nds/dsi-desktop.cfg','w').write('THEME=%d\nWALLPAPER=%d\n'%(seed%4,seed%5))
    if seed%5<2: open(c+'/_nds/dsi-desktop-icons.txt','w').write('1 sd:/roms/nds/Moon Miner.nds\n7 sd:/notes\n14 sd:/notes/TODO.txt\n8 sd:/gone.txt\n35 @WEB\n')
    e=dict(os.environ,SIM_LOG='1'); 
    if seed%7==0: e['SIM_DS']='1'
    p=subprocess.run([bin,c,d],input=script(seed),capture_output=True,text=True,env=e,errors='replace',timeout=300)
    h={}
    for root in (c,d):
        for dp,_,fs in os.walk(root):
            for f in fs: q=os.path.join(dp,f); h[os.path.relpath(q,root)]=hashlib.md5(open(q,'rb').read()).hexdigest() if not os.path.islink(q) else ''
    n=len(os.listdir(d)); shutil.rmtree(c); 
    return h,'\n'.join(l for l in p.stderr.splitlines() if 'runtime error' not in l),p.returncode,n,sorted({l.split('runtime error')[0].split('/')[-1]+l.split('runtime error')[1] for l in p.stderr.splitlines() if 'runtime error' in l})
def one(seed):
    a=go(A,seed,'a'); b=go(B,seed,'b'); same=a[:3]==b[:3]
    if same:
        for t in 'ab': shutil.rmtree(f'out/f{t}{seed}')
    return seed,same,a[2],a[3],a[4],[k for k in set(a[0])|set(b[0]) if a[0].get(k)!=b[0].get(k)][:5],a[1][-200:]
if __name__=='__main__':
    bad=0;shots=0;ub=set();ends={}
    with cf.ThreadPoolExecutor(os.cpu_count()) as ex:
        for s,ok,rc,n,u,df,log in ex.map(one,range(N)):
            shots+=n; ub|=set(u); ends[rc]=ends.get(rc,0)+1
            if not ok: bad+=1; print('DIFF seed',s,df,rc,log[-100:])
    print('runs',N,'different',bad,'pictures compared',shots,'exit codes',ends); print('\n'.join(sorted(ub)[:20])); sys.exit(bad>0)
