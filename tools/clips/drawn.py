# Dessine les vignettes de clips.cpp : python drawn.py <commande du compilateur c++>
import subprocess,sys,os
from PIL import Image
from film import save
os.makedirs('clips',exist_ok=True)
subprocess.check_call(sys.argv[1:]+['-O1','-I.','-I../../src','clips.cpp','-o','clips/c.exe'])
for name,ms in dict(photos=4500,music=4524,evening=6000,early=4200,week=4600,rain=5600,wake=4900).items():
    subprocess.check_call([os.path.abspath('clips/c.exe'),name,str(ms),'clips/o.raw'])
    d=open('clips/o.raw','rb').read();N=466*466*2;fr=[]
    for i in range(len(d)//N):
        im=Image.new('RGB',(466,466));im.putdata([((v>>8)&0xF8,(v>>3)&0xFC,(v<<3)&0xF8) for v in memoryview(d[i*N:i*N+N]).cast('H')])
        fr.append((i*80,im.resize((233,233),Image.LANCZOS)))
    save(name,fr)
