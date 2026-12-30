# Comment la cartouche GBA exécute le jeu

Le processeur ARM7TDMI exécute du code compilé avant le lancement. Le moteur C de Jeff Strutb fournit la logique de jeu, les scripts décrivent les événements propres à chaque lieu, et les adaptations GBA pilotent l'écran, les entrées, la SRAM et le son.

## Du fichier SFC au bouton A

1. Sur le PC, [pack_gba_data.py](tools/pack_gba_data.py) ouvre la cartouche américaine. Les convertisseurs de `../ct/tools/convert/` extraient et réorganisent les données. Par exemple, `field_scripts.py` retrouve les scripts des lieux. Le pack décompressé et indexé occupe 14 334 576 octets. D'autres conversions fournissent entre autres les données audio. Cela explique en partie pourquoi la cartouche finale dépasse 16 Mio.
2. GCC compile notamment `../ct/src/field/main_loop.c` et les routines d'événements. L'éditeur de liens assemble ces fonctions, les adaptations locales et les données incluses par [gba_datapack_rom.S](src/gba_datapack_rom.S). La GBA n'a besoin ni du fichier SFC séparé ni de Snes9x.
3. [real_main.c](src/real_main.c) lit les touches, exécute `flow_run(GameMain)`, puis appelle la fonction de la scène active. Dans un lieu, `EventRunQueue` passe par `run_command` dans `../ct/src/field/event_run.c`. L'octet suivant sélectionne une fonction dans `event_commands[256]`. Par exemple, 0x0F demande à un objet de regarder vers le haut. Ce langage de scénario est propre au jeu.
4. Le code Thumb de la fonction existe déjà dans la cartouche. La référence SNES `C0:5A46` sert à retrouver la routine d'origine. Sur le build Linux de 17 425 740 octets, `EventRunQueue` se trouve à `0x0800EE10` et appelle `run_command` à `0x0800EC40`. Les adresses peuvent changer à chaque édition de liens.

Pour vérifier les appels et distinguer le code des données sur un autre build, lancer depuis ce dossier

```sh
arm-none-eabi-nm -n build/ct_gba_realgame.elf | grep -E 'GameMain|EventRunQueue|run_command|_bin_ct_gamedata'
arm-none-eabi-objdump -d --disassemble=EventRunQueue build/ct_gba_realgame.elf
```

## Comparaison avec grandleon-advance

