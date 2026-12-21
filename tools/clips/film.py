# film.py nom rot sec cmd[@delai] ... : filme l'écran -> clips/nom.webp + clips/nom.png (planche)
import time,sys,struct,array
from PIL import Image,ImageDraw
H=233
def film(s,name,rot,sec,cmds,mask=None,pre=0,warm=()):
    for c in warm: s.write((c+'\n').encode()); time.sleep(.4)
    time.sleep(.3); s.reset_input_buffer()
    s.write(f'film {int(sec*1000)}\n'.encode()); t0=time.time(); q=[(float(c.split('@')[1]) if '@' in c else 0,c.split('@')[0]) for c in cmds]
    b=b''
    while time.time()-t0<sec+4 and b'\nFILMEND' not in b[-400:]:
        while q and time.time()-t0>=q[0][0]: s.write((q.pop(0)[1]+'\n').encode())
        b+=s.read(65536)
    fr=[];i=0
    while True:
        i=b.find(b'\nFILM',i)
        if i<0 or b[i:i+8]==b'\nFILMEND': break
        t,n=struct.unpack('<II',b[i+5:i+13]); d=b[i+13:i+13+n]; px=[]
        for k in range(0,n-2,3):
            v=d[k+1]|d[k+2]<<8; px+= [((v>>8)&0xF8,(v>>3)&0xFC,(v<<3)&0xF8)]*d[k]
        i+=13+n
        if len(px)!=H*H: print('mauvais',t,len(px)); continue
        im=Image.new('RGB',(H,H)); im.putdata(px); fr.append((t,im.rotate(rot)))
    fr=[(t-pre*1000,f) for t,f in fr if t>=pre*1000]
    save(name,fr,mask); return fr
def save(name,fr,mask=None):
    out=[]
    for t,f in fr:
        if mask: f=mask(f)
        out.append(f)
    durs=[max(20,int(fr[i+1][0]-fr[i][0])) for i in range(len(fr)-1)]+[400]
    out[0].save(f'clips/{name}.webp',save_all=True,append_images=out[1:],duration=durs,loop=0,quality=70,method=4)
    pick=[out[int(i*(len(out)-1)/7)] for i in range(8)]
    sh=Image.new('RGB',(8*160,160))
    for i,f in enumerate(pick): sh.paste(f.resize((156,156)),(i*160,0))
    sh.save(f'clips/{name}.png')
    import os; print(name,len(out),'images',round(sum(durs)/1000,1),'s',os.path.getsize(f'clips/{name}.webp')//1024,'Ko')
def port():
    import serial
    s=serial.Serial();s.port='COM7';s.baudrate=115200;s.timeout=.05;s.dtr=False;s.rts=False;s.open();s.set_buffer_size(1<<20);return s
