# Vignettes des trésors (#50)

L'appli montre une petite animation pour chaque trésor trouvé (`app/assets/clips/<id>.webp`).

- `dog.py 90 [ids]` filme l'écran de Vulc par USB (COM7, Pillow et pyserial). 90 = rotation de l'image.
- `drawn.py <compilateur c++>` dessine sur le PC les sept vignettes sans animation propre
  (photos 2, réveil 24, musique 27, soirée 30, lève-tôt 31, 7 jours 32, pluie 33), par exemple
  `python drawn.py python -m ziglang c++`.

Le résultat arrive dans `clips/`, à copier ensuite dans `app/assets/clips/`.
