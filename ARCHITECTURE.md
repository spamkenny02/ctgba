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
