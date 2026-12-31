# mkcard.py FOLDER   makes a pretend SD card to test with (the folder is replaced)
import os,sys,shutil,struct
c=sys.argv[1]; shutil.rmtree(c,ignore_errors=True)
def w(p,d=b''):
    p=os.path.join(c,p); os.makedirs(os.path.dirname(p),exist_ok=True); open(p,'wb').write(d if isinstance(d,bytes) else d.encode()); os.utime(p,(1798500000,1798500000))
def nds(title):
    b=bytearray(0x1000); b[0:12]=title.encode()[:12].ljust(12,b'\0'); b[12:16]=b'AAAE'; return bytes(b)
w('notes/SHOPPING.txt','Shopping list:\n- milk\n- bread\n- new SD card\n\nIdeas: a robot that\nwaters the plants')
w('notes/TODO.txt','Fix the porch light\nCall about the car\n')
w('notes/VIDEO IDEAS.txt','DSi Desktop showcase\n')
w('photos/dog.jpg',b'x'*90000); w('music/Night Drive.wav',b'RIFF'+b'\0'*4000); w('music/Porch Song.wav',b'RIFF'+b'\0'*4000)
for t in ['Kart Garage','Super Sprout','Block Party','Moon Miner','Dot Runner']: w('roms/nds/%s.nds'%t,nds(t.upper()))
for t in ['Pocket Farm','Star Courier']: w('roms/gba/%s.gba'%t,b'\0'*0x200)
w('_nds/nds-bootstrap-release.nds',nds('BOOT')); w('README.txt','hello'); w('dsi-desktop.nds',nds('DESKTOP'))
w('web.html','<html><title>Old Computer News</title><body><h1>Old Computer News</h1><p>Welcome to a small page made for small screens. <a href="../about.html">About this site</a></p><p>Today: <a href="/mac.html">fixing a 1984 Mac</a>, <a href="#top">back to top</a>.</p></body></html>')
