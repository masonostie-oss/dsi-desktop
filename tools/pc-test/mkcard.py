# mkcard.py FOLDER   makes a pretend SD card to test with (the folder is replaced)
import os,sys,shutil,struct
c=sys.argv[1]; shutil.rmtree(c,ignore_errors=True)
def w(p,d=b''):
    p=os.path.join(c,p); os.makedirs(os.path.dirname(p),exist_ok=True); open(p,'wb').write(d if isinstance(d,bytes) else d.encode()); os.utime(p,(1798500000,1798500000))
def nds(title,art=None):
    b=bytearray(0x1000); b[0:12]=title.encode()[:12].ljust(12,b'\0'); b[12:16]=b'AAAE'
    if art:                        # a banner with a made-up picture: rings in two colours
        c1,c2=art; b[0x68:0x6C]=struct.pack('<I',0x400); o=0x400
        for y in range(32):
            for x in range(32):
                d=((x-15.5)**2+(y-15.5)**2)**.5; v=0 if d>15.8 else 1 if d>13.5 else 2 if d>8 else 3
                i=o+0x20+((y//8)*4+x//8)*32+(y%8)*4+(x%8)//2; b[i]|=v<<(4*(x&1))
        for k,c in enumerate([(31,0,31),(3,3,4),c1,c2]): b[o+0x220+k*2:o+0x222+k*2]=struct.pack('<H',c[0]|c[1]<<5|c[2]<<10)
        t=title.encode('utf-16le'); b[o+0x340:o+0x340+len(t)]=t
    return bytes(b)
w('notes/SHOPPING.txt','Shopping list:\n- milk\n- bread\n- new SD card\n\nIdeas: a robot that\nwaters the plants')
w('notes/TODO.txt','Fix the porch light\nCall about the car\n')
w('notes/VIDEO IDEAS.txt','DSi Desktop showcase\n')
w('photos/dog.jpg',b'x'*90000); w('music/Night Drive.wav',b'RIFF'+b'\0'*4000); w('music/Porch Song.wav',b'RIFF'+b'\0'*4000)
for t,a in [('Kart Garage',((30,6,6),(31,28,8))),('Super Sprout',((6,22,8),(28,31,20))),('Block Party',((8,12,28),(31,18,4))),('Moon Miner',((12,12,20),(30,29,22))),('Dot Runner',None)]: w('roms/nds/%s.nds'%t,nds(t.upper(),a))
for t in ['Pocket Farm','Star Courier']: w('roms/gba/%s.gba'%t,b'\0'*0x200)
w('_nds/nds-bootstrap-release.nds',nds('BOOT')); w('README.txt','hello'); w('dsi-desktop.nds',nds('DESKTOP'))
w('web.html','<html><title>Old Computer News</title><body><h1>Old Computer News</h1><p>Welcome to a small page made for small screens. <a href="../about.html">About this site</a></p><p>Today: <a href="/mac.html">fixing a 1984 Mac</a>, <a href="#top">back to top</a>.</p></body></html>')