Lecture de [67ea795](https://github.com/glennleon2/grandleon-advance/tree/67ea795f993f79032db93470af8659ddaf57c6fa) sans intégration de code GPL. La comparaison porte sur les sources. Seul ctgba a été compilé et joué ici.

| Sujet | ctgba | grandleon-advance |
| --- | --- | --- |
| Événements | Moteur amont inchangé, fonctions C par commande | Interpréteur dédié dans `src/event/event_vm.c` et `event_opcodes.inc` |
| Cartes | Données en ROM, fenêtre de tuiles 64×64 mise à jour dans la VRAM | Cartes préparées en ROM et cache borné de 256 entrées pour les modifications dans `render_field_layers.inc` |
| Combat | Page de texte native adaptée aux 30 colonnes du BG2, sprites matériels OAM | Panneaux conçus pour 240×26 pixels, parties fixes précalculées dans `render_battle_hud.inc` |
| Effets | Pendule sur BG2 affine. Le trajet du téléporteur passe par `show_flight` et reste noir | Calcul de matrices par ligne pour certaines séquences dans `mode7_lines.h` |
| Son | Tampons de 304 échantillons par canal, sortie FIFO par DMA dans `gba_music.c` | Séquenceur dédié et mixage ARM de 224 échantillons par image selon `docs/audio.md` |

La séparation entre logique et rendu explique le résidu « mp ». Le moteur écrit « Blue Imp » en colonnes 1 à 8. La première commande recouvre seulement les colonnes 0 à 6. Le rendu GBA doit donc masquer les colonnes 7 et 8 quand la première commande est ouverte et la deuxième fermée. Le nom de l'ennemi reste intact dans le moteur. De même, un voyage peut aboutir en 600 AD alors que l'effet graphique intermédiaire reste à porter.

## Ce que Butano peut apporter au rendu

[Butano](https://github.com/GValiente/butano) fournit une [boucle centrale](https://github.com/GValiente/butano/blob/master/butano/src/bn_core.cpp) qui coordonne préparation et transfert des ressources graphiques. Ses [tuiles de sprites](https://gvaliente.github.io/butano/classbn_1_1sprite__tiles__ptr.html) et ses [cartes de décor](https://gvaliente.github.io/butano/classbn_1_1regular__bg__map__ptr.html) peuvent être partagées. Ici, le moteur C utilise déjà ses propres données en ROM, son découpage de la VRAM et ses interruptions. Une adoption complète demanderait de réconcilier ces choix avec les gestionnaires C++ de Butano, notamment pour le tunnel et les deux canaux DMA du son.

Avec la ROM et l'ELF correspondants dans build, lancer `python3 tools/profile_field_uploads.py`. Sur 5bc5c383, le script laisse le dialogue de la maison ouvert et compare 600 paires d'images consécutives dans mGBA. Les blocs de carte 24 à 31 restent identiques. Les tuiles OBJ changent sur 7 images et l'OAM sur 7. Le symbole précédant le compteur ordinal est gba_field_stream_layers dans 174 échantillons et write_figure_tile_1d dans 62. Ces relevés à phase fixe ne mesurent ni le temps CPU ni les écritures à contenu identique.

1. Commencer par [les cartes](src/gba_field_rom.c). La boucle de défilement parcourt jusqu'à 2 × 32 × 22 entrées par appel. Conserver le défilement au pixel, actualiser les bandes découvertes et les cellules modifiées par script, même à caméra fixe. Invalider les deux couches au changement de lieu ou après réutilisation de leur VRAM.
2. Pour [les sprites](src/real_main.c), conserver les quatre tuiles d'une pièce 16×16 quand leur source et leurs retournements sont inchangés. Séparer mouvement et changement de pose. Invalider à la réaffectation d'un emplacement. Conserver d'abord le tri et les priorités OAM existants.
3. Avant généralisation, comparer le rendu image par image à état de jeu égal, contrôler les portes animées, la parallaxe, le retour de combat et la reprise après menu. Mesurer les écritures et les mises à jour logiques par seconde en mouvement, puis revérifier la cadence audio. Il reste 15 068 octets d'EWRAM sur cette version.

Aucune dépendance Butano ni cache supplémentaire dans 5bc5c383.

### Caches du terrain dans 1a44b352

Le défilement garde ses coordonnées au pixel. Sur les cartes diffusées progressivement, chaque couche relit au plus 17 × 12 identifiants de métatuiles au lieu de convertir systématiquement 32 × 22 cellules. Une entrée du cache associe les neuf bits de l'identifiant au bit de ligne distinguant les deux moitiés de l'anneau VRAM. Les 32 colonnes et 16 lignes d'entrées par couche occupent 2 048 octets au total. Un changement de tuile déclenche la conversion de ses quatre cellules. Relire les identifiants permet aux scripts de changer la carte sans mouvement de caméra.

Les 128 emplacements OBJ mémorisent chacun les deux adresses ROM de la figure et de la pièce de pose, soit 1 024 octets au total. Un changement de source ou de pose reconstruit les quatre tuiles. Le mouvement, le tri vertical et les changements de palette restent indépendants. Les caches sont invalidés au rechargement du lieu, y compris au retour d'un autre mode vidéo. L'ordonnancement des transferts et la gestion audio sont inchangés.

Pour reproduire les mesures, garder une paire .gba et .elf par variante, puis lancer `python3 tools/bench_field.py build/ct_gba_realgame` avec le préfixe correspondant. Le script compte les changements de `tiles_rest` entre deux VBlank dans mGBA. La fenêtre de marche commence au premier déplacement après le menu de nom. Le temps simulé dépend du nombre de VBlank et de la fréquence GBA, indépendamment de la vitesse du PC.

| Variante | 300 mises à jour au repos | 45 mises à jour en marche |
|---|---:|---:|
| 5bc5c383 avant | 2 163 VBlank, 8,28 Hz | 245 VBlank, 10,97 Hz |
| 91f8b521 décors | 1 545 VBlank, 11,60 Hz | 169 VBlank, 15,90 Hz |
| 1a44b352 décors et sprites | 1 509 VBlank, 11,87 Hz | 150 VBlank, 17,92 Hz |

Les gains de cadence sont calculés à partir des durées brutes. En marche, les décors apportent 45,0 % puis les sprites 12,7 % supplémentaires. Le gain cumulé atteint 63,3 %. Les positions, le défilement et les blocs de carte 24 à 31 ont les mêmes empreintes pour les trois variantes. Les empreintes RGB et OBJ diffèrent. Les animations et le moment de capture dans la boucle ne sont pas synchronisés entre variantes. Le contrôle indépendant des entrées en cache reconstitue les pixels depuis les données ROM à chaque mesure et les compare à la VRAM. Il valide 14 400 tuiles au repos et 2 160 en marche, sans établir une équivalence visuelle complète.

### Synchronisation des poses dans SpriteListBuild

Sur GBA, `sync_real_field_sprites` trie les objets et lit leurs poses directement en ROM. Le seul lecteur du tableau logiciel `field_sprites` dans le moteur amont est `FieldSpritesShow`, remplacé à l’édition de liens par `__wrap_FieldSpritesShow`. Le rendu GBA peut donc laisser cette liste vide. Le moteur des poses consulte encore `object_rooms[n].listed` pour choisir le prochain tampon. La copie de `made` vers `listed` doit rester active pour les 64 objets, y compris ceux hors écran. Si un autre consommateur de la liste apparaît, rétablir sa construction avant de l’activer.

Le test sur PC compare cette synchronisation avec la routine amont pour 5 002 configurations, dont une liste vide et une liste saturée. Il vérifie aussi que le compteur logiciel reste nul sur GBA. Les tests mGBA contrôlent séparément le rendu.

```sh
cc -O2 -Wall -fsanitize=undefined -Iinclude -I../ct/src -DDATA_ONLY \
  tools/test_sprite_list.c src/gba_sprite_list.c ../ct/src/field/object_rows.c \
  -o build/test_sprite_list
build/test_sprite_list
python3 tools/bench_field.py build/ct_gba_realgame
python3 tools/bench_field.py build/ct_gba_realgame --square
```

### Lignes des dialogues sur GBA

Le symbole local `middle_of` à 0800CAD4 dans 476f4e11 appartient à `field/screen_lines.c`. Pour chaque propriété du dialogue, cette fonction recopie les 224 lignes du centre vers les bords. Dans [gba_picture.c](src/gba_picture.c), les deux accès retournent le même tableau `s_line_buf`. Le moteur GBA affiche le texte sur BG2. La copie du tableau sur lui-même ne modifie aucun pixel.

[Le fichier d'adaptation](include/gba_field_lines.h) ne s'applique qu'à cette unité de compilation. Il déclare que l'adresse renvoyée par `picture_lines_tall` ne dépend que de l'argument et associe les deux accès. Le contenu du tableau reste modifiable. GCC élimine la copie. Si le moteur distingue un jour centre et bords, ou si les accesseurs acquièrent des effets de bord, retirer cette adaptation. L'ELF optimisé ne contient plus le symbole `middle_of` et le code des vagues reste actif.

Le test sur PC simule le tampon partagé et compare les fonctions GBA et amont sur 1 968 combinaisons de position et d'ouverture du dialogue, de vagues, de sous-écran et de combat. Depuis native/gba sous Linux, lancer ces commandes.

```bash
flags=(-Iinclude -I../ct/src -DDATA_ONLY -O2 -Wall -fsanitize=undefined)
cc "${flags[@]}" -include include/gba_field_lines.h -c ../ct/src/field/screen_lines.c -o build/host_lines.o
cc "${flags[@]}" tools/test_field_lines.c build/host_lines.o -lm -o build/test_field_lines
build/test_field_lines
for delay in 0 15 30 45 60; do
    python3 tools/bench_field.py build/ct_gba_realgame --delay "$delay"
    python3 tools/bench_field.py build/ct_gba_realgame --square --delay "$delay"
done
```

### Publication des sprites du terrain

Dans 3c933a00, le lien GBA redirige les deux appels à FieldSpritesShow vers [real_main.c](src/real_main.c). L’entrée dans un lieu et les mises à jour gardent la sélection des tuiles, les tailles 8 et 16 et la remise à zéro du compteur latéral. La fonction de dessin du terrain lit directement les objets et les poses en ROM pour produire les tuiles, les palettes et l’OAM. Elle ne lit ni le tableau de 1 024 sprites de picture, ni les copies de 64 palettes. Les menus, la carte du monde, les scènes et les combats produisent leurs propres listes. Si un futur effet consomme les tableaux de picture sur le terrain, réexaminer cette redirection.

Le changement de tiles_rest se produit avant la fin des écritures OBJ. Avec une cadence plus élevée, une capture juste après ce changement peut montrer une pièce à moitié transférée. Sur 3c933a00 le compteur ordinal se trouvait par exemple à 080003F8 dans write_figure_tile_1d, et la vérification réussissait au rafraîchissement suivant. Le test vérifie donc les tuiles, le défilement et les cartes sur le dernier échantillon précédant chaque nouvelle mise à jour. Il continue à compter les mêmes bascules et exige un déplacement à chaque pas. Les empreintes de position et de défilement sont séparées.

La série de comparaison utilise des départs à 0, 5, 10, 15 et 20 VBlank sur les deux versions. À 45 VBlank d’attente, un personnage bloque le parcours à l’ordonnée 182 dans la maison. Ce trajet n’est pas un échantillon de 45 pas. Les séries antérieures à d’autres délais restent historiques. Depuis native/gba, reconstruire une paire ROM et ELF avant les mesures.

```bash
for delay in 0 5 10 15 20; do
    python3 tools/bench_field.py build/ct_gba_realgame --delay "$delay"
    python3 tools/bench_field.py build/ct_gba_realgame --square --delay "$delay"
done
```

### Mesures nocturnes

`python3 tools/bench_field.py build/ct_gba_realgame --series` mesure les trois parcours avec cinq délais de départ. Le dialogue et la fête utilisent 0, 5, 10, 15 et 20 VBlank. La marche dans la maison utilise 0, 1, 2, 3 et 5 car le personnage mobile peut bloquer la sortie dès 10 VBlank sur les variantes de rendu. Le rapport cumule les intervalles en VBlank et donne la médiane et le 95e centile au rang supérieur. Le nombre de signatures regroupe le trajet, le défilement et les cartes. Une seule signature par scénario permet ensuite de comparer ces empreintes entre variantes.

La commande `python3 tools/profile_field_uploads.py --square` échantillonne les 45 premières mises à jour en direction du nord à la fête. Le chronomètre du banc de mesure démarre au premier pas confirmé. Le profil inclut aussi le démarrage du mouvement.

Sur 3c933a00, les couples médiane et 95e centile sont 2 et 2 en dialogue, 1 et 2 en marche dans la maison, 2 et 3 à la fête. La cadence globale est respectivement de 29,864, 44,499 et 26,770 mises à jour par seconde. Sur 600 lectures à phase fixe du dialogue, 300 adresses appartiennent au BIOS à 0x01F8, 169 à gba_field_stream_layers et 120 à main. Le registre de retour pointe vers FieldScreenShow lors de l’unique échantillon de memcpy et vers FieldLinesShow pour les deux de memset. L’échantillonnage à phase fixe ne mesure pas les pourcentages de temps CPU et ne garantit pas de voir les interruptions courtes.

### Défilement par bandes

Chaque couche garde sa propre fenêtre de métatuiles avant réduction modulo 32. Le défilement au pixel est toujours publié. Une fenêtre inchangée n'exige aucune relecture des métatuiles. En mouvement, la routine traite les lignes et colonnes entrantes. Une fenêtre de 16 ou 17 colonnes ne peut découvrir deux bandes horizontales disjointes sur la même ligne.

Le lien GBA intercepte MapSetTile, MapCopyBlock, MapLayersLoad et MapTreasuresPlane. Après ces écritures, le prochain affichage examine à nouveau les deux fenêtres complètes, même à caméra fixe. Si le moteur amont ajoute un chemin d'écriture dans field_map.tiles, il faudra l'inclure dans ce mécanisme. Les petites cartes chargées intégralement gardent leur chemin de dessin existant.

Le test de géométrie sur PC se lance avec `cc -O2 -Wall -fsanitize=undefined -Iinclude tools/test_stream_window.c -o build/test_stream_window` puis `build/test_stream_window`. Il vérifie la différence exacte entre deux rectangles, les origines négatives, les sauts et les invalidations. Il ne simule pas les scripts du jeu.
