# Filme les trésors sur l'écran de Vulc (USB, commandes « say », « emo », « film »).
import sys,time
from film import film,port
from PIL import ImageDraw
def city(im):                      # la ville de la météo ne doit pas se retrouver dans l'appli
    ImageDraw.Draw(im).rectangle((40,194,193,216),fill=(0,0,0)); return im
C={ 0:(4,['say 0']), 5:(4,['say 5']), 6:(7,['say 6']), 1:(5,['say 1']), 4:(2.5,['say 4'],city), 3:(3,['say 3']),
 7:(4,['say 7']), 8:(6,['say 8']), 9:(7,['say 9']), 10:(5,['say 10']), 11:(4.5,['say 11']), 12:(6.8,['say 12']),
 13:(6,['say 13']), 14:(5.8,['say 14']), 15:(7.4,['say 15']), 16:(9,['say 16']),
 20:(5,['emo 1@.6','emo 6@2']), 21:(3.5,['emo 5@.6']), 22:(4,['say 0','emo 1@2']), 23:(3.5,['emo 2@.8']), 
 25:(2.4,['sick']), 26:(6,['say 9','treat@1.6']), 28:(2.6,['boop@.5']),
 29:(4.8,['scene 5']), 40:(2.8,['scene 6']) }
rot=int(sys.argv[1]); want=[int(a) for a in sys.argv[2:]] or list(C)
s=port(); s.write(b'say 0\n'); time.sleep(11.5)   # écran allumé, anneau d'écoute éteint
for i in want:
    c=C[i]; film(s,str(i),rot,c[0],c[1],c[2] if len(c)>2 else None)
    if i==12: s.write(b'say 0\n'); time.sleep(11)   # « dodo » éteint l'écran
    s.write(b'emo 0\n'); time.sleep(3.4)
