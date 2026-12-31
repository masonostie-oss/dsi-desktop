# run.py PROGRAM CARD PICTURES < script
#
# Presses buttons in a build made by build.sh and saves pictures. Each line of
# the script is one step:
#   wait N            let N frames pass         key A+B N     hold buttons for N frames
#   click X Y         point there and press L   dbl X Y       the same, twice
#   tap X Y N         touch the bottom screen   type hello\\n  tap it on the keyboard
#   icon DRIVES       open a desktop icon       shot NAME     save a picture of both screens
#   down / dragto X Y / up                      drag something
import sys,subprocess,os
IC=dict(DRIVES=(233,24),TRASH=(233,172),NOTEBOOK=(23,24),ARCADE=(233,53),SETTINGS=(233,83),TIME=(233,112),CAMERA=(23,53),UTILITIES=(23,83),LISTEN=(23,112),WEB=(23,142))
K={}
for i,c in enumerate('qwertyuiop'):K[c]=(14+25*i,49)
for i,c in enumerate('asdfghjkl'):K[c]=(26+25*i,86)
for i,c in enumerate('zxcvbnm'):K[c]=(52+25*i,123)
K[' ']=(120,160);K['\n']=(220,160);K['\b']=(235,123);SH=(19,123);PG=(25,160)
N={}
for i,c in enumerate('1234567890'):N[c]=(14+25*i,49)
for i,c in enumerate('-/:;()$&@"'):N[c]=(14+25*i,86)
def tap(p,n=2): return ['tap %d %d %d'%(p[0],p[1],n),'wait 2']
def expand(t):
    o=[]
    for l in t.splitlines():
        w=l.split(' ',1); a=w[1] if len(w)>1 else ''
        if w[0]=='dbl': x,y=a.split(); o+=['click %s %s'%(x,y)]*2+['wait 12']
        elif w[0]=='icon': x,y=IC[a]; o+=['click %d %d'%(x,y)]*2+['wait 12']
        elif w[0]=='type':
            for c in a.replace('\\n','\n').replace('\\b','\b'):
                if c in K:o+=tap(K[c])
                elif c.lower() in K:o+=tap(SH)+tap(K[c.lower()])
                elif c in N:o+=tap(PG)+tap(N[c])+tap(PG)
                else: raise SystemExit('no key '+c)
        elif w[0]=='holddel': o+=['tap 235 123 %s'%a,'wait 2']
        else:o.append(l)
    return '\n'.join(o)+'\n'
if __name__=='__main__':
    b=sys.argv[1]; c=sys.argv[2]; out=sys.argv[3]; os.makedirs(out,exist_ok=True)
    e=dict(os.environ,SIM_LOG='1',ASAN_OPTIONS='detect_leaks=0')
    r=subprocess.run([b,c,out],input=expand(sys.stdin.read()),capture_output=True,text=True,env=e)
    print(r.stdout[-3000:],r.stderr[-6000:]); 
    from PIL import Image
    for f in os.listdir(out):
        if f.endswith('.ppm'):
            Image.open(os.path.join(out,f)).save(os.path.join(out,f[:-3]+'png')); os.remove(os.path.join(out,f))
