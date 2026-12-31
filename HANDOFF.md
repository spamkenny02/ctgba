# Handoff — Chrono Trigger GBA (`native/gba`)

[Robo](#robo-au-dôme-de-proto) · [Guardian](#guardian-du-dôme-darris) · [2300 AD](#fuite-de-guardia-et-arrivée-en-2300-ad) · [Performances du combat](#performances-du-dragon-tank) · [Dragon Tank](#évasion-et-dragon-tank) · [Procès de Crono](#procès-de-crono-et-prison-de-guardia) · [Bilan nocturne](#bilan-des-optimisations-nocturnes) · [Synchronisation du titre](#synchronisation-du-titre) · [Ouverture des menus](#ouverture-des-menus) · [Rendu direct](#mesures-du-rendu-direct) · [Défilement par bandes](#défilement-par-bandes) · [Sprites du terrain](#sprites-du-terrain-sur-gba) · [Lignes des dialogues](#lignes-des-dialogues) · [Tri des sprites](#tri-des-sprites-du-terrain) · [Caches du terrain](#caches-des-décors-et-des-sprites) · [Audio et fondus](#audio-et-fondus-sur-mister) · [Retour de Marle](#retour-de-marle-en-1000-ad)

Ce dépôt (`https://github.com/spamkenny02/ctgba`) contient la couche de portage **Game Boy Advance (`ARM7TDMI`, 16,78 MHz, `240×160`, `32 MB` ROM, `256 KB` EWRAM, `32 KB` IWRAM)** du projet **`jeff-strutb/chronotrigger`** (`native/ct/`).

> **Important** : Ce dépôt ne contient **aucune ROM protégée** (`Chrono Trigger (USA).sfc`), **aucun `ct_gamedata.bin`**, **aucun `build/`**, **aucun `.gba`**. Tout le code de portage vit dans `native/gba/` avec **0 modification** de `native/ct/` ou `src/ct/`.

---

## 1. Environnement local requis (reconstruire depuis zéro)
- **Dépôt source de référence** : cloner `https://github.com/jeff-strutb/chronotrigger`, puis placer ce dossier dans `chronotrigger/native/gba/` (ou utiliser `native/gba` tel quel dans le clone).
- **ROM légale** : `references/Chrono Trigger (USA).sfc` (fournie par l'utilisateur).
- **Toolchain** : `devkitARM` + `libtonc` + `gbafix` (`D:\devkitPro`).
- **Tests headless** : Python 3 + `build/emu/mgba_libretro.dll` (voir `tools/headless_test.py`).
- **Émulateur GUI** : mGBA (`D:\mGBA-0.10.5-win32\mGBA.exe`).

### Commandes de build et de test (Windows PowerShell 5.1)
```powershell
cd native\gba
# Génère le pack zéro-copie ct_gamedata.bin (31/31 modules, 420 sections, 13.66 MB) :
python tools/pack_gba_data.py
# Compile et lie la ROM unifiée (0 warning / 0 erreur) :
powershell -ExecutionPolicy Bypass -File build_realgame.ps1
# Lance la suite de non-régression headless (header, taille, RAM/pile, Title, Field, dialogue) :
$env:PYTHONIOENCODING='utf-8'
python tools/test_realgame.py
```

Le build principal génère aussi automatiquement l'atlas du titre avec `tools/build_title_samples.py` : la ROM utilisateur vérifiée reste nécessaire, même si les anciennes sources `title_assets.c` / `title_logo.c` existent. Le binaire et le header de l'atlas sont sous `build/title_sampled/`, ignorés par Git.

---

## 2. État exact vérifié (`build/ct_gba_realgame.gba`)
- **Toutes les `7 / 7` bibliothèques `native/ct` linkées (`413` objets, 0 stub de gameplay)** :
  `libct_field.a` (`83`), `libct_battle.a` (`54`), `libct_btlgfx.a` (`92`), `libct_menu.a` (`55`), `libct_world.a` (`60`), `libct_scene.a` (`33`, compacté via `src/gba_scene_compact.c`), `libct_data.a` (`36`), `text_*.o` (`6`), `sys_obj` (`3`).
- **Pack de données zéro-copie (`ct_gamedata.bin`)** : `31 / 31` modules, `32 / 32` `data_bind_*()`, `420` sections alignées 4 octets (`13,66 MB`). `side_set_of_place` pointé sur 512 sentinelles 16 bits `0xFFFF` (`PLACE_HAS_NO_SIDES`).
- **Taille & validité** : `17 431 316 B` (`16,62 MB / 32,00 MB`), `0xB2 = 0x96`, `0xBD = 0xF0`, **0 warning / 0 erreur**.
- **Budget RAM GBA (vérifié automatiquement par `tools/test_realgame.py` via `arm-none-eabi-nm`)** :
  - `EWRAM` : `0x02000000..0x0203D524` (**`10 972 B` libres** sous `0x02040000`).
  - `IWRAM` : `__data_end__ = 0x030067E0` (**`5 920 B` de pile libre** sous `__sp_usr = 0x03007F00`).
- **Suite de régression `tools/test_realgame.py`** : **`[ALL PASS]`** (Title, passage au menu après A, entrée réelle dans `FieldFrameWork`, maison hash `36481210f3`, dialogue A hash `443818a262`).
- **Instrumentation non invasive (`tools/gba_probe.py`)** : lit directement `VRAM=0x001000`, `IWRAM=0x019000`, `EWRAM=0x021000`, `SP=0x54`, `PC=0x5C` dans le savestate `mgba_libretro.dll` (**0 surcoût ROM/EWRAM**).

---

## 3. Ce qui a été validé en live dans mGBA headless

Tableau historique ; les validations et limites les plus récentes se trouvent au début de la section 5.

| Moteur | État | Détails clés |
|---|---|---|
| **Écran titre (`gba_title_screen.c`)** | Validé | Mode 1, pendule affine hardware (`BG2`), logo `CHRONO TRIGGER`, aiguilles dorées, musique `0x30`, détection auto **`CTS1` SRAM** (`> NOUVELLE / CONTINUER`). |
| **Field (`GameMain` / `FieldRunPlace`)** | **Validé (jouable)** | `Place 1` (`Crono's House 1F`) et `Place 2` (`Bedroom 2F`) : décor complet, vrais sprites `field_figures` triés en Y avec `hflip` par tuile, dialogue proportionnel `BG2`, musique *Peaceful Days*. **`55c4a98`** : ajout de `pads_read()` manquant + sauvegarde/restauration de `walk_step` / `field_view_align` au retour des overlays (`MENU_NAMING` écrasait `walk_step.leader_height` de `1` à `0`). |
| **SRAM & redémarrage (`CTS1`)** | Validé bout-en-bout | `MenuSaveWrite(0)` (`1 824 B`, marge `216 B`) → `system_restart()` → Mode 0 restauré (`5fd04ff`) → `> CONTINUER` → `MenuSaveRead(slot)` rejoué après `start_game()` (`de5ef0e`) → **`Place 2` restaurée intégralement** (`diag_sram2_place2.png`). |
| **World (`WorldRun`, `8 / 8` époques + sortie réelle)** | **Pixel-perfect (`0x1F0..0x1F7`)** | **Overflows `48 Ko`/`72 Ko` neutralisés (`0d5a922`, `58b6474`, `23a67fb`)** + **copie 16-bit de `pal_obj_mem` (`4b91988`)** + `CBB 4 = 1 024` tuiles (`3337d4e`) + **inversion priorité `BG0`/`BG1` pour Zeal `0x1F5` (`c5d4331`)**. Les 8 époques sont **100 % pixel-perfect** (`diag_world_1f5_palace_fixed.png`), et la **sortie réelle jouable** `Title → House 1F → MENU_NAMING → marche → exit[13,10] → World 1000 AD → scroll` est **validée en live** (`real_transition_world_1000ad.png`, `real_transition_world_scrolled.png`, mouettes animées, `RMS = 3765,6`). |
| **Menu (`MenuOpen`)** | Validé (`60 FPS`) | **`10b6466`** : les **8 portraits (`menu_face_tiles`, `1024..1311`)** sont remappés dans les 332 tuiles vierges de `menu_loaded_tiles` (`508..759` et `408..443`, **0 RAM**). **Lucca** (`diag_mainmenu_portrait_fixed.png`) et **Crono** (`diag_real_mainmenu.png` : `LV 1`, `HP 70/70`, `MP 8/8`, `Lightning`, équipement, 6 icônes) sont **100 % pixel-perfect**, et retour **`B` → `Field`** validé (`diag_mainmenu_field_back.png`). |
| **Battle (`BattleRun` / `btlgfx`)** | Live (autonome) | Tourne sans crash sur fond Field préservé (`hide_all_oam()` efficace, cadre/curseur doré visible dans `diag_battle_f180.png`, `RMS = 4138 → 5728`). Reste à tester via un vrai déclenchement `Field → Battle → Field`. |
| **Scene (`SceneRun`)** | Stable (autonome) | `SCENE_FUTURE` et `SCENE_WARP` (`gba_scene_compact.c` reconstruit dans `libct_scene.a`, `829a0a4`) bouclent proprement dans `VBlankIntrWait` (`PC = 0x000001f8`, `SP = 0x03007de4`), encore noirs sans scène préalable. |

---

## 4. Architecture & choix techniques clés (`native/gba/`)
- **Surcouches headers (0 edit `native/ct/`)** :
  - `include/system/flow.h` : `FLOW_DEPTH = 24`, `FLOW_KEEP = 64` (`-69,4 KB` EWRAM).
  - `include/world/world_objects.h` : `WORLD_OBJECTS = 64` (`-180,0 KB` EWRAM).
- **Compactage `libct_scene.a`** : `src/gba_scene_compact.c` (`679,7 KB → 12,9 KB` BSS, `-666,8 KB`).
- **Linker script `gba_cart_ct.ld`** :
  - `OVERLAY` EWRAM : `.ovl_field` (`map_layer_setup.o` rechargé par `FieldComeBackFromMenu()`) ∥ `.ovl_menu` ∥ `.ovl_world` ∥ `.ovl_scene`.
  - `field_state.o` (`20,7 KB`) est **permanent** dans `.ewram_bss` (survit à `MenuOpen()`).
  - `.data` de `scene_video.o`, `race_load.o`, `whirl_scene.o`, et **`libsysbase` `handles` (`4 KB`)** placés en `.ewram` (a fait passer la pile IWRAM libre de `1 072 B` à **`5 160 B`**).
- **Dispatch unifié des 5 moteurs (`src/real_main.c` & `src/gba_picture.c`)** :
  - `FieldFrameWork`, `MenuFrameWork`, `WorldFrameWork`, `BattleGfxFrameWork`, `SceneFrameWork`.
  - `is_pic_mode_active()` couvre `menu_sprite_tiles`, `world_sprite_tiles`, `battle_sprite_tiles`, `scene_sprite_tiles`.
  - Tuiles 2bpp `LAYER_3` (`menu_front_tiles`, `world_layer_3_tiles`, `effect_layer_tiles`, `scene_over_tiles`) routées vers `CBB 2 / BG2`.
  - Décomposition OAM `16×16` SNES `2D→1D` (`[t, t+1, t+16, t+17]`) + inversion de priorité GBA (`3 - prio`) + support tailles `8/16/32`.
  - `picture_lines()` ne fait plus de `memset` à chaque appel (corrigeait un goulot d'étranglement de `820 KB/frame` qui bloquait les menus à `~10 FPS`).
- **Sauvegarde SRAM multi-slots (`src/gba_core_bridge.c`)** :
  - Bus 8 bits `0x0E000000` avec en-tête `CTS1` + taille : `game1.sav` (`0x0100`), `game2.sav` (`0x0900`), `game3.sav` (`0x1100`), `common.sav` (`0x1900`).
  - `quick_save_return()` (`src/gba_native_stubs.c`) préserve `game.arrival` / `game.march` / `game.story` si `game.begun == true`.
  - `typing_next()` retourne `0` (retournait `-1`, ce qui provoquait une boucle infinie dans `MenuNameStep()`).
- **Astuce PowerShell 5.1** : `build_realgame.ps1` doit inclure `gba_native_stubs` dans sa boucle `foreach` (déjà corrigé). Ne jamais utiliser `&&` / `||` en PowerShell 5.1.
- **Astuce debug `mgba_libretro.dll`** : toujours définir `retro_get_memory_data.restype = ctypes.c_void_p`. Le `PC/LR/SP` ARM7TDMI se lit directement à l'offset `0x20 + 52` d'un `retro_serialize()`.

---

## 5. Feuille de route pour le prochain LLM

### Reprise après le correctif audio e6fb553

Les deux parcours Robo passent à nouveau. Le test --enter-factory suit les coordonnées du groupe par lecture seule et tourne aux intersections avec les boutons du jeu. Depuis la sauvegarde fournie, le groupe entre dans Factory Ruins (0xE4) au scénario 60. Capture vérifiée dans build/tests/proto_factory_entry.png. La sauvegarde source reste devant Proto. Pour reprendre à l’entrée, lancer python tools/test_proto.py build/tests/robo_input.sav --start reload --enter-factory. Prochaine étape dans le jeu, explorer le premier étage de l’usine. Le correctif audio a été vérifié dans mGBA, la comparaison auditive sur console reste ouverte.

### Audio de l’intro après 7349410

Sur la ROM précédente, six changements de page manquaient entre les images 1122 et 1182. Le mixeur ARM publie chaque page terminée, démarre à la ligne 178 et utilise directement les quatre échantillons précédents du tampon circulaire pour le filtre. Le titre termine les écritures des sprites avant de rendre la main au mixeur. Le premier signal apparaît à f155 dans les deux émulateurs. test_audio_clock.py couvre désormais 1920 pages consécutives du titre puis 1080 pages sur la route vers la maison. test_title_audio.py, test_realgame.py et test_title_intro.py --pixels passent, avec 1288 images RGB5 identiques après rotation et aucune dérive dans la comparaison des phases. Build Windows de 17 429 220 octets, en-tête 96/F0, EWRAM libre 15 404 octets et pile libre 4 192 octets. Vérifications sous mGBA, matériel réel à tester. Le changement de cadence rend les durées du trajet vers l’usine sensibles à la version de ROM. Point de reprise dans build/tests/robo_input.sav au scénario 60.

### Reprise depuis la sauvegarde de Robo

Le build Windows fusionné donne le SHA-256 7e31e0813f89a641e6c98af34716d07cd64681a2a9c3b62a31b9218d32faf5b9. La sauvegarde savrobo.sav du joueur contient un premier emplacement CTS2 de 1 824 octets, CRC FB56EAFE. Garder la sauvegarde dans build/tests/robo_input.sav. Rejouer avec python tools/test_proto.py build/tests/robo_input.sav --start reload puis ajouter --enter-factory pour prendre le chemin de l’usine. Les deux parcours ont passé sous mGBA. Le second utilise les touches depuis la carte du monde, entre par la droite sur la case 57,18 et confirme le lieu 0xE4, le scénario 60 et le groupe Crono, Robo, Lucca. Captures proto_team.png et proto_factory_entry.png. La suite à l’intérieur reste à valider. Les séquences depuis Arris et le Labo 32 restent calibrées sur la ROM Linux précédente.

### Fusion audio avec 8291fd7

Le mixeur stéréo tourne sur VCOUNT et publie les pages DMA sur VBlank. Les voix envoyées vers l’écho rejoignent le mixage direct lors du filtrage. La sortie utilise une seule quantification. Le script Windows recompile gba_video.c. Ajouter D:\devkitPro\devkitARM\bin au PATH avant les tests Python.

Build de 17 429 092 octets, en-tête 96/F0, EWRAM libre 15 420 octets et pile libre 4 256 octets. test_audio_clock.py vérifie 1 080 changements de page. test_title_audio.py mesure le premier signal à f155 dans les deux émulateurs et 74 fenêtres avec signal. test_realgame.py mesure maintenant le niveau sur 500 images à partir du dialogue visible et vérifie aussi la présence de son pendant le chargement. Le dialogue commence après 1 096 images supplémentaires après la seconde pression de A. La lenteur du chargement et des menus reste à corriger. Le scénario SRAM attend le menu et allonge les pressions. Reprise World après redémarrage et rejet du CTS2 corrompu observés. Captures inspectées dans build/tests.

### Démarrage du DMA audio

La ligne de retard traite les deux canaux indépendamment en 16 bits. Les 15 616 octets réservés aux tables de combat couvrent les 15 232 octets utilisés. Le diagnostic forcé Field → Battle → Field passe au Canyon (lieu 0x71), avec captures inspectées. La régression principale et le test audio du titre passent. ROM de 17 428 132 octets, en-tête 0x96/checksum 0xF0, 692 octets EWRAM et 4 280 octets de pile libres. Le RMS médian reste à 381 contre 515 sur SNES. La fraction médiane latérale passe de 0,222 à 0,277 contre 0,126 sur SNES.

Les commandes de filtre et leurs fondus pilotent maintenant la sortie et la réinjection de la ligne de retard mono. Les huit coefficients 32 kHz sont regroupés sur cinq positions à la cadence GBA. KEEP conserve les fondus de filtre et repart avec une ligne de retard vide. Le build et les deux tests headless passent. Les quatre captures de régression ont été inspectées. ROM de 17 436 996 octets, en-tête 0x96/checksum 0xF0, 704 octets EWRAM et 4 240 octets de pile libres.

La décroissance ADSR et le maintien suivent désormais des coefficients Q20 indexés par cadence. Le pas est proportionnel au niveau courant plus 1/16 du plein niveau. Le mixeur approche la courbe par segments linéaires de 32 échantillons au plus et traite les transitions échantillon par échantillon. Le build et les deux tests headless passent. Les quatre PNG ont été inspectés. ROM de 17 436 324 octets, en-tête 0x96/checksum 0xF0, 800 octets EWRAM et 4 680 octets de pile libres.

Les attaques ADSR utilisent une table Q16 dérivée des cadences du synthétiseur de référence et adaptée à 18,157 kHz. La décroissance et le maintien restent linéaires. Build et régression mGBA passent. ROM de 17 436 188 octets, header 0x96/checksum 0xF0, 800 octets EWRAM et 4 720 octets de pile libres. Les quatre captures de régression ont été inspectées. Signal au titre à la frame 155 dans les deux émulateurs et 74 fenêtres consécutives avec signal. Le RMS médian GBA reste proche de 114 contre 515 sur SNES. La correction des attaques ne résout donc pas cet écart.

Le rapport build/tests/title_audio.json inclut la crête PCM par fenêtre. Entre les frames 211 et 950, le RMS médian par fenêtre est de 115 sur GBA contre 515 sur SNES, et la crête maximale atteint 9 792 contre 14 319. Ces chiffres incluent le chemin audio de chaque émulateur. Les quatre PNG de régression du titre, du menu et du dialogue ont été inspectés.

La transposition est appliquée au déclenchement de la note. Un glissando lancé sur une liaison utilise la note mémorisée, même si une commande a changé la transposition entre les deux événements. Un diagnostic forcé ARM7TDMI confirme ce cas. Le build et la régression mGBA passent. Le test du titre détecte le début du signal à la frame 155 dans les deux émulateurs et 74 fenêtres consécutives avec du signal. La fidélité du mixage reste à mesurer.

Les commandes globales de tempo et de hauteur utilisent maintenant des ratios signés séparés, immédiats ou progressifs. Un diagnostic forcé ARM7TDMI confirme qu'une commande combinée de −64 réduit une hauteur de 4 096 à 3 072 puis qu'un fondu de hauteur à +64 la porte à 6 144 en laissant le ratio de tempo intact. La commande de niveau musical est bornée à quatre bits par masque. Le build et la régression mGBA passent. EWRAM libre de 800 octets et pile libre de 4 768 octets.

La reprise `KEEP` ajoute un tick d'attente aux pistes actives et relance les notes encore tenues depuis leur attaque, au lieu de reprendre leur position PCM au milieu d'un échantillon. Les voix déjà en relâchement restent silencieuses. Un diagnostic forcé ARM7TDMI confirme le curseur d'événement conservé, le tick supplémentaire et la remise à zéro de l'attaque d'une voix réellement active. La ligne d'écho repart toujours vide. Build et régression mGBA passent. ROM de 17 435 620 octets, EWRAM libre de 800 octets et pile libre de 4 792 octets.

`SOUND_SONG_VOLUME` pilote maintenant le niveau de la couche musicale. Les fondus avancent tous les sept pas de 5,25 ms. La reprise `KEEP` remonte de 16 à 255 en 16 pas de fondu. Un diagnostic forcé ARM7TDMI confirme ces deux bornes et la mise à zéro immédiate par commande. Le niveau zéro ne stoppe pas le séquenceur GBA. Le build, la régression et le test de continuité du titre passent. Pile IWRAM libre de 4 792 octets et EWRAM libre de 800 octets.

`KEEP` sauvegarde un seul morceau en EWRAM avant de lancer son remplaçant. Redemander le morceau sauvegardé restaure ses huit pistes, sa phase fractionnaire de tick et ses réglages d'écho. La ligne de retard repart vide et la reprise conserve la position PCM GBA, sans le retrigger ni le fondu du pilote SNES. Un diagnostic forcé ARM7TDMI confirme que les huit états et la phase du tick sont identiques avant l'interruption et après la reprise. Build et régression mGBA passent. La sauvegarde du séquenceur coûte 1 456 octets d'EWRAM et laisse 800 octets libres. Pile libre de 4 920 octets.

Le pont transmet la partie demandée par `SOUND_SONG_SECOND_PART` et sa variante `KEEP`. `SoundPlayAnew` repart de la partie mémorisée. Un diagnostic forcé ARM7TDMI démarre un morceau dont les deux tables diffèrent et vérifie les huit curseurs après la commande de seconde partie, le redémarrage, puis la commande de première partie. Le build et la régression mGBA passent. Le diagnostic ne valide pas la reprise à la position exacte sous `KEEP`. ROM de 17 434 692 octets et pile libre de 4 928 octets.

Le pilote suit les relais vers une piste d'effet et les sauts conditionnés par le niveau musical. `SOUND_SONG_LEVEL` transmet ce niveau au séquenceur. Le démarrage d'un morceau le remet à zéro et l'anticipation du relâchement suit les mêmes branchements que la lecture. Build et régression mGBA passent. Ce parcours ne force pas les différentes valeurs de niveau. ROM de 17 434 612 octets, header 0x96/checksum 0xF0 et pile libre de 4 928 octets.

La sélection d'un instrument charge maintenant ses quatre réglages ADSR avant toute commande qui en surcharge un seul. Chaque frappe de percussion prend les réglages de son instrument et la commande de réinitialisation relit l'instrument sélectionné. Cela évite de mélanger un nouveau réglage d'attaque avec les paramètres résiduels d'un autre instrument. Les courbes d'enveloppe GBA restent approximatives. Build et régression mGBA passent. ROM de 17 434 516 octets, header 0x96/checksum 0xF0 et pile libre de 4 928 octets.

Les commandes de roulement sont prises en compte lors de la lecture et de l'anticipation du relâchement. Le roulement maintient la voix entre deux frappes mais redéclenche chaque attaque. Un silence termine le roulement et une voix déjà en relâchement est réarmée à la note suivante. Build et régression mGBA passent. ROM de 17 434 420 octets, header 0x96/checksum 0xF0 et pile libre de 4 864 octets. La régression ne vérifie pas chaque roulement individuellement.

Le fondu de tempo progressait auparavant à chaque pas de 5,25 ms. Il avance désormais une fois par tick musical, après les commandes de piste, comme le volume et la réinjection d'écho. Les fondus partent de la partie entière du niveau courant et conservent le résidu fractionnaire du pilote de référence. Les gains sont recalculés lorsque la valeur entière change. Build et régression mGBA passent. ROM de 17 434 388 octets, header 0x96/checksum 0xF0 et pile libre de 4 896 octets.

Le titre et les chargements de cartes de la démo arrêtent maintenant le timer et les deux DMA audio avant les transitions où le mixeur peut rester plusieurs images sans produire. Le FIFO est vidé et la reprise attend que le premier demi-tampon soit rempli. Le build et la régression mGBA passent. Le niveau agrégé mesuré à l'entrée dans Field passe de 4 120 à 3 061 RMS dans le même scénario. La ROM mesure 17 434 612 octets, header 0x96/checksum 0xF0 et pile libre de 4 872 octets.

Chaque source DMA possède 32 octets de silence après ses deux demi-tampons, pour absorber une avance d'un FIFO à la limite du tampon. Le build et les deux régressions `test_realgame.py` et `test_title_audio.py` passent. Le RMS du titre sur la fenêtre de démarrage passe de 120,2 à 93,9 dans le même core mGBA. Cette mesure seule ne quantifie pas le bruit retiré. La marge protège une lecture anticipée normale, pas un retard arbitraire du producteur. Pile IWRAM libre de 4 872 octets.

Le vibrato utilise le même oscillateur progressif que le trémolo, avec délai, forme, croissance et étendue de hauteur des pistes musicales. Le premier prototype perdait une image de titre à f1183. L'intégration directe du calcul de l'oscillateur dans le traitement du tick rétablit les phases attendues aux points contrôlés f1200 et f2100. ROM de 17 434 548 octets, EWRAM libre de 2 256 octets et pile IWRAM libre de 4 936 octets.

Le pilote traite désormais les commandes de trémolo avec délai, montée progressive, inversion de l'oscillation et réinitialisation à chaque note. Build et régression mGBA passent. Le départ reste à f155 dans les deux cores, les 74 fenêtres contiennent un signal et les 1 946 phases du titre restent sans dérive. La part latérale médiane du titre reste à 20,8 % côté GBA contre 12,6 % côté SNES. La régression ne couvre pas toutes les formes de trémolo. ROM de 17 434 300 octets, EWRAM libre de 2 256 octets et pile IWRAM libre de 4 976 octets.

L'interpréteur applique les événements avant de faire avancer les fondus, les glissements et le panoramique du tick, selon l'ordre du pilote de référence. Le traitement du tick reste en ROM. La part latérale médiane du titre passe de 22,2 % à 20,8 % (SNES : 12,6 %). Build, régression et test de continuité passent, et 1 946 phases GBA restent sans dérive. La ROM mesure 17 433 788 octets et la pile libre 5 072 octets.

Le pilote traite maintenant les oscillations de panoramique avec départ depuis le centre relatif de la piste, inversion périodique et retour au panoramique de base à l'arrêt. Build et régression mGBA passent. Le test audio confirme le départ à f155 et 74 fenêtres avec signal. Un relevé direct des phases GBA confirme 1 946 images sans dérive. La part médiane de l'énergie latérale passe de 7,0 % à 22,2 %, contre 12,6 % sur SNES. La commande manquante est prise en charge mais la largeur dépasse désormais la référence dans cette mesure. EWRAM libre de 2 256 octets et pile IWRAM libre de 5 072 octets.

Le rapport `title_audio.json` mesure aussi les RMS gauche/droite, la corrélation non centrée et la fraction d'énergie latérale `(L−R)² / (2 × (L²+R²))`. Sur les 74 fenêtres, la médiane de cette fraction est de 7,0 % côté GBA et 12,6 % côté SNES. La différence indique un écart de largeur stéréo dans cet intervalle. Elle ne permet pas d'en attribuer la cause au seul écho mono. Le test de continuité passe encore avec les nouveaux compteurs.

`python tools/test_title_audio.py` reproduit le diagnostic de continuité avec les deux cores locaux. Il exige le même départ sonore et un signal dans chacune des 74 fenêtres de dix images se terminant de f220 à f950. Vérifié sur le build de `f7e4db0` : départ à f155 dans les deux cores et 74 fenêtres valides. Le rapport `build/tests/title_audio.json` contient les niveaux agrégés et l'empreinte de la ROM GBA. Ce contrôle ne compare pas le timbre ni la forme d'onde.

Avec l'écho activé, `test_title_intro.py --pixels` confirme 1 946 phases sans dérive et 1 288 images RGB5 identiques après la mise à plat du pendule.

Le pilote traite les envois vers l'écho, la durée de retard des métadonnées et les fondus de volume et de réinjection. Il utilise une ligne mono 16 bits en EWRAM et redistribue son retour aux deux canaux. Le chemin ARM réutilise les contributions stéréo déjà calculées. Le filtre FIR du DSP et son traitement stéréo restent à reproduire dans le pilote. Sur le titre, aucune fenêtre de dix images se terminant entre f220 et f950 n'est entièrement silencieuse. Build et régression mGBA passent, header 0x96/checksum 0xF0. ROM de 17 433 276 octets, EWRAM libre de 2 256 octets et pile IWRAM libre de 5 136 octets.

Une mesure image par image sur démarrage sans touches situe le premier signal à f112 dans mGBA et f155 dans Snes9x. Le titre GBA prépare désormais son premier tampon pendant la dernière image d'attente et le nouveau build produit son premier signal à f155. La régression mGBA passe. Pendant les coupures relevées avant ce changement, les voix 1 et 2 avaient déjà atteint la fin de leur échantillon non bouclé pendant que leurs compteurs de note continuaient. Le pilote GBA ne traite pas les commandes d'écho. La contribution de l'écho au signal SNES reste à isoler.

Sur `a7811ee`, un démarrage sans touches dans mGBA et Snes9x a mesuré le RMS par fenêtres de dix images jusqu'à f900, sans exporter de PCM. Première fenêtre non nulle à f120 côté GBA et f160 côté SNES. Entre f180 et f900, dix fenêtres GBA ont un RMS exactement nul, contre zéro côté SNES. Entre f140 et f250, les deux tampons GBA sont eux-mêmes entièrement nuls aux images multiples de dix. Cela oriente le diagnostic de ces coupures vers la production PCM en amont du DMA. Les fenêtres sont indexées par image de chaque émulateur et les niveaux absolus dépendent du core. Rapport local ignoré `build/tests/audio_rms_comparison.json`, lié au SHA-256 de la ROM GBA testée.

Un saut vers une fin alternative au dernier passage d'une boucle dépile désormais la boucle, comme dans le pilote de référence. La règle commune s'applique à la lecture et à l'anticipation du relâchement. Le build et la régression mGBA passent. ROM de 17 432 540 octets, header 0x96/checksum 0xF0 et pile libre de 5 832 octets. La régression ne couvre pas toutes les fins alternatives.

Le séquenceur déclenche désormais le relâchement à deux ticks de la fin d'une note non tenue. Il consulte l'événement suivant en partageant les règles de branchement du lecteur, avec une copie de la pile des boucles. Une liaison ou une note sous legato maintient la voix. La recherche est bornée à 64 événements et couvre les sauts déjà pris en charge par le pilote GBA. Build et régression mGBA passent, header 0x96/checksum 0xF0 et pile libre de 5 832 octets. La régression ne mesure pas l'articulation note par note.

L'activation du legato réarme désormais l'attaque pour la première note. Les notes suivantes conservent le PCM et l'enveloppe de la voix en cours, même si une commande a sélectionné un autre instrument. Un silence termine le legato. Build et régression mGBA passent, header 0x96/checksum 0xF0 et pile libre de 5 832 octets. La régression ne couvre pas l'écoute du legato.

Le relâchement à pleine amplitude dure maintenant 147 échantillons GBA (8,10 ms), contre 94 (5,18 ms) auparavant. La référence s'éteint en 8 ms à 32 kHz. Le chemin rapide et le chemin de transition utilisent le même décrément. Build et régression mGBA passent, header 0x96/checksum 0xF0 et pile libre de 5 832 octets. Le moment du déclenchement du relâchement reste à vérifier séparément.

Les commandes de glissement de hauteur sont mises en attente jusqu'à la prochaine note ou liaison, comme dans le pilote de référence. Calculer la cible à la réception de la commande utilisait la hauteur de la note précédente. La durée est de `ticks + 1` et le calcul met à jour l'index de note pour le glissement suivant. Build et régression mGBA passent. ROM de 17 432 116 octets, header 0x96/checksum 0xF0 et pile libre de 5 840 octets. La régression ne vérifie pas chaque glissement à l'écoute.

L'initialisation des morceaux reconnaît désormais l'événement d'index 0 comme un début de piste valide. Seul `NO_TRACK` marque une piste absente. Elle conserve le volume zéro des métadonnées et initialise l'expression à 255, comme le pilote de référence. Build et régression mGBA passent, header 0x96/checksum 0xF0 et pile IWRAM libre de 5 872 octets. Le RMS du titre à f210 reste à 127,4 dans ce test. Ces corrections ne suffisent donc pas à expliquer l'écart de timbre au titre.

La quantification reporte maintenant l'erreur résiduelle de chaque canal vers son échantillon suivant. Six entrées synthétiques signées inférieures à un pas 8 bits conservent leur moyenne sur 256 échantillons, alors qu'un arrondi indépendant les annule. Le résidu est effacé à la saturation, au silence et à l'initialisation. Build et régression mGBA passent, header 0x96/checksum 0xF0 et pile libre de 5 872 octets.

Le prototype séparé d'attaque Q24 reste dans build. Avec le report d'erreur, il produit un signal mesurable avant l'image 120 dans mGBA, mais seulement 2,18 RMS sur la fenêtre 121..180 contre 251,51 pour la référence SNES. Ces niveaux bruts proviennent de deux cores différents. L'attaque Q24 n'est pas intégrée. Le diagnostic montre que la quantification expliquait le silence numérique, mais ne suffit pas à valider le timbre ni la dynamique de l'enveloppe.

Le calcul de hauteur GBA omettait le décalage de −10 demi-tons de `start_note` dans le pilote de référence. Le convertisseur fournit les indices de notes bruts, donc le pilote applique désormais ce décalage aux notes mélodiques et aux percussions. Il rétablit aussi le débordement des indices de note sur 8 bits, du calcul d'octave sur 16 bits et du registre DSP sur 14 bits. Build et régression mGBA passent. ROM de 17 431 956 octets, header 0x96/checksum 0xF0 et pile libre de 5 928 octets. L'écoute comparative et la validation du timbre restent ouvertes.

L'horloge du séquenceur conservait une période nominale de 5,25 ms mais perdait la fraction d'échantillon à chaque tick. Elle attendait donc toujours 96 échantillons. Le compteur signé reporte désormais le dépassement fractionnaire et alterne entre 95 et 96 échantillons. Sur 100 000 ticks, la simulation arithmétique donne 3,717 s de retard avant correction et environ 0,5 ms d'avance après. Le build et la régression mGBA passent. ROM de 17 432 036 octets, header 0x96/checksum 0xF0 et pile IWRAM disponible de 5 928 octets. L'ancien test d'identité PCM ne constitue plus une référence pour les changements intentionnels de cadence et de quantification.

La conversion PCM16 vers le FIFO 8 bits retranchait deux bits de dynamique supplémentaires et arrondissait systématiquement vers le bas. Le mixeur utilise désormais un décalage de 8 bits avec arrondi symétrique et conserve l'échelle de sortie des effets. Sur les images 155 à 900 du titre, la plage mesurée dans les deux tampons passe de −13…12 à −52…48, sans échantillon aux limites dans les deux versions. Le diagnostic de 600 images après l'entrée naturelle dans Field donne −16…15, sans échantillon aux limites. Ces relevés concernent les tampons, pas une comparaison acoustique à la SNES.

Build et régression `test_realgame.py` passent pour ce changement. ROM de 17 432 100 octets, header 0x96/checksum 0xF0, EWRAM libre de 10 972 octets et pile IWRAM disponible de 5 864 octets.

Sur `c470c10`, le diagnostic mGBA mesure 5 563 RMS entre les images 31 et 60 alors que les deux tampons PCM sont encore à zéro à l'image 60. Le DMA démarrait pendant l'initialisation, avant que l'écran titre appelle le mixeur. Le pilote attend désormais que la première moitié soit remplie avant de lancer le DMA et le timer. La régression impose le silence pendant les 60 premières images, puis vérifie la présence d'un signal au titre.

Build et `tools/test_realgame.py` passent. ROM de 17 432 068 octets, header 0x96/checksum 0xF0, EWRAM libre de 10 972 octets et pile IWRAM disponible de 5 896 octets. Ces mesures établissent la correction du bruit au démarrage. La distorsion pendant la lecture et la fidélité à la SNES restent à mesurer.
### Reconstruction Linux depuis c470c10 et correction des entrées

- Moteur `62fd5bc`, cartouche US SHA-1 `de5822f4f2f7a55acb8926d4c0eaa63d5d989312`. Le pack contient **426 sections, 14 334 576 octets**, index identique au dépôt. L'ancien décompte de 420 est obsolète.
- Depuis `native/gba`, lancer `bash tools/build_linux.sh` avec devkitPro (`DEVKITPRO`, `DEVKITARM`, `LIBTONC`, gbafix). `--code-only` réutilise les données converties. Les tests acceptent `MGBA_LIBRETRO` et `SNES9X_LIBRETRO`. Installation testée avec GCC ARM 13.3.Rel1, crt0 devkitPro 1c0c102, libtonc ccc03fa, gbafix 054d507 et newlib nosys. Cette chaîne de substitution diffère de devkitARM Windows.
- Avant correction, 17 425 436 octets. Test général, Leene nord, intro et intégrité SRAM 8/8 réussis. Échec du parcours SRAM dès le menu. Sans touche, `menu_buttons=0x80` ouvrait Équipement. Le stub `touch_point` renvoyait un booléen alors que l'appelant attend une structure. Les stubs utilisent maintenant les déclarations amont. Le test vérifie les écrans 0 et 6 avant écriture.
- Après correction, 17 425 452 octets, en-tête 96/F0, EWRAM 0x0203C51C, IWRAM 0x0300659C, pile disponible 6 500 octets. Tests mGBA réussis pour le jeu, la sauvegarde CTS2 (1 824 octets, CRC 1D212D4A, reprise World, corruption rejetée), Leene nord aux touches (y=299) et l'intro (1 288 images RGB5 identiques de 813 à 2100). À 180/300/540/780, 2 626/179/405/184 pixels différents. Aucun résultat FPGA déduit de ces tests.

### MENU_MAIN, panneau Équipement

Le cadre BG1 de 16 cases et ses huit sprites (six icônes et deux flèches) sont déplacés de 64 pixels vers la gauche sur cet aperçu. La rotation des 24 premières colonnes des lignes 12 à 17 conserve le fond. Vérification visuelle de `sram_01_menu_main.png` et `sram_02_save_screen.png`. Tests général et SRAM réussis, ROM 17 425 644 octets, en-tête 96/F0, EWRAM 0x0203C51C, IWRAM 0x0300659C, pile 6 500 octets. Pas de nouvelle RAM statique.

### Combat et parcours reproductible Linux

La [note d'architecture](ARCHITECTURE.md) explique le rôle des scripts et compare les deux ports. Sur le moteur de Jeff Strutb, la première fenêtre de commandes laisse visibles les deux dernières cases du nom anglais de l'ennemi. Confirmé sur le build Linux de c470c10, capture `att2.png` et valeurs BG2 `E0C6 E0C9` après « Att. ». Le rendu masque ces deux cases quand seule la première fenêtre les chevauche. La seconde commande conserve ses propres caractères. Aucune modification du moteur ni du texte source.

- Reconstruction complète et incrémentale identiques, SHA-256 `b67c9bf5dcf6aa13b54feda3382639ebab0c7728423c1089e22e952c67424ba5`. **17 425 740 octets**, B2=96, BD=F0, EWRAM 0x0203C51C (15 076 libres), IWRAM 0x0300659C (6 500 libres avant la pile).
- Tests réussis sous Linux avec Python 3, mGBA et Snes9x libretro. `test_realgame.py`, `test_sram_integrity.py` (8/8), `test_sram_roundtrip.py` (CTS2, CRC 6FE62283, reprise World et rejet après corruption), `test_title_intro.py --pixels` (1 288 images RGB5 identiques), `test_leene_progress.py --north-gate` (y=296).
- `python3 tools/test_leene_progress.py --canyon` continue la nouvelle partie uniquement avec les touches. Nommage, fontaine, Place 8, pod droit, pendentif, deux captures noires pendant `show_flight`, retour Field en 0x71 et combat naturel. Vérification du libellé et des deux cases `E0FF E0FF` dans `canyon_commands.png` et la VRAM. Timings calibrés sur cette compilation. Ces deux échantillons noirs ne garantissent pas chaque image du tunnel. Adapter ce contrôle quand le tunnel sera dessiné.
- Benchmark original séparé `bench_affine_bg2.py`, table HBlank de 160 lignes en 14 516 cycles mesurés dans mGBA. Les mesures de cycles proviennent de mGBA.

### Robo au dôme de Proto

La ROM Linux `dbba1ad3f212a57de6ef96ccbd02bd41b7c54d73c71ebf27a440f3f3ba906c2e` occupe 17 425 200 octets. En-tête B2=96 et BD=F0. Fin EWRAM 02038C94, soit 29 548 octets libres. Fin des données IWRAM 0300613C, soit 7 620 octets pour la pile. Reconstruction complète et lien incrémental identiques. Les tests `test_realgame.py`, `test_sram_integrity.py` et `test_sram_roundtrip.py` passent. La construction PowerShell a été adaptée et reste à vérifier sous Windows.

Le parcours mGBA part du premier emplacement après le Guardian. Il utilise les touches, sauvegarde par le menu et redémarre entre les étapes. Les durées des commandes sont calées sur cette ROM Linux et ces sauvegardes. Seule la première commande rejoue tout le trajet.

```sh
python3 tools/test_proto.py /chemin/savguardian.sav
python3 tools/test_proto.py /chemin/savdoan.sav --start lab
python3 tools/test_proto.py /chemin/savproto.sav --start proto
python3 tools/test_proto.py /chemin/savrobo.sav --start reload
```

- Arris, scénario 53 à 55. La course respecte le bouton configuré, B par défaut. Attraper le rat avec A sur le trajet remontant, puis maintenir L+R et appuyer sur A au terminal droit. Dans la salle 0xD8, L+R est réservé au code et le raccourci du menu est indisponible. Le test vérifie la passerelle, le centre d’information, le retour après la séquence de Lavos puis la remise de la graine à Doan.
- Labo 32. La GBA affiche la route de profil avec deux motos, les compteurs et les jauges. Le moteur natif gère les collisions, les accélérations et la victoire. La vue ne reproduit pas les rotations de caméra du moteur de bureau. Le résultat de la course reste en mémoire quand la carte réutilise la zone de la scène. Le test exige une victoire puis la sortie est 0xE1.
- Proto 0xE2. Deux combats, réparation, validation du nom Robo avec START. Marle reste au terminal. Le test vérifie le scénario 60, les identifiants 0, 3, 2 (Crono, Robo, Lucca), le recrutement et le nom après redémarrage. La sauvegarde finale se trouve devant le dôme, chapitre *The Factory Ruins*. Marle conserve le nom AAAAA de la sauvegarde initiale. L’usine reste à tester.

#### Mesures sur MiSTer GBA

Chaque valeur correspond à un relevé de compteurs matériels converti en périodes de rafraîchissement. Les diagnostics gardent le rendu et l’audio actifs. Le parcours complet a été vérifié dans mGBA. Les chiffres ci-dessous mesurent des séquences isolées sur FPGA.

| Séquence | Avant | Après | Variation |
|---|---:|---:|---:|
| Pont de Guardia, 90 mises à jour | 151 | 151 | stable |
| Dragon Tank, 90 mises à jour | 378 | 365 | débit +3,6 % |
| Initialisation de la course | 1 807 | 72 | durée −96,0 % |
| Course, 90 mises à jour | 817 | 194 | débit ×4,21 |

Les diagnostics Guardia `00f922745f` et `def982917f` comparent le rendu précédent et le cache des poses complètes de 16×16, avant les changements du labo. Le cache utilise 1 024 octets et conserve la vérification par tuile pour les écritures partielles. Cette mesure ne quantifie pas le combat de Proto.

Les diagnostics de course `36f97e7b15` et `6306798d94` comparent la préparation des deux plans de 512×512 cases et le rendu GBA qui lit la route en ROM. L’ancien rendu omettait les motos. `RACE_BENCH=1 bash tools/build_linux.sh` produit `build/bench_race.gba`. Le diagnostic lance directement la scène, mesure le premier intervalle de boucle puis 90 intervalles après les 24 premières mises à jour de course. Attendre STAGE 00005. Les captures, sauvegardes et ROM restent hors Git.

### Guardian du dôme d’Arris

Build Linux `27b24f6a`, 17 429 168 octets, en-tête B2=96 et BD=F0. Fin EWRAM 02039144 (28 348 octets disponibles), fin des données IWRAM 0300613C (pile de 7 620 octets). Régression `tools/test_realgame.py` réussie. Le test du Dragon Tank avec `--future` revient au monde 2, scénario 51.

Les trois tests suivants utilisent l’emplacement 1 de sauvegardes locales distinctes et les touches de mGBA. Les sauvegardes et captures restent hors Git.

```sh
python3 tools/test_arris.py /chemin/sav2300.sav --lab
python3 tools/test_arris.py /chemin/savarris.sav
python3 tools/test_arris.py /chemin/savguardian.sav --after
```

- Depuis Bangor, traversée des deux secteurs du labo 16 (0xD4 et 0xD5) avec trois combats, puis entrée à Arris (0xD6).
- Depuis la carte devant Arris (CTS2, CRC-32 4931E331), rencontre avec Doan, repos à l’Enertron, sous-sol (0xD8) et poutrelles (0xDD). Dans l’arène 0xDB, le Guardian commence à 1 200 PV et les deux Bits à 200 chacun. Deux régénérations, puis victoire et gain de 1 000 G. Crono est KO à la fin du combat, Lucca a 30 PV et Marle 74.
- Après la victoire, retour par les poutrelles et repos à l’Enertron. Sauvegarde sur le point du dôme (CTS2, CRC-32 B43A5FAF). La reprise à froid permet de retraverser l’arène vide et d’accéder à la réserve (0x158).

Le panneau bas cachait les trois héros. Pour le Guardian (ennemi 0xD4), le rendu décale le décor et remonte les sprites par combattant, avec leurs marqueurs et mains de ciblage. Le moteur conserve ses positions de combat. Le test contrôle les quatre entrées OAM de chaque héros et les quatre coins du marqueur dans la zone de 240 × 112. Les effets isolés restent positionnés approximativement.

#### Mesures du rendu de combat

Sur le diagnostic du Dragon Tank, chaque étape cumule les modifications des lignes précédentes. Les chiffres indiquent le nombre de VBlank écoulés pour 90 intervalles entre lectures de la manette. Le pont reste à 151 VBlank.

| Étape | mGBA | MiSTer GBA |
|---|---:|---:|
| Référence `32363fdd` | 483 | 483 |
| Copie groupée des lignes de fenêtres | 465 | — |
| DMA3 16 bits pour les palettes OBJ et l’effacement derrière le panneau | 455 | — |
| Élimination des sprites masqués avant la copie | 373 | — |
| Mise à jour groupée des palettes du fond, `be76f92d` | 367 | 367 |
| Avec le cadrage du Guardian, `00f92274` | 378 | 378 |

Le diagnostic final passe de 11,13 à 14,22 mises à jour/s (+27,8 %). Le résultat intermédiaire de 14,65 ne décrit pas la ROM finale. Les trois diagnostics FPGA atteignent le stade 5. Cartouches temporaires supprimées, retour au menu, version permanente inchangée.

Pour le Guardian, comparaison sous mGBA des ROM jouables `411a5e55` et `27b24f6a`, sur les 90 premiers intervalles du compteur `battle_screen.frames` après la séquence de `approach`, sans nouvelle touche. Les 651 VBlank passent à 345 (8,26 à 15,58 Hz), avec un 95ᵉ percentile de 15 puis 6 VBlank. La cadence varie suivant l’animation. Ces résultats ne couvrent pas tout le combat. Les séries de terrain repos, marche et place passent de 54,46 / 57,19 / 37,86 Hz à 54,46 / 57,93 / 37,23 Hz. Le trajet d’Arris et la victoire sont vérifiés en émulation uniquement. Aucun changement audio.

### Performances du Dragon Tank

La ROM jouable `411a5e55` garde en EWRAM la référence de la tuile ROM et son orientation pour chaque emplacement OBJ de combat. Les écritures et effacements invalident les entrées concernées. En phase `STAGE_WHOLE`, le rendu garde la luminosité, la sélection de la couche des effets et les appels Field. Il évite de produire les tables SNES par ligne que le moteur GBA ignore. Les phases d’entrée et de sortie conservent le chemin natif. Les effets SNES par ligne restent à porter.

| Mesure mGBA | Avant | Cache seul | Cache et rendu simplifié |
|---|---:|---:|---:|
| Diagnostic, 90 intervalles sur le pont | 151 VBlank | 151 | 151 |
| Diagnostic, 90 intervalles contre le Dragon Tank | 1 582 VBlank | 1 218 | 483 |
| ROM jouable, 90 intervalles du compteur de combat | 1 618 VBlank | — | 484 |

Dans la ROM jouable, après 350 VBlank sans saisie depuis la capture initiale du combat, la cadence passe de 3,32 à 11,11 mises à jour/s. Le 95ᵉ percentile passe de 21 à 8 VBlank. Les trois séries de `tools/bench_field.py` donnent 54,46 / 57,19 / 36,72 Hz sur `229d2f6f` et 54,46 / 57,19 / 37,86 Hz sur `411a5e55` (repos, marche, place). Le parcours en forêt prend désormais son virage à x = 150 pour éviter de manquer le combat après un changement de cadence.

Pour générer le diagnostic autonome sous Linux, utiliser la sauvegarde du bureau du superviseur en emplacement 1. La cartouche `build/bench_guardia.gba` contient une copie privée de cet emplacement. La conserver hors Git. Les temporisateurs 2 et 3 mesurent les intervalles entre lectures des touches, avec le son actif. Seul le résultat `STAGE 00005` valide les deux séquences. Convertir en Hz en multipliant 90 par 59,7275 puis en divisant par le nombre de VBlank affiché.

```sh
GUARDIA_SAVE=/chemin/vers/savdragontank.sav bash tools/build_linux.sh
```

**Mesure MiSTer, cœur GBA.** Les diagnostics temporaires de référence `7db673f7` et optimisé `32363fdd` affichent tous deux le stade 5. Le pont reste à 151 VBlank et le combat passe de 1 582 à 483 VBlank, soit de 3,40 à 11,13 Hz (×3,28). Ces valeurs mesurent la boucle de jeu pendant le début du combat. La victoire complète et la fuite ont été vérifiées sous mGBA. Pas de validation à l’oreille.

### Fuite de Guardia et arrivée en 2300 AD

```sh
python3 tools/test_dragon_tank.py /chemin/vers/savdragontank.sav --future
```

La ROM `411a5e55` occupe 17 428 512 octets. L’en-tête est valide, il reste 28 348 octets d’EWRAM et 7 620 octets pour la pile IWRAM. La régression `tools/test_realgame.py` passe. Le parcours de la fête au bureau reste un test séparé. Il attend désormais l’entrée en combat du garde avant de contrôler la position des sprites.

Depuis la sauvegarde du bureau, le Dragon Tank tombe avec 74 PV pour Crono et 73 pour Lucca. Le test vérifie les 500 G et le retour du contrôle. Après les trois escaliers à gauche, les gardes donnent l’alarme dans le château (0x15). Marle rejoint le groupe, qui atteint la forêt (0x13, scénario 48), la clairière (0x14, scénario 51), le tunnel puis le dôme de Bangor (0xD0). Après le dernier dialogue, descendre directement. Une pression de plus sur A peut réactiver le portail. La sortie mène au monde 2 en état libre.

Vérification complémentaire sous mGBA, via L+R et l’emplacement 1 du menu. Reprise à froid de « Beyond the Ruins » sur le monde 2, scénario 51. La sauvegarde locale `sav2300.sav` contient un bloc CTS2 de 1 824 octets, CRC-32 `54192931`. Les noms personnalisés issus des tests précédents sont conservés.

Sur MiSTer, une troisième cartouche temporaire (`1eac5e0c`) charge une copie de cet emplacement au démarrage et maintient droite pendant 25 lectures de la manette à partir de la 450ᵉ. Les captures montrent la carte du futur, puis le groupe aligné vers la droite après le déplacement. Ce test utilise la copie embarquée, sans vérifier le stockage SRAM physique. Le MiSTer est revenu au menu. La ROM permanente `CTGBA.gba` reste `2e66268d`.

### Évasion et Dragon Tank

La route attend l’intervention de Lucca, traverse le couloir supérieur et rejoint le bureau du superviseur après les boucliers bleus. Les deux tests utilisent les touches de mGBA et des sauvegardes locales au format CTS2, emplacement 1.

```sh
python3 tools/test_guardia_trial.py /chemin/vers/sav1000marle.sav --escape
python3 tools/test_dragon_tank.py /chemin/vers/savdragontank.sav
```

Le second test repart du point de sauvegarde du bureau, carte `0x1D`, scénario 46. Crono et Lucca sont au niveau 6 avec 135 et 127 PV. La stratégie vise la tête (600 PV), puis les roues (208 PV) et enfin le corps (266 PV). Les Mid Tonics prennent le relais des Toniques après la destruction de la tête.

**Affichage.** Dans le couloir, le cadrage suit la formation de départ et remonte les sprites et les décors de 19 pixels. Sur le pont, le décalage tient compte de la position de Lucca et des six lignes de commandes. Le ciel reste centré sur sa propre couche. Au retour sur le terrain, la caméra se décale de 48 pixels vers l’épave pendant la scène.

**Sprites.** Un morceau de 16×16 déjà converti en quatre tuiles contiguës occupe une entrée OAM en mode 1D. Les tuiles OBJ 0 à 511 accueillent la liste affichée, les effets gardent la seconde moitié. Avant correction, le char seul saturait les 128 entrées. Le test vérifie les 32 morceaux du char et les quatre de chaque héros à l’ouverture, soit 40 entrées pour les trois personnages. Les effets au format SNES conservent leurs décalages de tuiles.

**Sauvegarde.** Le point est à (216, 175). Sauvegarder après les soins avec huit Toniques en première position du sac de combat et cinq Mid Tonics en cinquième. La sauvegarde de test locale a pour SHA-256 `b2574908dfb358efb06108fc0d6795d0921469206313e4ba41472aeea1df6e62`. Aucun fichier de jeu ou de sauvegarde ajouté au dépôt.

**Validation mGBA, ROM `229d2f6f`.** Deux parcours aux touches, sans modification de la mémoire du jeu. Le premier va de la fête au bureau du superviseur. Le second repart à froid de la sauvegarde du bureau, détruit les trois éléments du Dragon Tank, vérifie le gain de 500 G et retrouve le contrôle sur le pont `0x1C`. À la destruction du corps, Crono a 115 PV et Lucca 109 PV. La version installée sur le MiSTer reste `2e66268d`.

Compilation Linux, SHA-256 `229d2f6f6f94e935a9c34fb3483c6eadbaf1359c2e9ffba0d6a50b9db44fa9c8`, 17 428 256 octets. `test_realgame.py` réussi, en-tête `0xB2=0x96`, complément `0xBD=0xF0`, EWRAM jusqu’à `0x02038944` (30 396 octets libres), IWRAM jusqu’à `0x0300613C` (7 620 octets pour la pile). Contrôle visuel des captures du couloir, des boucliers, du début et de la fin du combat et du pont. La sauvegarde du bureau a été créée en jeu pendant la mise au point, avant le dernier ajustement de caméra. La suite au-delà du pont reste à vérifier.

### Procès de Crono et prison de Guardia

La version du MiSTer est `2e66268d` (`CTGBA.gba`). Le correctif suivant est local, testé sous mGBA. Au retour des témoignages, des tuiles de la salle d’audience apparaissaient avec le défilement du décor précédent. La GBA masque désormais les transferts dès la prise de contrôle par le terrain, même entre deux cartes du même moteur. Elle applique `picture.off` et `picture.brightness` après la mise à jour vidéo.

Sur la version précédente, trois instantanés montrent des décalages horizontaux de 384, 248 et 360 px avec `BLDY=0` pour une carte de 256 px. Le test échantillonne la transition après chaque appui et vérifie que l’écran est noir lorsque le décalage dépasse les 16 px disponibles. Il ne couvre pas toutes les images du fondu.

ROM locale `b3accd25566edfbeba238c820534e0cf5932a42edc9417c68e767573f9b6a241`, 17 428 016 octets. En-tête `96/F0`, EWRAM libre 30 396 octets, pile disponible 7 620 octets. Sur les cinq départs du bilan ci-dessous, les empreintes des trajets, du défilement et des décors restent identiques. Mesures avant → après en mises à jour par seconde, avec p95 inchangé dans chaque scène.

| Scène | 2e66268d | b3accd25 | p95 en VBlank |
|---|---:|---:|---:|
| Dialogue maison | 54,46 | 54,46 | 2 |
| Marche maison | 57,68 | 57,43 | 1 |
| Fête | 36,92 | 37,54 | 2 |

Avec la SRAM locale du retour de Marle devant la fête (emplacement 1, scénario 39), lancer `python3 tools/test_guardia_trial.py /chemin/vers/sav1000marle.sav` après compilation. Le test utilise uniquement les commandes du jeu après chargement de la SRAM. Il traverse la forêt, gagne le combat contre les Hetake, suit l’arrestation et le procès, puis vérifie la reprise du contrôle dans la cellule (carte `0x47`, scénario 45). Six échantillons de transfert vers le tribunal sont restés noirs sur la ROM `b3accd25`. L’évasion reste à tester.

### Bilan des optimisations nocturnes

ROM retenue `2e66268d`. Mesures mGBA en mises à jour du jeu par seconde, cinq départs identiques sur les deux ROM. Le dialogue et la fête utilisent les délais 0, 5, 10, 15 et 20 VBlank. En marche dans la maison, les délais sont 0, 1, 2, 3 et 5 pour éviter une collision avec un personnage. La référence a été remesurée au délai 3, ce qui explique la différence avec les anciennes séries.

| Scène | 3c933a00 | 2e66268d | Gain | p95 en VBlank |
|---|---:|---:|---:|---:|
| Dialogue maison | 29,86 | 54,46 | +82,4 % | 2 → 2 |
| Marche maison | 44,80 | 57,68 | +28,8 % | 2 → 1 |
| Fête de Leene | 26,77 | 36,92 | +37,9 % | 3 → 2 |

Les durées passent de 3 000 à 1 645 VBlank pour 1 500 mises à jour en dialogue, de 300 à 233 puis de 502 à 364 pour les deux marches de 225 mises à jour. Les positions, le défilement et les cartes concordent. Les 99 096 contrôles des tuiles OBJ de la ROM finale passent. À la fête, dix mises à jour sur 225 prennent encore trois rafraîchissements.

- Le parcours depuis le titre passe les deux menus de nom, le tunnel et la victoire au canyon avec 61 PV au retour au terrain.
- Depuis une copie de `savyakra.sav`, le test vise la porte à x=128, observe le début du combat à 920 PV et lit la commande et la cible après chaque pression. Il suit aussi le stock de Toniques pour espacer les soins. Chaque itération envoie désormais une seule touche, y compris pour le sac. La limite de sécurité passe à 2 400 pressions. Victoire à 0 PV pour Yakra, groupe à 73/0/94 PV, quatre Toniques utilisés dont un soin de 59 à 109 PV, retour sur la carte et gain de 600 G.
- Deux reprises indépendantes confirment les retrouvailles à Guardia et le retour de Marle en 1000 AD après deux combats. Le scénario atteint 39, avec Crono et Marle à la fête. Ces reprises ne prouvent pas un parcours continu depuis le titre.
- Contrôles de l’horloge audio, de la SRAM et des images du titre réussis en émulation. La vérification sur FPGA et l’écoute sur le MiSTer restent à faire.

La reconstruction Linux à froid depuis une extraction propre du commit 929ec14 produit une ROM identique octet par octet. Le banc de mesure s’exécute après compilation avec `python3 tools/bench_field.py build/ct_gba_realgame --series`. Les résultats détaillés des variantes et la limite du test de porte figurent ci-dessous.

### Synchronisation du titre

Le retrait de 18 Kio de mémoire à initialiser a avancé le début de l’animation d’un rafraîchissement dans mGBA. La première phase apparaît à l’image 155 sur 3c933a00 et 62bbb0b9, puis à 154 sur 7859c068 et 9b1790e8. L’attente initiale portée de 122 à 123 VBlank rétablit l’image 155 sur 2e66268d.

ROM Linux de 17 427 984 octets, SHA-256 `2e66268dc77b0e6fd9f5850eac29962d1e1d3690322c90034fc7dd18c2f31771`, B2=96 et BD=F0. EWRAM libre 30 396 octets, marge IWRAM 7 620 octets. `tools/test_title_intro.py --pixels` confirme 1 946 phases sans décalage et 1 288 images consécutives identiques en RGB5 avec le graphisme de référence activé par Select. La police lisible par défaut passe son test séparé, ainsi que l’entrée dans le jeu après la démo. realgame, audio_clock et sram_roundtrip réussis. Cadences mGBA inchangées à 54,46 / 57,68 / 36,92 mises à jour/s, p95 de 2 / 1 / 2 VBlank.

### Ouverture des menus

Avant le premier envoi de l’image, la préparation du menu réutilisait déjà les tuiles visibles du terrain. Le changement de moteur d’affichage applique désormais le niveau noir initial de MenuTransfersReset avant le chargement. Le fondu du jeu reprend ensuite la main, sans ajouter d’attente.

Sur mGBA, le parcours de diagnostic par pressions de A espacées de 51 VBlank reproduisait des tuiles roses de +27 à +111 inclus sur 7859c068. Sur 9b1790e8, le chargement reste noir et les premières lettres apparaissent toujours à +122, environ deux secondes après l’entrée. Les images du fondu de +122 à +159 sont identiques. Le test par commandes `python3 tools/test_leene_progress.py --canyon` contrôle les deux saisies de nom, le chargement masqué, la fin du fondu et 180 changements de tampon audio consécutifs pour chacune. Avec ce rythme de touches, le premier affichage se fait à +121 pour Lucca et +122 pour Marle. Le contrôle échoue sur la ROM précédente dès +1.

La ROM Linux de 17 427 984 octets a pour SHA-256 `9b1790e8cf44868d06d580980059e2147a08d1e42d225401e8a85465636d3a90`. B2=96, BD=F0. Fin EWRAM 02038944 (30 396 octets disponibles), fin IWRAM 0300613C (7 620 octets jusqu’à la pile). Tests realgame, audio_clock et sram_roundtrip réussis. Les cinq départs donnent les mêmes durées que 7859c068, soit 54,46 / 57,68 / 36,92 mises à jour/s, p95 de 2 / 1 / 2 VBlank. Les 99 096 contrôles de tuiles OBJ passent. Aucune mesure sur MiSTer.

Le parcours depuis le titre passe par le tunnel, gagne le premier combat et retrouve le terrain avec 61 PV. Le menu principal, les écrans de sauvegarde et la reprise sur la carte du monde passent le test SRAM.

#### Reprises CTS2 après accélération du terrain

Sur 9b1790e8, les durées fixes de marche faisaient dépasser plusieurs embranchements. Le test `tools/test_marle_return.py` relâche les directions à des coordonnées précises dans les couloirs et aux échelles. Les contrôles sur le groupe et le scénario sont conservés.

- Depuis une copie de `savafteryakra.sav`, la montée vers la chambre 0x7A, la visibilité de Marle dans la moitié haute et sa réintégration dans le groupe 1/3/2 sont vérifiées. Le scénario atteint 33.
- Depuis une copie distincte de `savcanyonback.sav` avec `--canyon`, les deux combats, le portail, le tunnel et le retour à la fête en 1000 AD passent. Après le départ de Lucca, le scénario atteint 39 et le groupe vaut 3/4/255.
- Diagnostic séparé depuis un état intermédiaire de cette ROM après le second combat. À défilement constant (0, 23), le coffre du canyon en colonne 6, ligne 5 passe de 01FE à 01FF. Les quatre cellules vidéo changent aux décalages 664, 666, 728 et 730 du bloc 28. Le dialogue confirme un Tonique. La porte de la chambre n’a pas donné de changement mesurable lors de l’essai séparé.

### Mesures du rendu direct

Les essais isolés partent de 62bbb0b9. Avec le cache des palettes et le masquage limité aux emplacements OAM libérés (8a3aac5f), le dialogue atteint 53,68 mises à jour/s, la marche 55,99 et la fête 29,15 (+1,7 %). Le départ à 10 VBlank bloque en marche. En le remplaçant par 3 sur les deux ROM, les parcours concordent. La suppression de la division du nombre de poses (b46f3f8f) reproduit exactement les durées initiales sur les trois scènes. Ces deux changements ont été écartés.

En plaçant les deux routines de rendu en IWRAM (370d65ac), on mesure 54,30 / 59,20 / 30,00 mises à jour/s, avec 5 620 octets jusqu’à la pile. Ce test isolé a également nécessité un départ à 3 au lieu de 10 VBlank en marche. Les cinq délais communs pour la marche sont désormais 0, 1, 2, 3 et 5. Les autres scènes gardent 0, 5, 10, 15 et 20. Le profil de la fête sur b46f3f8f a relevé 12 échantillons sur 94 dans la construction de la liste logicielle, dont cinq dans memset appelé par add_object. Ces observations à phase fixe servent à cibler les essais.

La variante 7859c068 supprime la construction de la liste inutilisée. Le test différentiel sur PC confirme la synchronisation des tampons des objets dans 5 002 configurations. Le tableau field_sprites disparaît de l’ELF et libère 18 432 octets. ROM de 17 427 952 octets, en-tête B2=96 et BD=F0, SHA-256 `7859c0680e0943c47520c814fec9bc6c0880720a5c38268d86cae80e7ea5607d`. Fin EWRAM 02038944 (30 396 octets libres), fin IWRAM 0300613C (7 620 octets jusqu’à la pile).

| mGBA, cinq départs | 62bbb0b9 | 7859c068 | Gain | p95 en VBlank avant → après |
|---|---:|---:|---:|---:|
| Dialogue maison | 53,97 | 54,46 | +0,9 % | 2 → 2 |
| Marche maison | 55,99 | 57,68 | +3,0 % | 2 → 1 |
| Fête de Leene | 28,65 | 36,92 | +28,8 % | 3 → 2 |

Cadences en mises à jour/s, avec 1 645, 233 et 364 VBlank pour respectivement 1 500, 225 et 225 mises à jour. À la fête, 10 mises à jour sur 225 prennent encore trois rafraîchissements. Les positions, le défilement et les cartes concordent. Les 99 096 contrôles de tuiles OBJ passent. Les empreintes RGB et OBJ peuvent varier avec les animations. Les tests realgame, audio_clock et sram_roundtrip passent. Aucun essai FPGA.

Depuis le titre, le parcours par commandes passe par la fête, le tunnel et la victoire au canyon, puis revient au terrain avec 61 PV. Les captures du trajet ont été contrôlées. La transition du menu de saisie du nom reste à traiter.

### Défilement par bandes

ROM Linux `62bbb0b9`, 17 428 704 octets, B2=96 et BD=F0. SHA-256 `62bbb0b949b633259567cbe99ba5f3660d67aef000c83074a9fff02ce5f65177`. Fin EWRAM 0203D144 (11 964 octets disponibles), IWRAM 0300613C (7 620 octets jusqu'à __sp_usr). La reconstruction à froid de 3c933a00 a reproduit la ROM de départ octet pour octet.

| Mesure mGBA, cinq essais | Avant | Après | Gain | Médiane / p95 après, en VBlank |
|---|---:|---:|---:|---:|
| Dialogue maison | 29,86 | 53,97 | +80,7 % | 1 / 2 |
| Marche maison | 44,50 | 55,99 | +25,8 % | 1 / 2 |
| Marche fête | 26,77 | 28,65 | +7,0 % | 2 / 3 |

Cadences en mises à jour/s. Mesures avec `tools/bench_field.py --series`. Pour la marche à la maison, les départs à 15 et 20 VBlank se heurtent à un personnage sur la variante. Les mesures comparées utilisent donc 0, 1, 2, 5 et 10 VBlank sur les deux ROM. Les deux autres scénarios gardent 0, 5, 10, 15 et 20. Les positions, le défilement et les cartes concordent. Les 87 320 contrôles OBJ passent, les empreintes des animations varient. Le test sur PC valide 158 112 cas géométriques. Les tests realgame, audio_clock et sram_roundtrip passent. Aucune mesure FPGA.

Depuis le titre, le parcours par commandes traverse le tunnel, gagne le premier combat du canyon et revient au terrain avec 61 PV. Les captures de la maison, de la fête et du canyon ont été contrôlées. Restent à isoler les modifications de décor à caméra fixe et le retour de menu.

### Sprites du terrain sur GBA

ROM Linux `3c933a00`, 17 428 448 octets (−208), B2=96 et BD=F0. SHA-256 `3c933a004a5f9281395cce6cd2d22534c09d942ae7245c264ec3bfa39972a0b6`. Fin EWRAM 0203D124 (11 996 octets libres) et fin IWRAM 0300613C (7 620 octets jusqu'à __sp_usr). Le terrain utilise ses tuiles, ses palettes et son OAM directs. La redirection de FieldSpritesShow supprime une seconde préparation inutilisée. [Détails et protocole](ARCHITECTURE.md#publication-des-sprites-du-terrain).

Comparaison mGBA avec 0851eff5 sur cinq départs décalés de 0, 5, 10, 15 et 20 VBlank. Les deux ROM ont été remesurées avec les mêmes délais.

| Scène | VBlank avant → après | Mises à jour/s avant → après | Gain |
|---|---:|---:|---:|
| Dialogue maison, 1 500 mises à jour | 3 160 → 3 000 | 28,35 → 29,86 | +5,3 % |
| Marche maison, 225 pas | 460 → 302 | 29,21 → 44,50 | +52,3 % |
| Marche fête, 225 pas | 676 → 502 | 19,88 → 26,77 | +34,7 % |

Positions, défilement et cartes concordent. Les 88 712 contrôles de tuiles OBJ de la nouvelle ROM passent. Les empreintes RGB et OBJ peuvent varier, notamment avec les animations. Tests realgame, audio_clock et sram_roundtrip réussis. Pas de mesure sur FPGA. Voir le [plan d’optimisation proposé](PLAN_OPTIMISATION.md).
Le parcours test_leene_progress.py --canyon depuis le titre aux touches seules passe après adaptation de la rencontre avec Marle. Tunnel, premier combat et retour sur le terrain à 61 PV vérifiés. Après nettoyage, build ne contient que ct_gba_realgame.gba. Pour restaurer les fichiers de test, effectuer une compilation complète sans --code-only. Sur le poste local, source ../../../ctgba-local/linux-env.sh prépare le compilateur. Les sauvegardes sont dans ../../../ctgba-local/sauvegardes/.

### Lignes des dialogues

ROM Linux `0851eff5`, 17 428 656 octets (−304), B2=96 et BD=F0. SHA-256 `0851eff508806b230375e2d82e0c6263a8b55758213d7c711de3f3af2e4c013f`. EWRAM 0203D124 (11 996 octets libres) et IWRAM 0300613C (7 620 octets jusqu'à __sp_usr) inchangées. Le compilateur élimine la copie du tampon de lignes sur lui-même dans `middle_of`, uniquement pour field/screen_lines.c. [Méthode et reproduction](ARCHITECTURE.md#lignes-des-dialogues-sur-gba).

Cadences mGBA cumulées sur cinq départs décalés de 0, 15, 30, 45 et 60 VBlank. La référence est 476f4e11. Mesures du moteur complet, sans extrapolation au FPGA.

| Séquence | VBlank avant → après | Mises à jour/s avant → après | Variation |
|---|---:|---:|---:|
| Dialogue, 5 × 300 mises à jour | 5 104 → 3 160 | 17,55 → 28,35 | +61,5 % |
| Marche maison, 5 × 45 | 452 → 461 | 29,73 → 29,15 | −2,0 % |
| Marche fête, 5 × 45 | 696 → 685 | 19,31 → 19,62 | +1,6 % |

Les positions, le défilement et les cartes concordent. Les empreintes RGB et OBJ peuvent varier. Les 87 000 comparaisons de tuiles en cache passent sur cette ROM. Le test différentiel sur PC valide 1 968 configurations du tampon partagé. Tests realgame, audio_clock et sram_roundtrip réussis. Le contrôle de la seconde page attend désormais la fin de l'écriture. Un affichage transitoire de tuiles parasites à l'ouverture du menu de nom est reproductible sur les deux versions (même image 27 après installation de MenuFrameWork). Il reste à corriger séparément.
Le parcours test_leene_progress.py --canyon depuis le titre aux touches seules passe avec 61 PV après la victoire. Le test vérifie explicitement le dialogue près de la fontaine.

### Tri des sprites du terrain

Version Linux `476f4e11`, 17 428 960 octets, B2=96 et BD=F0. SHA-256 `476f4e11bf98442d2dd4b7c6493a7ef215090a5cb54827b7d4c9dae1bc1bb5e7`. Fin EWRAM 0203D124 et fin IWRAM 0300613C inchangées. Le tableau temporaire de lignes prend 128 octets sur la pile. L'espace entre les données et __sp_usr reste de 7 620 octets.

`SpriteListBuild` repère les têtes de liste parmi les 64 objets et trie les lignes occupées. Chaque profondeur suit les liens natifs de la ligne. Le test différentiel sur PC vérifie 5 002 configurations, dont une liste vide, des objets sur la même ligne et une liste saturée. Dans mGBA, `tools/bench_field.py` mesure dans la maison de Crono 300 mises à jour en 1 019 VBlank contre 1 509 sur 1a44b352 (11,87 à 17,58 Hz, +48,1 %). En marchant, 45 mises à jour prennent 90 VBlank contre 150 (17,92 à 29,86 Hz, +66,7 %). Positions, défilement et cartes concordent. Les 16 560 comparaisons des tuiles en cache passent. Les empreintes RGB et OBJ varient. À la fête de Leene, la marche vers le nord (--square) passe de 196 à 138 VBlank pour 45 mises à jour (13,71 à 19,48 Hz, +42,0 %). Les 824 vérifications supplémentaires de tuiles passent. Ces mesures en émulation dépendent de la scène.

Tests realgame, audio_clock et sram_roundtrip réussis.
Le parcours test_leene_progress.py --canyon passe depuis le titre aux touches seules, jusqu’au retour au terrain à 61 PV après le premier combat. Les directions sensibles à la cadence utilisent les coordonnées de Crono pour relâcher la touche.

### Caches des décors et des sprites

Version Linux `1a44b352`, 17 428 848 octets, B2=96 et BD=F0. SHA-256 `1a44b3525dd786879969834d8cb1ad5387af7cb8d025aad1539b610fbc829d55`. Fin EWRAM 0203D124 (11 996 octets disponibles), fin IWRAM 0300613C (7 620 octets jusqu'à __sp_usr). Coût des caches de 3 072 octets en EWRAM. Aucun ajout de bibliothèque.

Dans la maison de Crono, `python3 tools/bench_field.py build/ct_gba_realgame` mesure 11,87 mises à jour par seconde pendant le dialogue (+43,3 %) et 17,92 en marchant (+63,3 %) dans mGBA par rapport à 5bc5c383. Les positions et les cartes concordent. Les 16 560 comparaisons des tuiles OBJ en cache avec la ROM passent. Les images RGB varient avec les animations. Voir [mesures et limites](ARCHITECTURE.md#caches-du-terrain-dans-1a44b352). Pas de mesure FPGA.

Les deux variantes passent test_realgame.py. Sur 1a44b352, test_audio_clock.py et test_sram_roundtrip.py passent aussi. Le parcours de la fête utilise désormais des coordonnées pour relâcher les directions aux points sensibles à la vitesse.
Le parcours test_leene_progress.py --canyon depuis le démarrage passe aux touches seules, avec nomination de Marle, tunnel, premier combat et retour au terrain à 61 PV.

### Audio et fondus sur MiSTer

Version Linux `5bc5c383`, 17 428 528 octets, B2=96 et BD=F0. Fin EWRAM 0203C524 (15 068 octets libres), fin IWRAM 0300613C (7 620 octets jusqu'à __sp_usr). SHA-256 `5bc5c3831564b521c03f2657d2721200bad80523688b7e365e14236f669fc5d8`. Copie vérifiée sur MiSTer sous `Games/GBA/CTGBA_Audio_5bc5c383.gba`, sans relancer le cœur. Écoute sur FPGA encore à faire au démarrage et en Nouvelle partie.

Le mixage suit VCOUNT ligne 0, avec réarmement DMA1/2 en VBlank et 304 échantillons par canal par image (304 × 924 cycles). Le pilote attend la première page prête. Le réglage du gain modifie le PCM, les anciennes empreintes ne servent plus de référence. Les crédits natifs passent du noir au blanc puis au noir en 16 images par fondu.

mGBA valide `test_audio_clock.py` (60 images silencieuses puis contrôle de 1 080 alternances entre titre et maison), realgame, SRAM integrity et roundtrip, titre --pixels (1 288 images en mode original) et luminosité des crédits natifs. Les délais des commandes de test ont été recalés pour le trajet `test_leene_progress.py --canyon`, réussi jusqu'au retour au terrain à 61 PV. Sauvegarde « We're Back! » rechargée en 1000 AD à 4 548 G. Le retour complet de Marle avait été joué sur une version précédente.

### Lisibilité de l’intro sur GBA

Le titre affiche en 7×11 les trois lignes de crédits, la mention finale et le menu. Maintenir Select au démarrage rappelle le lettrage original pour l'audit SNES. Les dialogues utilisent trois lignes de pixels supplémentaires sans modifier les avances. Versions Linux 6cd4b2c5 puis 847b6a6c, respectivement 17 427 664 et 17 428 256 octets, B2=96 et BD=F0, EWRAM 0203C524, IWRAM 0300615C. realgame, SRAM integrity, roundtrip et test_title_intro.py --pixels réussis (1 288 images RGB5 en mode original et test distinct des crédits natifs sur 847b6a6c). Retour de Marle et chambre revérifiés sur 6cd4b2c5. Le parcours --canyon aller aux délais fixes s'arrête avant le nom de Marle, dialogue encore en cours ou approche décalée. Aucune entrée forcée. Copie 847b6a6c lancée sur MiSTer, texte validé par le joueur, bruit audio confirmé au démarrage et en Nouvelle partie.

### Retour de Marle en 1000 AD

Sur le build Linux d3b9e71ce7d9c370da76251192fd12a1bb9881fe73905efe39420f3147154eaf, 17 427 448 octets, en-tête B2=96 et BD=F0, EWRAM 0203C524 (15 068 libres), IWRAM 0300615C (7 588 libres). realgame, SRAM integrity, roundtrip et Leene --canyon réussis. `python3 tools/test_marle_return.py --canyon build/savcanyonback.sav` réussi. Démarrage à froid et touches seules, deux rencontres en 0x70, portail 0x71, show_flight puis téléporteur en 0x08. Les dialogues des deux scènes cadrent le groupe dans la moitié supérieure (mc3.png et mc4.png). Après le départ de Lucca, story[0] = 39, groupe Crono et Marle. Suite aux touches par 0x1B7 et 0x05, puis World 0 et sauvegarde « We're Back! » devant la fête. Redémarrage à froid contrôlé avec build/sav1000marle.sav, CRC 7C7DAC1F, 4 548 G et 5 Toniques, mc9.png. Pas de diagnostic forcé. Copie MiSTer CTGBA_Marle_d3b9e71c.gba vérifiée par SHA-256, sans changer le cœur actif.

### Réapparition de Marle à Guardia

Depuis build/savafteryakra.sav, CONTINUER à froid, château 0x78, escaliers 0x1D4 et chambre 0x7A. Approche par le sud, Crono à y=770 et Marle à y=687. Le cadrage sur le seul héros la coupait entièrement (mr12.png). Pendant la scène, le rendu suit Marle si elle agit séparément au-dessus de Crono. Vérification des deux approches ma2.png et ma2b.png. Test reproductible avec `python3 tools/test_marle_return.py build/savafteryakra.sav`, lecture des sprites OAM, indicateur de scénario 28 → 33 et groupe 1/3/2. Retour par la forêt, sauvegarde devant le canyon build/savcanyonback.sav, CRC 3ACF2661. Parcours aux touches, sans écriture de progression.

Build Linux 17 427 320 octets, SHA-256 9c1ad022b488b7db5e41d12abd70e9b94659b10d6f8123371486a85c07c3a983, B2=96 et BD=F0. EWRAM 0203C524 (15 068 libres), IWRAM 0300615C (7 588 libres). realgame, SRAM integrity, roundtrip et Leene --canyon réussis. Deux victoires en 0x70, portail en 0x71 et retour en 0x08. Le dialogue masque Marle et Lucca dans ma36.png. Aucun diagnostic forcé.

### Victoire contre Yakra

**Compilation Linux.** ROM locale `build/ct_gba_realgame.gba`, 17 427 192 octets sur 32 Mio, SHA-256 `19234340dd20b00743c9f2a04e23ea10fa8acd4d8049f9c2aae0f68396b72ce6`. En-tête B2=96 et BD=F0. EWRAM 0x0203C524 (15 068 octets libres), IWRAM 0x0300615C (7 588 octets avant le haut de pile). L'édition de liens utilise aussi `--wrap=BattleGiveBackPoints` sous PowerShell, sans exécution Windows ici.

**Soins en combat.** Dans la salle de Yakra, le même Tonique faisait passer Lucca de 63 à 64 PV en combat, contre un gain de 50 dans le sac. Pour les objets qui rendent une quantité fixe de PV, la couche GBA applique le produit des champs strength et amount sans le diviser par 50. La résolution des cibles, les animations, le plafond de PV et les autres types de soins restent au moteur. Gain constaté de 63 à 113 PV. Premier succès sur la version intermédiaire 8bdff034, 20/28/65 PV, 6 Toniques restants.

**Disparition du boss.** Le chargement de l'effet écrasait les 256 glyphes du panneau dans le bloc graphique 2. La tuile vide 255 commençait par 33 33 22 22 (capture locale zv0.png). La GBA réserve ces emplacements à la police et écarte les écritures de la carte d'effets que le portage ne dessine pas. L'effet plein écran SNES reste à porter.

**Vérifications intermédiaires.** Linux 8bdff034 puis d45f5d36, 17 426 968 octets chacun, même en-tête et mêmes bornes mémoire que ci-dessus. realgame, roundtrip, integrity et Leene --canyon réussis sur les deux versions. Sur d45f5d36, la police est intacte, mais le panneau devient partiellement transparent pendant son effacement (zhflash.png). Le rendu conserve désormais les six lignes et le séparateur pendant la mise à jour. Après la victoire, le moteur conserve l'objet de grande taille, même quand le combat le déclare invisible. Le rendu GBA ignore ce sprite uniquement au retour victorieux en 0xC6 si le premier ennemi est Yakra (0x90) et que son indicateur seen est faux.

**Reproduction locale.** Depuis native/gba avec le core mGBA et le couple ROM/ELF correspondant, lancer `python3 tools/test_yakra.py build/savyakra.sav`. Il faut la sauvegarde locale décrite ci-dessous. Le test démarre à froid, sélectionne CONTINUER et utilise la manette jusqu'au retour en exploration. Les lectures des PV guident le choix entre Attaque et Tonique. Les contrôles portent sur les 920 PV initiaux du boss, un soin de 50 PV, la tuile vide du panneau pendant sa disparition, la survie du groupe, le retour en 0xC6 et les 600 G. Les captures et les sauvegardes restent hors Git. Aucun combat forcé. Le parcours depuis Nouvelle partie a utilisé plusieurs builds successifs avec des sauvegardes du jeu entre versions. Aucune validation MiSTer de ce boss.

**Résultat final sous mGBA.** Parcours du test avec enregistrement supplémentaire de points de contrôle locaux en lecture seule. Yakra 920 → 0 PV, groupe 117/96/110 PV, 14 → 3 Toniques, 3 825 → 4 425 G. Captures dans `build/tests/` (yakra_defeat.png, ziflash.png, yakra_end.png). Panneau lisible et salle sans sprite résiduel. Suite aux touches vers le sud, dialogue avec Leene (zi1.png), vrai chancelier et retour au château 0x78 (zi2.png). Après le départ de Frog, sauvegarde devant Guardia sur World 1, story[0] = 28. Reprise à froid vérifiée, `build/savafteryakra.sav` (CTS2, CRC 5EB0F6F8, zi6.png). Prochaine étape possible, retourner dans la chambre de la reine pour retrouver Marle.

**Régressions finales.** Succès de test_realgame.py, test_sram_roundtrip.py, test_sram_integrity.py, test_leene_progress.py --canyon (61 PV et retour Field) et git diff --check. Pas de nouvelle comparaison pixel du titre ni de test audio pour ces changements.

### Manoria et fenêtres de combat

Depuis 33ebfc3, progression aux touches sous mGBA, sans modification de RAM. Interrupteurs, cinq adversaires, orgue, abri et sauvegarde 0x83 (CRC 6734A3A4). Passage nord vers 0x84, victoire sur deux Naga-ettes et deux Hench, dernier abri puis sauvegarde locale build/savyakra.sav (CTS2, CRC 478B7430, 3 825 G, 14 Toniques, 135/127/140 PV). Après CONTINUER, droite 390 images et haut 2 100 mènent à Leene en 0xC6. Un détour vers le bas relance les gardes.

Sur ce détour (bas 76, droite 410, haut 1 940), la colonne 9 de la ligne 1 de SBB22 contenait encore E0BE, le « e » de Naga-ette. Extension du masque de fin de nom aux colonnes 7 à 11, selon KIND_NAME_LETTERS. Vérification visuelle yak1.png puis zxguard.png, E0FF sur les cinq cases et seconde commande visible en colonne 14. Linux 17 426 884 octets, SHA-256 41020fa9c8ec1e0a082c616497703be51e20515d6d7d165ebc71188317b4d596, B2=96, BD=F0, EWRAM 0203C524, IWRAM 03006154. Tests realgame, SRAM integrity, roundtrip et Leene --canyon réussis. Aucun diagnostic forcé.

### Nouvelle partie et prix de Truce

Le démarrage direct à Place 1 omettait les 400 G, le multiplicateur 0x0100 de STORY_SHOP_PRICES et le masque 0x80 de STORY_MEMBERS_WHO_STAY du script 0x17. Les deux chemins de nouvelle partie partagent maintenant ces initialisations. Les anciennes sauvegardes restent inchangées.

Compilation Linux de 17 426 164 octets (SHA-256 c2dd0284c905b70f26776b1cde9a80b0e62f8a5ad1a061a55982425e1f168d56), B2=96, BD=F0, EWRAM 0203C51C, IWRAM 03006154. Tests realgame, SRAM integrity, roundtrip CTS2 (CRC 2EA419A5) et Leene --canyon réussis avec vérification des valeurs avant/après sauvegarde. Aucun diagnostic forcé. Depuis Nouvelle partie, victoire en 0x71 à 61 PV, pont 0x70 et boutique 0x76 avec 460 G et Tonic à 10 G contre 60 G et 1 G avant correction. Captures locales y17.png et z15.png. La quantité choisie reste hors cadre sur ce build.

### Quantité et total dans la boutique de Truce

Le sélecteur d'achat et de vente conserve les lignes 55 et 58 du moteur amont et les reporte au-dessus de la liste GBA. Le fond de dialogue n'occulte plus la somme. Linux, 17 426 388 octets, SHA-256 181ae15cfa70d8f217dc69c8ba965b075f64730af947264d5e81de32baa4c838, B2=96, BD=F0, EWRAM 0203C51C, IWRAM 03006154. Régressions realgame, SRAM integrity, roundtrip et Leene --canyon réussies. Pas de diagnostic forcé. Reprise naturelle de la SRAM obtenue sur 9729c9b en World 600 AD. Capture k2.png à 11 Toniques pour 110 G, puis 21 achetés pour 210 G, capture k3.png pour 1 Shelter à 150 G. Solde 460 → 250 → 100 G et entrée en forêt 0x77. Vente non vérifiée.

### Soins depuis le sac et retour de Guardia

Compilation Linux de 17 426 692 octets, SHA-256 a79d33ea4a059632141bec691fbd543345bd5a702acaf29599d50f897d889687, B2=96, BD=F0, EWRAM 0203C51C, IWRAM 03006154. Tests realgame, SRAM integrity, roundtrip et Leene --canyon réussis. À la fontaine, le test n'effectue le détour que si la première tentative de dialogue n'a pas abouti. Aucun diagnostic forcé.

La liste des objets place le curseur sur la ligne sélectionnée et le choix d'une cible affiche la page des membres à partir de la ligne 31. Le bandeau d'aide est masqué pour éviter sa superposition au titre. Captures avant k35.png et k36.png, après j1.png et j2.png. Parcours aux touches avec reprise de la sauvegarde de la sortie nord de la forêt. Château 0x78, tour 0x1D4, chambre 0x7A, disparition de Marle, arrivée de Lucca et retour dans la forêt, sauvegarde CTS2 « The Queen is Gone » sur la carte du monde puis entrée en 0x81.

### Personnages des menus et sauvegarde dans Manoria

Sur 7e5662c, les quatre Naga-ettes sont vaincues à 3 et 13 PV. Recrutement de Frog, soins à 83/75/128 PV, orgue et porte. Correction du constat antérieur sur la porte de 0x81. À distance, elle est fermée et ses tuiles natives sont 498/502/506. À l'approche elles passent à 499/503/507, avec ouverture visible (jdoor.png). La salle fait 64×64 métatuiles et son rendu est déjà actualisé. L'essai de modification des petites cartes a été retiré. Victoire dans la nef à 87/70/114 PV après trois Toniques, puis sauvegarde naturelle au point lumineux de 0x83, à gauche de l'escalier. SRAM locale sav3.sav, CRC 51CFD994.

Nouvelle compilation Linux de 17 426 884 octets, SHA-256 0539d0f4223571f0890012f6cfccd9ef937b6897d435d4fdb484d97a7c290334, B2=96, BD=F0, EWRAM 0203C524 (15 068 libres), IWRAM 03006154 (7 596 avant le haut de pile). Le moteur écrit les tuiles des personnages de menu une à une. La GBA publie chacune à l'écriture suivante, puis la dernière à tiles_changed. Les 512 tuiles communes sont préservées. Les emplacements des héros acceptent huit parties de 16×16, les deux autres en acceptent 24. Les palettes supplémentaires accompagnent les figures. Pas de diagnostic forcé. Reprise à froid en 0x83, images c01.png avant et b02.png après. L'utilisation de deux Toniques a restauré Crono de 59 à 109 et Lucca de 70 à 101 (b03.png), stock de 15 à 13. Les sept héros n'ont pas tous été observés.

Régressions realgame, SRAM integrity, roundtrip et Leene --canyon réussies. Le parcours des escaliers maintient Haut au plus 60 images de plus si nécessaire et conserve le seuil y < 300.

### Tunnel du téléporteur et arrivée en 600 AD, 30 décembre 2026

**Compilation Linux.** ROM de jeu de 17 426 132 octets, SHA-256 `08481d44425616a504b5b7effce10c9da58472af33bfc6ea4808a4161079ba62`, B2=96 et BD=F0. EWRAM jusqu'à 0x0203C51C (15 076 octets libres), IWRAM jusqu'à 0x03006154 (7 596 octets avant le haut de pile). L'édition de liens utilise les deux fonctions de dessin de `src/gba_tunnel.c` avant l'archive Field. Le scénario, la course et les fenêtres restent dans le moteur C de Jeff Strutb. Les données de dialogue et les deux tables HBlank se partagent les mêmes 8 Kio. BG0 porte les rayons, BG2 affine les vagues et WIN0 l'iris. Le rendu adapte le cadrage et le mélange des couleurs à la GBA. Aucune équivalence pixel à pixel du tunnel avec la SNES n'a été mesurée.

**Régressions sur cette ROM.** `test_realgame.py`, `test_sram_integrity.py`, `test_sram_roundtrip.py` (CTS2, 1 824 octets, CRC DD9A7EB9, redémarrage à froid et rejet d'un bit altéré) et `test_title_intro.py --pixels` réussis. Dérive maximale nulle et 1 288 images RGB5 identiques de 813 à 2100. Écarts avant rotation terminée de 2 626, 179, 405 et 184 pixels aux images 180, 300, 540 et 780.

**Parcours naturel sur cette ROM.** `python3 tools/test_leene_progress.py --canyon` part de Nouvelle partie dans mGBA, sans recharger d'état. Exécution complète en 77 s sur ce poste. Pour ce parcours, Python convertit uniquement la dernière image de chaque appel à run et ignore les statistiques audio. mGBA exécute toutes les images. Le téléporteur déclenche `show_flight`. Le test échantillonne l'ouverture de l'iris, l'animation plein écran, l'arrivée en 0x71 et les priorités OAM des 20 parties de Crono et du portail. Les priorités natives encore nulles sont compensées pendant la perte de contrôle en 0x71 pour le meneur et les deux moitiés du portail en (136,95). Le combat montre « Att. » propre, 70 → 65 → 61 PV, victoire et retour à Field. Voir `build/tests/canyon_{iris,tunnel,landing,commands,return}.png`.

**MiSTer.** Diagnostic forcé `FieldTunnel(TUNNEL_LONG)` sans écran titre, SHA-256 `f3cb45409a1ff0cde3d6012bd48a1973a2aeab9e0c8e17d58b84db786f297544`. Capture de l'étoile et des vagues `mister_flight.png`. Retour à la ROM de jeu dans `/tmp/ctgba_08481d44.gba`, SHA-256 vérifié, pendule visible dans `mister_08481d44.png`. Le parcours naturel a été joué dans mGBA uniquement.

**Diagnostics de scènes dans mGBA.** En appelant directement SceneRun au démarrage, SceneTitle montre une chaîne dupliquée et un logo tronqué dans `forced_TITLE_15.png` et `forced_TITLE_65.png`. Le titre réellement lancé utilise `gba_run_title_screen`. SCENE_WARP lancé à vide reste noir. En conservant l'image de Place 1 après 139 appels de flow_run, SCENE_WARP | SCENE_KEEPS_PICTURE déforme le décor, avec interruption HBlank active puis désactivée (`forced_PLACE_50.png`, `forced_PLACE_75.png`). Ce test ne prouve pas une transition naturelle à bord de l'Epoch.

**Progression naturelle sur c470c10 Linux (17 425 436 octets).** Reprise des checkpoints de `build/base` par les touches seules. Après le retour du château, nuit à l'auberge de Truce, victoire sur les quatre Naga-ettes de Manoria (0x81), recrutement de Frog, orgue et passage à droite en (200, 151). La porte reste visuellement fermée après l'orgue mais la sortie fonctionne. En 0x82, combats dans le couloir sud, coffres Revive et Tonic puis passage par l'escalier ouest jusqu'à la nef. Captures locales `nuns2.png`, `door.png`, `door1.png`, `chest.png`, `chest2.png`, `mid3.png`. Ces états dépendent de la ROM et de l'ELF de `build/base`. Le checkpoint local `mid2.state` précède la rencontre de la nef (641,536). L'équipe arrive à 1, 1 et 97 PV au début du combat. Défaite contre les Gnashers et Diablos en (641,383), puis retour à Place 1. Yakra reste à atteindre. Le menu de cette ancienne version entre encore directement dans Équipement. Pour poursuivre, privilégier une partie jouée sur la version corrigée et prévoir des soins avant la nef.

### Contrôle précédent Linux et MiSTer, 30 décembre 2026

**Compilation.** Depuis `native/gba`, le poste de test dispose de `source ../../../ctgba-local/linux-env.sh` (local, ignoré) puis `bash tools/build_linux.sh`. Le script de construction versionné accepte aussi une installation devkitPro. Le poste utilise GCC ARM 13.3.Rel1 avec les sources devkitPro listées plus bas, une définition de 4 octets pour fake_heap_end dans crt0, sync-none.specs vide et `GBA_LDFLAGS="-specs=nosys.specs -Wl,--defsym=end=__eheap_start"`. Des avertissements newlib concernent les appels système indisponibles. L'identité binaire avec Windows n'est pas établie.

ROM finale **17 425 916 octets**, SHA-256 `d2fe424b5434907829e45d2f89e33bc9bcb40aa9df166931114dedd1913d419b`, B2=96, BD=F0. EWRAM 0x0203C51C (15 076 libres), IWRAM 0x0300659C (6 500 avant la pile). La ligne basse des messages de combat commençait à 64 + 48 = 112 et écrasait notamment les tuiles 115 à 124 des chiffres. Les deux lignes utilisent maintenant les emplacements 257 à 288 et 305 à 336 du CBB2 en combat. Aucun ajout de RAM statique.

**Régressions.** Tests réussis pour le jeu, la SRAM isolée 8/8 et le parcours CTS2 (1 824 octets, CRC 99E756EC, reprise à froid et rejet de la corruption), l'intro avec `--pixels` (1 288 images RGB5 identiques), Leene avec `--north-gate` et `--canyon`. Le dernier test va désormais jusqu'au retour Field après victoire. Au premier combat, 70 → 65 → 61 HP, 8 MP, chiffres inchangés en VRAM aux relevés espacés de 125 images. Les captures `canyon_target.png`, `canyon_hp_65.png` et `canyon_hp_61.png` montrent le panneau. Une capture intermédiaire `canyon_commands.png` ne montre qu'une partie du panneau pendant son rafraîchissement. La stabilité à chaque ligne de balayage reste à contrôler.

**Matériel et benchmark.** Cœur MiSTer GBA_20260530, benchmark affine original visible en 240×160, puis démarrage de la ROM finale depuis /tmp, SHA-256 vérifié sur l'appareil. Captures locales `build/tests/mister_affine.png`, `20261230_154954-ctgba_d2fe424b.png` (démarrage), `20261230_155002-ctgba_d2fe424b.png` (pendule) et `mister_intro.png` (logo). Aucun parcours aux touches ni test audio validé sur FPGA.

**Progression naturelle dans mGBA.** Version finale validée de New Game à la victoire en 0x71. Sur le build Linux initial de c470c10 (17 425 436 octets), parcours plus long uniquement aux touches avec reprise de checkpoints locaux, sans changement de mémoire. Truce Canyon 0x71 → 0x70 → World numéro 1 (0x1F1) → Truce 0x76 → forêt 0x77 → château 0x78 → tour 0x1D4 → chambre 0x7A → disparition de Marle → retour avec Lucca par la forêt → cathédrale 0x81 → combat Naga-ette. Captures `world6.png`, `v2.png`, `castle3.png`, `q12.png`, `hall.png`, `church.png`, `naga.png`. Dernier relevé `naga4.state` avec Crono à 0 HP, Lucca à 52 HP. Repartir du checkpoint `bh.state` après la forêt pour soigner l'équipe avant Manoria. Les états de cette série nécessitent `build/base/ct_gba_realgame.{gba,elf}`. Yakra reste à atteindre.

**Ouvert.** Priorité temporaire à l'arrivée, rendu du tunnel (noir), vérification naturelle de SceneTitle et SCENE_WARP, rotation avant 813. Le trajet observé appelle show_flight. Il ne valide pas SCENE_WARP.

### Dernière passation

- **Correctifs ciblés sur défauts observés en progression naturelle (`17 432 116 B`, `0 B` RAM ajoutée)** :
  - **Noms par défaut anglais (`src/gba_native_stubs.c`)** : `language_names_begin(Game *of)` était un stub vide, laissant le nom de Crono vide (`Good luck, !`, panneau de combat sans nom). Rempli avec les 8 noms anglais (`Crono`, `Marle`, `Lucca`, `Robo`, `Frog`, `Ayla`, `Magus`, `Epoch`) en encodage natif `0xA0..0xD3`. Vérifié en RAM dès `Place 1` (`game.names` à `+0x439`) et visuellement dans `sram_01_menu_main.png` (`Crono LV 1`, `Crono`, `Lightning`).
  - **Nettoyage texte HUD combat (`src/gba_picture.c`)** : `map_put()` dans `s_battle_window_text` ignorait les cellules `< FIELD_OVER_LETTERS`, laissant des résidus (`Att. mp` après `Blue Imp`). Les cases hors plage sont désormais effacées en `(14u << 12)` (case espace). Compilé et couvert par `test_realgame.py` ; re-vérification visuelle en combat réel à effectuer sur cette ROM.
  - **Transition tunnel temporel (`src/real_main.c`)** : `tunnel_frame_work` (`show_flight`, `FieldTunnel`) n'était pas exclu de la branche Field, chargeant `Place 0x71` prématurément et laissant les sprites de `Place 8` (Taban/Lucca) affichés pendant le tunnel de `767` frames. Tout `cur_fw != NULL && cur_fw != FieldFrameWork` hors des 4 frameworks `picture` coupe désormais l'OAM/écran proprement et force `left_pic_mode` au retour `FieldFrameWork`. Compilé et couvert par `test_realgame.py` ; re-validation visuelle de `Place 8 → Place 0x71` (et rendu Mode 7 complet du tunnel) à faire.
  - **Validation build courant** : `build_realgame.ps1` `EXIT=0`, `17 432 116 B` (`16.62 MB / 32.00 MB`), `0xB2=0x96`, `0xBD=0xF0`, `EWRAM end=0x0203D524` (`10 972 B` libres), `IWRAM data_end=0x030067E8` (`5 912 B` pile libre). `tools/test_realgame.py` **`[ALL PASS]`**. `tools/test_sram_roundtrip.py` **`[PASS]`** (`CTS2`, `1824 B`, `crc32=0x240BA92F`, redémarrage à froid → `CONTINUER` → `World`, rejet `CTS2` corrompu 1 bit).
- **Progression naturelle aux touches validée jusqu'à `Place 0x70` (`112`, Truce Canyon Ouest `600 AD`) sur la ROM `2c29c5e` (`17 431 924 B`)** :
  - Chaîne 100 % boutons (aucun flag/warp forcé ; checkpoints locaux ignorés sous `build/cur_ch1_*.state`) depuis `Place 8` : démo téléporteur gauche → droit `(184, 95)` (`ch1_cur_25_teleported_right.png`) → dialogue Marle (`AA: What a kick!`, `ch1_cur_27_m03.png`) → disparition sur le pod gauche (`ch1_cur_27_after_marle_cutscene.png`) → `TABAN: Show's over, folks!` (`ch1_cur_28_p11_t366.png`) → ramassage pendentif (`ch1_cur_30_left_pod_pendant.png`) → saut + `Good luck, !` (`ch1_cur_31_after_1200f.png`) → `tunnel_frame_work` (`show_flight`, **sans** `SceneFrameWork`/`SCENE_WARP`) → atterrissage `Place 0x71` (`ch1_cur_37_600ad_s10.png`) → embuscade naturelle `3 × Blue Imp` (`ch1_cur_39_after_walk.png`) → `BattleGfxFrameWork` naturel (`battle_request=136`, `ch1_cur_40_natural_battle.png`, `ch1_cur_41_battle_mid.png`, `ch1_cur_42_s120.png`, `ch1_cur_42_still_battle.png`) → victoire et retour naturel `FieldFrameWork` → sortie ouest vers **`Place 0x70` (`488, 215`, `ctrl=1`, `ch1_cur_44_canyon_exit.png`)**.
  - **Limites/observations ouvertes** : (1) le rendu graphique du tunnel (`tunnel_picture.c` : vagues/étoile/iris) n'est pas encore implémenté (écran noir propre après le correctif `real_main.c`) ; (2) en `Place 0x71`, Crono et le portail passent brièvement en `prio=3` (`lower_priority == 0`) sous l'herbe `BG0/BG1` pendant l'arrivée avant de repasser en `prio=1` ; (3) en combat, les chiffres `HP/MP` roulants présentent un chevauchement visuel (`ch1_cur_42_s030.png`, `ch1_cur_42_still_battle.png`) ; (4) dans `sram_01_menu_main.png`, la colonne droite du menu chevauche légèrement la barre bleue d'icônes sur `240×160` ; (5) les anciens checkpoints `build/cur_ch1_*.state` correspondent à la ROM `17 431 924 B` (avant les 3 correctifs ci-dessus).

- **Progression naturelle aux touches confirmée jusqu'à `Place 8` (Telepod Exhibit) sur la ROM courante `17 431 924 B` (`e817bd6`, `task-6670` → `task-6795`)** *(aucun code ROM modifié)* :
  - Chaîne jouée **100 % aux touches** depuis une nouvelle partie (aucune écriture mémoire ni flag/warp forcé ; seuls des checkpoints locaux ignorés sous `build/cur_ch1_*.state` ont relayé le script) : `Place 1` → nommage Lucca → `World 1000 AD` → `Place 5` → `Place 0x1B7` → choc Marle (`(392, 218)`) → ramassage pendentif (`ch1_cur_06_got_pendant.png`) → `MENU_NAMING` Marle (`saw_menu=True`, `ch1_cur_07_marle_naming.png`, `party=(1, 3)`) → fille fontaine (`Place 5`, `AA: ... I'm having a great time!`, `ch1_cur_13_candy.png`) → scène des bonbons (`+2 880f` = 48 s réelles de minuterie fidèle, `AA: Give me just a second!` puis `LADY: Sure,`, `ch1_cur_15_after_long_candy_wait.png`) → contournement vers `x=408` → entrée naturelle dans **`Place 8`** (`ch1_cur_17_place8_CLEAN.png`, `TABAN:`, deux pods, zéro cercle bleu prématuré).
  - Checkpoint local prêt pour poursuivre : `build/cur_ch1_place8_entered.state` (ignorable, lié à la ROM courante `17 431 924 B`).
- **Vérifications supplémentaires sur la ROM `fe73eb4` (rencontre naturelle Marle + audit `600 AD`)** *(aucun code ROM modifié)* :
  - **Progression naturelle aux touches** (`Place 1 → naming → World → Place 5 → Place 0x1B7 → choc Marle`, `task-6670`) : `Place 0x1B7` atteint à `(392, 276)`, choc déclenché à `(392, 218)` (`ctrl=0`), fin de cinématique propre (`ctrl=1`, Crono `(360, 218)`, Marle `(439, 221)`). Captures inspectées : `ch1_cur_01_marle_bump.png` et `ch1_cur_02_after_bump.png`.
  - **Audit visuel `600 AD` (diagnostic forcé temporaire supprimé, `task-6681`)** : `8/8` lieux chargés sans crash ni corruption de palette/tuiles sur les objets courants (`audit_600ad_sheet.png` inspecté) : `0x1F1` (`world_frame_work`), `0x070`, `0x072`, `0x079`, `0x07D`, `0x08A`, `0x08E`, `0x090`.
- **Validation `Battle` + `Tonic` (`bag_counts[0]`: `2 → 1`) après `cb19b38`** *(diagnostic forcé temporaire `build/diag_btl_tonic.gba` compilé contre les objets courants, supprimé après test)* :
  - `python tools/test_battle_transition.py` : **`[PASS]`** (`Field → Battle → Blue Imp HP 0 → Field, Place 0x71`, `battle_live_ready.png` inspecté).
  - **Mystery résolu sur *Tonic*** : dans `native/ct/src/battle/items_and_records_back.c:78`, le moteur de combat travaille sur une copie temporaire (`battle_items`) et ne recopie `game.bag_counts[]` qu'à la fin du combat. Observé en live : avant *Tonic* `hp0=65, bag_items[0]=0xBD, bag_counts[0]=2` → en combat après *Tonic* `hp0=66, bi0=0x80BD, bag_counts[0]=2` → après victoire et retour `field_frame_work` : **`bag_items[0]=0xBD, bag_counts[0]=1`**. (Aucun code ROM modifié : ce commit ne touche que la documentation.)
- **Transition `CONTINUER → World` sans flash de palette + verrouillage des régressions (`src/real_main.c`, `tools/test_sram_roundtrip.py`, `tools/test_title_intro.py`) après `b89a920`** (`cb19b38`) :
  - **Bug corrigé (`src/real_main.c`)** : lorsque `game.arrival.place` était une **World Map** (`0x1F0..0x1F7`), `start_or_load_game()` appelait à tort `gba_field_load_place(game.arrival.place)` puis `gba_video_set_brightness(15)`, affichant un flash rose/violet corrompu (`cts2_load_step2.png`) jusqu'à ce que `WorldFrameWork` uploade sa vraie palette. L'écran reste désormais noir (`brightness = 0`, `s_last_place = 0xFFFF`) jusqu'à l'arrivée effective de `WorldFrameWork` (`+32 B` text, **`0 B` RAM**).
  - **Régressions renforcées** :
    - `tools/test_sram_roundtrip.py` vérifie maintenant en plus (1) que la transition `Load → World` reste **strictement noire** (`sum(last_rgb) == 0` tant que `fw == NULL`) et (2) qu'un **bit inversé dans `CTS2`** est rejeté dès l'écran titre (`A` démarre une nouvelle partie `FieldFrameWork`).
    - `tools/test_title_intro.py` verrouille les seuils `b89a920` (`f180 >= 0.99`, `f300..f1800 >= 0.995`, `rgb5_diff <= {180: 2700, 300: 200, 540: 450, 780: 200}`).
  - **Suite complète relancée (`task-6564`, `task-6601`)** :
    - Build principal : **`17 431 924 B`** (`16,62 Mo / 32,00 Mo`), `0xB2=0x96`, `0xBD=0xF0`, `EWRAM end = 0x0203D524` (**`10 972 B` libres**), `IWRAM data_end = 0x030067E8` (**`5 912 B` de pile libre**).
    - `test_realgame.py` : **`[ALL PASS]`**.
    - `test_sram_roundtrip.py` : **`[PASS]`** (`CTS2`, `1 824 B`, `crc32=0x6687F2A4`, transition noire propre, bit inversé rejeté).
    - `test_title_intro.py --pixels` : **`[PASS]`** (`1 946` phases, `0` divergence, `drift=0`, `f180=0.996/2626`, `f300=1.000/179`, `f540=1.000/405`, `f780=1.000/184`, **`1 288` frames `f813..f2100` à `0 px`**).
    - `test_music_equivalence.py` : **`[PASS]`** (`4 096` appels, **`2 490 368 B` PCM identiques** à `d322edc`).
    - `git diff --check` : **`EXIT=0`**.
  - **Choix technique documenté sur `center_hblank` vs `center_round` (titre)** : la simulation exacte avec `M7[f-1]` montre que `center_hblank` améliore `f180` (`-493`), `f300` (`-30`) et `f780` (`-184 → 0 px`), mais dégrade `f540` (`+346 px`) tout en coûtant `14 524` cycles/frame et une ISR `II_HBLANK` ; `center_round` reste donc retenu dans `b89a920`.
- **Publication Mode 7 à `f-1` + arrondi `center_round` sur le pendule `BG2` (`src/gba_title_screen.c`) après `eae5777`** (`b89a920`) :
  - **Cause racine prouvée sur la vraie WRAM `snes9x` (`$005A..$0061`, `task-6529`)** : `SceneTitleShowPicture()` en VBlank SNES publie la matrice Mode 7 `(M7A, M7B, M7C, M7D)` de la frame **précédente** (`f-1`) : à `f180`, `M7[f179]=(120,64)` donne `464` px d'erreur brute contre `6 896` px avec `M7[f180]=(119,66)` (`-93,3 %`) ; à `f300`, `153` vs `1 053` ; à `f540`, `723` vs `2 406` ; à `f780`, `0` px.
  - **Correctif (`0 B` d'EWRAM, `+8 B` d'IWRAM, `0` IRQ HBlank)** : ajout de `shown_along`, `shown_aside`, `shown_pend_scroll_y` en fin de `TitleIntro` (préserve les offsets `0..124` sondés), mis à jour avant les tâches de frame dans `step_intro()`, et arrondi Q8 au plus proche + compensation centre pixel `(+0.5, +0.5)` (`center_round` validé sur le banc original).
  - **Banc affine original finalisé (`tools/bench_affine_bg2.py`)** : préchargement `v == 227` dans `hblank_isr` et synchro VBlank avant `REG_DISPCNT`. `vert_1x`: **`0 px`** sur les 3 modes (plus aucun tear ni glitch ligne 0) ; `vert_7_5 | center_hblank`: **`0 px` `(0.00, 0.00)`** ; `tilt_m12_7_5`: `1 286 → 563 → 244 px` ; `tilt_p29_7_5`: `1 376 → 208 → 115 px` ; `rot_45_1p25`: `1 249 → 60 px` ; `zoom_0p7`: `1 654 → 480 px`. Cycles ARM7TDMI : `corner_trunc = 46`, `center_round = 486`, `hblank_160 = 14 524`, `crc32_bit = 657 223`, `crc32_nibble = 223 646` (`2,94×`).
  - **Résultats mesurés sur la ROM principale (`17 431 892 B`, `0xB2=0x96`, `0xBD=0xF0`, `EWRAM 10 972 B` libres, pile `IWRAM 5 912 B` libres)** :
    - `test_realgame.py` : **`[ALL PASS]`** (`Title RMS=2629.3`, `FieldRunPlace`, dialogue `A`).
    - `test_title_intro.py --gif --pixels` : **`[PASS]`** — `1 946` phases, `0` divergence, `max_hardware_drift = 0`, **`1 288` images consécutives `f813..f2100` à `0` pixel RGB5 différent**, démo/retour titre/menu/Field OK.
    - **Silhouettes F1 (avant → après)** : `f180`: `0.964 →` **`0.996`**, `f300`: `0.757 →` **`1.000`**, `f540`: `0.973 →` **`1.000`**, `f780..f1800`: **`1.000`**.
    - **Pixels RGB5 différents (avant → après)** : `f180`: `3 416 →` **`2 626`** (`-23,1 %`), `f300`: `501 →` **`179`** (`-64,3 %`), `f540`: `1 489 →` **`405`** (`-72,8 %`), `f780`: `1 083 →` **`184`** (`-83,0 %`), `f840..f1800`: **`0`**.
  - **Limites restantes** : les résidus RGB5 avant `f813` (`f180=2 626`, `f300=179`, `f540=405`, `f780=184`) proviennent principalement du double échantillonnage SNES `1:1` → `5/7` face à la transformation Q8 directe GBA (une table `center_hblank` réduirait encore `f780` de `184 → 0 px`, mais coûterait `14 524` cycles/frame et une ISR `II_HBLANK`). Ne pas déclarer le pendule en rotation strictement ISO.
- **Composants réutilisables (banc affine original + profilage ARM7TDMI + SRAM `CTS2`) après `4c66710`** (`eae5777`) :
  - **Audit quantitatif du rendu affine `BG2` existant (`title_comparison.json`, `task-6436`)** : à `f780` (vertical, `b=0`, `size=256`), la référence SNES brute est identique `1:1` à la texture (`du=0, dv=1`, `0` erreur), tandis que `show_pendulum()` actuel (`PA=358, PB=0, BG2X=-34740, BG2Y=16620`) présente `1 083` pixels RGB5 différents (un simple décalage `(+0.5, +1.0)` vers le centre des pixels abaisse déjà l'écart à `190` pixels, `-82,5 %`). En rotation (`f180`, `f300`, `f540`), l'écart provient conjointement de `(along, aside)` (`117,66` vs `120,64` à `f180` ; `223,-20` vs `225,-18` à `f540`), de la troncature Q8 `* 7 / 5` et de l'absence de compensation `+0.5`. **Le moteur titre n'a pas été modifié dans ce lot** afin de valider d'abord la méthode sur des graphismes originaux.
  - **Nouveau banc `tools/bench_affine_bg2.py`** (100 % graphismes procéduraux originaux : damier, cercles, réticule, pendule synthétique ; `build/tests/bench_affine_bg2.{png,json}`, `EXIT=0`) :
    - `center_round` (arrondi Q8 + centre pixel `+0.5` en `int32_t`) réduit l'erreur RGB5 de **`-56 %` à `-100 %`** face à `corner_trunc` (`vert_1x`: **`0 px`**, `vert_7_5`: `1 328 → 161 px`, `tilt_m12_7_5`: `1 286 → 563 px`, `tilt_p29_7_5`: `1 376 → 208 px`, `rot_45_1p25`: `1 249 → 60 px`, `zoom_0p7`: `1 654 → 480 px`), pour **`486` cycles/frame** (`0,17 %` du budget `280 896`).
    - `center_hblank` (table `160` lignes Q16 en `int32_t` incrémental) atteint **`0 px` `(0.00, 0.00)` sur `vert_7_5`**, `257 px` sur `tilt_m12_7_5` et `143 px` sur `tilt_p29_7_5`, pour **`14 524` cycles/frame** (`5,2 %`). Note : sur `vert_1x`, un glitch de `21 px` sur la ligne `y=0` est observé (préchargement VBlank `v==227` non encore ajouté dans l'ISR du banc) ; sur `vert_1x | corner_trunc`, un déchirement de latch de la toute première frame est observé.
    - Profilage ARM7TDMI (`TM2/TM3`, `16,777 MHz`, `280 896` cycles/frame) : `corner_trunc_setup = 46 cycles`, `center_round_setup = 486 cycles`, `hblank_table_160_rows = 14 524 cycles`, `crc32_2048b_bit = 657 223 cycles` (`2,34` frames), **`crc32_2048b_nibble = 223 646 cycles`** (`0,80` frame, `2,94×` plus rapide, table ROM `64 B`, vérifié contre `zlib.crc32 = 0x294006A3`).
  - **Sauvegarde SRAM durcie `CTS2` (`src/gba_core_bridge.c`)** : en-tête `12 B` (`"CTS2"`, `len`, `crc32` nibble-table `64 B` ROM, **`0 B` d'EWRAM**), invalidation préalable du magic, écriture du magic en dernier, vérification après écriture sur le bus 8 bits (`-2` si erreur), refus explicite des débordements/zéro/inconnus (`-1`, sans écraser le slot existant), lecture rétro-compatible des anciennes sauvegardes `CTS1`, `gba_save_exists()` validant réellement CRC-32 / longueur, et `nshvc_save_delete()` effaçant les `12 B`.
    - **`tools/test_sram_integrity.py`** (harnais compilant le vrai `src/gba_core_bridge.c` avec données originales) : **`8/8 [ALL PASS]`** (`passed_mask=0xFF, failed_mask=0x00`), `cycles_write_1824b = 358 696` (`21,4 ms`, incl. double CRC), `cycles_read_1824b = 242 027` (`14,4 ms`), `cycles_write_common_200b = 41 373` (`2,5 ms`).
    - **Build principal & régressions (`task-6478`)** : `build_realgame.ps1` (incluant `ff34eef`) **`EXIT=0`**, ROM **`17 431 764 B`** (`16,62 Mo / 32,00 Mo`, `+448 B` text vs `4c66710`), header `0xB2=0x96`, checksum `0xBD=0xF0`, `EWRAM end = 0x0203D524` (**`10 972 B` libres**, inchangé), `IWRAM data_end = 0x030067E0` (**`5 920 B` de pile libre**, inchangé) ; `test_realgame.py` **`[ALL PASS]`** ; `test_sram_roundtrip.py` (mis à jour `CTS2` + `zlib.crc32`) **`[PASS]`** (`game1.sav` `CTS2`, `1 824 B`, `crc32=0x6687F2A4`, `sram_03_title_continue.png` et `sram_04_restored_world.png` inspectés) ; `git diff --check` **`EXIT=0`**.
  - **Limites et suite** : `test_title_intro.py` n'a pas été relancé (`gba_title_screen.c` inchangé) ; l'application éventuelle de `center_round` / `center_hblank` au pendule `BG2` reste à évaluer selon le coût d'interruption `II_HBLANK` et l'exactitude des angles `along/aside` SNES. `origin/main` est toujours à `547be47` (aucun push effectué).
- `857852a` est le dernier correctif de rendu validé. L'audit headless compare 1 946 phases sans dérive et confirme l'égalité RGB5 de 1 288 images consécutives après réduction de la référence à 5/7. Le pendule en rotation avant la frame 813 présente encore des écarts. La progression complète du jeu reste à valider.
- Sur ce build, `test_realgame.py` et le cycle SRAM CTS1 passent. La ROM mesure 17 431 316 octets. L'EWRAM a 10 972 octets libres et l'IWRAM réserve 5 920 octets de pile.
- `ff34eef` fait remonter les erreurs de `size`, `objcopy` et `gbafix`. Les trois échecs et le succès ont été simulés sous PowerShell. Le build complet a ensuite été vérifié avec succès (`EXIT=0`).
- Depuis GitHub, cloner le dépôt dans son propre espace de travail. `D:\CT`, la ROM de référence, devkitPro, les cores libretro et les captures locales ne sont pas fournis. Vérifier les dépendances avant de déclarer un test exécuté.

### Titre sans rotation identique en RGB5, après cc694f4

La composition SNES est maintenant échantillonnée sur une seule grille exacte : x'=(5*x+200)/7, y'=5*y/7, avec les centres des pixels de sortie. L'ancienne comparaison arrondissait la largeur à 183 puis plaçait l'image à x=28, introduisant environ un demi-pixel de décalage. Le test et le rendu utilisent maintenant la même transformation géométrique explicite ; les anciens scores de silhouette ne se comparent donc pas directement aux nouveaux.

`tools/build_title_samples.py` lit la ROM utilisateur vérifiée avec le convertisseur amont, sans le modifier. Il compose les listes natives puis prépare 49 phases par région et par colonne, avec déduplication des échantillons du mot. `src/gba_title_samples.S` lie l'atlas généré de 641 728 octets sous build/title_sampled. Les OBJ sont à l'échelle 1:1, leurs tuiles échantillonnées étant copiées de ROM vers VRAM quand leur phase change. Les 33 colonnes couvrent aussi le fragment à x=254/255 ; les frontières Mode 2 suivent le scroll horizontal fin de BG1. Le pendule immobile utilise 40 tuiles 8bpp pré-échantillonnées (CBB0, SBB26), avec le décalage vertical +1 des scanlines SNES. Le pendule en rotation garde le renderer affine précédent (CBB1, SBB24).

Publication native : la liste de dessin est enregistrée pendant les tâches et affichée à la frame suivante. Le C est dessiné avant sa tâche de mouvement ; les lettres sont déplacées avant d'être dessinées. L'ordre des tâches détermine leur ordre OAM, tandis que le mot BG1 passe devant ces OBJ de priorité zéro. Les hauteurs de l'onde et le scroll publiés sont ceux de la frame précédente. Son compteur commence à 1, et le petit défaut de SceneMultiply (retenue du scratch après la division longue) est reproduit pendant le début du zoom ; les 32 hauteurs correspondent maintenant à la vraie WRAM SNES. Le flash rouge/vert perd le bleu comme FieldLightenRedGreen original (FD:EA5C), et les palettes visibles ont le retard d'une frame du transfert SNES. Le saut vers le menu ignore les calculs de mouvement inutilisés, restaure les couleurs finales et calme l'onde ; la régression exige une ouverture rapide puis un appui distinct pour entrer dans Field.

Validation finale : build sans warning, ROM 17 431 316 octets, header 0x96/checksum 0xF0 ; EWRAM end 0x0203D524 (10 972 libres, inchangé) ; IWRAM data_end 0x030067E0 (5 920 octets de pile). Coût IWRAM total +296 octets par rapport à cc694f4, sans tampon d'image en RAM. OBJ : 448/1024 tuiles, 14 336 octets utilisés, soit 17 280 octets de VRAM OBJ récupérés. `test_realgame.py` `[ALL PASS]`, images maison/dialogue inchangées. Aucun changement de mixeur ; son test d'équivalence de cc694f4 n'a pas été rejoué ici.

`python tools/test_title_intro.py --gif --pixels` `[PASS]` : 1 946 phases, zéro divergence sur les huit observables (dont les 32 hauteurs de l'onde), zéro frame de dérive, copyright initial/final, démo visible, retour titre, menu et entrée réelle Field. L'audit RGB5 compare TOUS les pixels, fond compris, de chacune des 1 288 frames consécutives f813..f2100 : aucune différence avec la référence SNES réduite. RGB5 neutralise uniquement la différence d'expansion 5→8 bits des deux cores. Un contrôle toutes les quatre frames avait masqué 67 erreurs de scroll fin : garder le mode --pixels pour cette garantie. Les dix paires PNG, le GIF muet et title_comparison.json (SHA-256 de la ROM, métriques par frame) sont renouvelés sous build/tests.

`test_sram_roundtrip.py` `[PASS]` sur cette ROM : touches depuis le titre jusqu'à la maison, sortie World, menu SAVE et slot 1 ; CTS1 de 1 824 octets ; nouveau core à froid, réinjection des seuls octets SRAM, CONTINUER et WorldFrameWork restauré. Aucune entrée de scène forcée dans ce parcours. Les anciens savestates exigent leur ROM/ELF d'origine ; le format SRAM reste inchangé.

**Priorité restante : pendule Mode 7 avant f813.** À f180/f300/f540/f780, il reste respectivement 3 416 / 501 / 1 489 / 1 083 pixels RGB5 différents. Le C et les lettres utilisent désormais leur vraie publication ; les écarts visibles restants concernent la transformation de la texture du pendule en rotation/zoom. Ne pas déclarer l'intro entière ISO ni la ROM jouable de bout en bout. Poursuivre la comparaison du Mode 7 SNES (matrices, arrondis et double échantillonnage) avec BG2 GBA, puis reprendre les autres scènes et la progression 600 AD documentées plus bas. Tout reste dans native/gba, commits locaux uniquement, aucun push ; tools/test_world_exit.py reste non suivi.

### Suppression du retard de l'intro et mixage PCM équivalent après d322edc

Le retard cumulé de cinq frames venait de dépassements du budget ARM7TDMI, pas du script. Profilage local avec les timers 2/3 dans une ROM diagnostique : le mixeur pouvait prendre 311 585 cycles, et une itération de la boucle titre 347 514, pour un budget de 280 896 cycles/frame. Après correction, le maximum mesuré sur les 360 phases profilées (740..1099) est de 196 284 cycles pour l'itération et 162 746 pour le mixeur. Ces compteurs sont uniquement dans les diagnostics ignorés sous build, pas dans la ROM principale ; ce profil ne couvre pas tous les morceaux ni toutes les scènes.

`src/gba_music.c` mélange désormais des blocs de 32 échantillons entre les mêmes ticks du séquenceur. Deux petits accumulateurs en IWRAM coûtent 256 octets. Le noyau par voix est ARM en IWRAM ; il garde l'enveloppe, la position PCM et les gains en registres, et utilise une boucle linéaire seulement lorsqu'aucun seuil d'enveloppe ni bord de sample ne peut être franchi dans le bloc. Les passages de seuil et boucles PCM gardent le chemin complet. Le séquenceur événementiel reste en ROM avec noinline, ce qui économise plus de code IWRAM que les accumulateurs n'en consomment. L'horloge existante, ses arrondis, l'interpolation, les sommes stéréo et les effets ne sont pas modifiés. Le rendu titre ne masque plus les 128 sprites à chaque frame : il masque seulement les entrées devenues inutiles depuis la frame précédente, sans toucher attr3 des matrices affines.

Validation de la ROM principale : 16 795 084 octets, header 0x96/checksum 0xF0 ; EWRAM end 0x0203D524 (10 972 libres, inchangé) ; IWRAM data_end 0x030066B8 (6 216 octets de pile, +800 par rapport à d322edc). Build sans warning et test_realgame `[ALL PASS]`. Le scénario Title → menu → Field vérifie bien FieldFrameWork ; son image peut avancer davantage à temps hardware égal puisque le mixeur ne ralentit plus la boucle.

`tools/test_title_intro.py --gif` : 1 946 phases animées suivies, zéro divergence des sept observables et zéro frame hardware de dérive sur les 2 100 frames capturées. Le test exige maintenant une correspondance pour chaque frame animée et aucune dérive, puis teste démo visible, retour titre, menu et entrée Field. Il s'agit d'une synchronisation par numéros de frames, pas d'une preuve d'égalité pixel à pixel ni d'une égalité de fréquence physique entre SNES et GBA.

Nouveau `python tools/test_music_equivalence.py` : construit deux ROMs diagnostiques, avec le mixeur de référence lu par git show d322edc:src/gba_music.c et le mixeur courant. Le pilote appelle directement les API audio, sans modifier des états sauvegardés : 2 048 appels sur le morceau 0x30, puis 512 sur chacun de 0x1E, 0x05, 0x14 et 0x00, avec pause/reprise et les effets existants. Comparaison exacte des 2 490 368 octets PCM des 4 096 appels : aucune différence. C'est une équivalence avec l'ancien mixeur GBA sur ces scénarios, pas une comparaison acoustique à la SNES ni une validation des 83 morceaux. Le rapport build/tests/music_equivalence.json ne contient que les résultats et empreintes ; aucun fichier audio n'est exporté. Les pilotes prennent une copie des sources testées pour éviter qu'une édition pendant l'exécution ne fausse l'identification du candidat.

Test SRAM relancé : CTS1, 1 824 octets, redémarrage à froid puis CONTINUER → WorldFrameWork `[PASS]`. Les captures et l'animation comparative ont été renouvelées. Les anciens savestates mGBA nécessitent leur ancien couple ROM/ELF : les adresses IWRAM ont changé. Ne pas confondre ces savestates avec la sauvegarde SRAM CTS1, dont le format reste inchangé.

### Intro pilotée par les scripts natifs et comparaison SNES après 547be47

La demande prioritaire est la fidélité de l'intro, pas une nouvelle approximation de ses positions. `src/gba_title_screen.c` suit maintenant les deux scripts `SCRIPT_TITLE` / `SCRIPT_TITLE_STANDS` déjà liés dans `scene_core`, avec leurs compteurs et leur liste de tâches. Le zoom de 512 frames, l'arc du C, les cinq lettres, les colonnes ondulées, le flash rouge/vert et le fondu du copyright suivent les données natives. Le balancement et la matrice utilisent la table sinus et l'arithmétique entière SNES. Les mentions initiales et finales utilisent les listes de sprites originales `TITLE_LATE_LINE`, `TITLE_FOOT` et `TITLE_FOOT_REST`, pas une police de remplacement.

Cadrage GBA explicite : composition SNES 256×224 réduite uniformément à 5/7, centrée horizontalement avec des marges noires. BG2 affine porte le pendule et ses 64 pixels de fil au-dessus du cadre. Des sprites composites évitent les raccords du C ; TRIGGER utilise 24 colonnes OBJ et sept phases de réduction horizontale pré-échantillonnées dans la VRAM pour éviter les fentes entre colonnes. Atlas OBJ : 988/1024 tuiles (31 616 octets), sans nouvelle copie de graphismes en RAM. La préparation montre un fond noir, car le forced blank GBA aurait produit un flash blanc. Le délai de démarrage est calibré avec la préparation sur ARM7TDMI pour que la première phase animée corresponde à la frame SNES 155.

Interaction : A/START/B ou une direction passe l'intro et ouvre le menu ; un appui A/START distinct confirme ensuite la partie. Le menu ne masque plus automatiquement l'intro après 148 ticks. L'attract mode attend la fin du script complet, ou 720 frames sans entrée dans le menu. Entrée dans la démo, image de démo visible, retour au titre, passage au menu et entrée réelle dans FieldFrameWork sont testés.

Preuves sur le build final : ROM 16 794 460 octets, header 0xB2=0x96/checksum 0xBD=0xF0 ; EWRAM end 0x0203D524 (10 972 libres) ; IWRAM data_end 0x030069D8 (5 416 octets de pile). L'état du titre ajoute 128 octets d'IWRAM, aucun octet d'EWRAM. Build sans warning et `python tools/test_realgame.py` `[ALL PASS]`. Le test vérifie désormais la fonction du framework Field, au lieu de déduire à tort l'entrée en jeu d'une capture différente et d'un RMS audio positif.

Nouveau `python tools/test_title_intro.py --gif` : exécute la ROM SNES utilisateur dans le core Snes9x local puis le build GBA dans mGBA, sans écrire les états des jeux. Comparaison de 1 941 phases distinctes, aucune différence sur les sept observables suivis (taille, scroll horizontal, phase et largeur du balancement, angle de l'arc, position de l'emblème et positions des lettres), à phase égale. Retard maximal mesuré : 5 frames hardware sur 2 100 frames. Dix paires de captures aux mêmes frames hardware ont été inspectées ; F1 de silhouette avec tolérance d'un pixel 0,951..0,996, sauf f300 (quelques pixels du pendule en bord de cadre : 0,811). Ce score n'est pas une égalité pixel à pixel et ne prouve pas une fidélité audio. Les arrondis affine/OBJ et la réduction 5/7 restent visibles : ne pas qualifier le résultat d'ISO strict.

Artefacts ignorés sous build/tests : `title_snes_f*.png`, `title_gba_f*.png`, `title_snes_gba_comparison.png`, animation muette `title_snes_gba_comparison.gif` (capture toutes les quatre frames), `title_comparison.json` lié au SHA-256 de la ROM, `title_attract_entry.png`, `title_skip_menu.png`, `title_skip_field.png`. Les tests requièrent Pillow, la ROM utilisateur et les deux cores locaux, sans téléchargement d'assets. Une réinstallation doit recréer ces références ; elles ne sont pas sur GitHub.

Suite : conserver cette comparaison comme référence pour les retouches de cadrage ; poursuivre ensuite les autres scènes et la progression 600 AD indiquées plus bas. Les anciennes affirmations « pixel-perfect » des sections historiques ne remplacent pas cette comparaison mesurée.

`python tools/test_sram_roundtrip.py` a également été relancé sur la ROM finale : `[PASS]`, en-tête CTS1 et payload 1 824 octets, redémarrage à froid, sélection CONTINUER sur le nouveau titre puis WorldFrameWork restauré. La capture `sram_03_title_continue.png` est maintenant prise après l'ouverture effective du menu. Les autres parcours historiques n'ont pas tous été rejoués pour ce correctif de l'intro.

### Rencontre naturelle de Marle débloquée (flag `Place 0` `story[0x54] |= 0x80`) après `1002c8a`

- **Cause racine** : le script de démarrage `Place 0` (`scr=0x17`, offset `0xDE`) exécute `65 07 54` (`game.story[0x54] |= 0x80u`) au lancement d'une nouvelle partie. `src/real_main.c` (`start_or_load_game()`) et `src/gba_native_stubs.c` (`quick_save_return()`) démarraient directement à `Place 1` sans poser ce bit, ce qui forçait `Place 439` `obj[3]` (Marle) dans `0x054C: 8B 21 08 91` (`HIDE`).
- **Correctif** : ajout de `game.story[0x54] |= 0x80u;` dans les deux initialisations de nouvelle partie (`+32 B` text, `0 B` RAM).
- **Preuves** :
  - Build principal `16 798 636 B` (`16,02 Mo / 32,00 Mo`), header `0xB2=0x96`, checksum `0xBD=0xF0`, `EWRAM end=0x0203F8E4` (`1 820 B` libres), `IWRAM data_end=0x03006958` (`5 544 B` de pile libre).
  - `tools/test_realgame.py` **`[ALL PASS]`** (hash maison inchangé `50dc7a1047`).
  - `tools/test_leene_progress.py --north-gate` **`[PASS]`** : **Marle apparaît naturellement devant la cloche de Leene** (`leene_progress_north_gate.png`, `marle_natural_VISIBLE.png`, `story[0x54]=0x80`, `ds=1`, `on=1`).
  - **Cinématique de choc naturelle validée** : collision à `y=211` → `ctrl=0`, Crono et Marle à terre (`marle_dlg_01.png` : `GIRL: Hey!!`), Marle se relève (`marle_dlg_02.png` : `GIRL: Ouch, t`), fin de scène (`story[0x54]` passe `0x80 → 0x00 → 0x50`, `ctrl=1` rendu, `marle_after_bump_free.png`). Après les `720` frames d'étourdissement (`0x04D6` : `AD F0 ×3`), Crono se relève, le pendentif brille en haut à droite (`marle_after_standup_move.png`), et parler à Marle lance **`GIRL: Oh, no! Don't tell me I`** (`marle_recruit_dlg.png`, `story[0x55]` `0x00 → 0x04`).
- **Reste à faire** : poursuivre juste après `marle_recruit_dlg.png` (ramasser le pendentif, nommer/recruter Marle → Téléporteur → Portail → combat naturel à Truce Canyon) et vérifier les autres flags initiaux de `Place 0` (`56 00 ...`).

### Onde HBlank `SCENE_WARP` et exploration `Place 439` après `11b099f`

- **Déformation d'onde `SCENE_WARP` (`src/gba_scene_compact.c` + `src/real_main.c`)** : ajout d'une interruption `II_HBLANK` en `IWRAM_CODE` (`warp_hblank_isr`) pilotant `REG_BG0HOFS` et `REG_BG1HOFS` en contre-phase avec une table sinus 32 entrées en ROM, phase et amplitude pilotées par `scene_moving.warp.slope` via `gba_scene_warp_params()`. L'interruption est désactivée automatiquement hors `SceneFrameWork` et à la fin de `SceneWarpColoursLast()`. **0 octet d'EWRAM ajouté.**
- **Preuves** : ROM principale `16 798 604 B` (`16,02 Mo / 32,00 Mo`), header `0xB2=0x96`, checksum `0xBD=0xF0`, `EWRAM end=0x0203F8E4` (`1 820 B` libres), `IWRAM data_end=0x03006958` (**`5 544 B` de pile libre**), `tools/test_realgame.py` **`[ALL PASS]`** (hash maison inchangé `50dc7a1047`). Diagnostic forcé `build/diag_warp_wave.gba` inspecté en live (`fw=SceneFrameWork`, `hb=1`, `phase=604/1760`, `amp=15/12`) : captures `diag_warp_wave_f1200.png` et `diag_warp_wave_f1800.png` confirmant l'onde fluide et les fondus couleur ; désactivation propre vérifiée (`hb=0` à `f=3000`, `FLOW_DONE` à `f=3600`, retour `Field` pixel-perfect `diag_warp_wave_cleanup_f4200.png`). Ne prouve pas encore un déclenchement Warp naturel en jeu.
- **Cinématique Téléporteur (`Place 8`, diagnostic forcé)** : `build/diag_place8.gba` (wrapper `quick_save_return`) vérifie le décor des deux téléporteurs, Taban, la foule et Crono, la boîte de dialogue proportionnelle (`diag_place8_f720.png`, `diag_place8_cut_16.png` : `TABAN: ...and you'll get teleported here!`) et la reprise du contrôle à la fermeture (`diag_place8_cut_39.png`).
- **`SCENE_TITLE` (`scene_number == 2`, diagnostic forcé)** : `build/diag_scene_title.gba` confirme l'exécution des scripts `scene_core` (`fw=SceneFrameWork`, `scene=2`, `light=15`) et le chargement du pendule doré 8bpp à droite (`diag_scene_title_f1200.png`). La mise en page Mode 7 n'est pas adaptée puisque `src/gba_title_screen.c` assure déjà l'écran titre Mode 1 natif GBA.
- **Vérifications croisées** : `tools/test_leene_progress.py --north-gate` **`[PASS]`**, `tools/test_scene_future.py` **`[PASS]`**, et `tools/test_battle_transition.py` **`[PASS]`** (`battle_live_ready.png`, `battle_live_enemy_defeated.png`, `battle_live_field_return.png`).
- **Sous-cartes Foire Millénaire (diagnostics forcés)** : `Place 6` (Gato, `diag_place6.png`), `Place 7` (concours de boisson & scène, `diag_place7.png`), `Place 8` (Téléporteur) et `Place 434` (Tente de Norstein Bekkler, `diag_place434.png`) toutes rendues pixel-perfect avec musique active (`RMS = 4364..4844`).
- **Exploration `Place 439` (`0x1B7`) & `Place 5` (`0x005`)** : offsets ARM exacts vérifiés (`drawing_state=0x21`, `solid=0x1F`, `on_screen=0x31`, `in_picture=0x32`, `has_sprites=0x3E`). Les 2 spectateurs de l'escalier nord (`obj[16/17]`) répondent bien `"They're still setting up."` (`place439_spectator_full.png`). Sorties vérifiées : `Place 439` `0→Place 5`, `1→Place 8` (Telepod), `2→Place 6`, `3→Place 7` ; retour naturel `Place 439 → Place 5` vérifié (`place5_fountain_event.png`). La ligne verticale entre `col=34..35` (`marle_found_01.png`) correspond aux vraies tuiles de clôture natives (`L0=0x11C/0x031/0x068`). Le script `0x4A` de `Place 439` place bien `obj[3]` (Marle) en `(33,8)` et la masque (`0x054C: 8B 21 08 91`) tant que `story[0x54] & 0x40 == 0` (`obj[3]` `fn[2]` en `0x064B` pose le bit 6). Reste à identifier l'événement initial qui déclenche `story[0x54] |= 0x40` / l'entrée dans la rencontre de Marle.

### Escalier nord de Leene Square : table des bordures corrigée après 8cf865a

Le parcours naturel atteignait Place 439 (0x1B7), puis semblait bloqué à (392,330). Le CPU continuait en réalité dans MapSidesFit/MapDrawNumber, avec des données de bordure invalides. Dans gba_data_pack.c, side_set_of_place était redéclaré const u8* et pointait sur 512 octets, alors que le header natif impose const u16* et 512 entrées. Les lieux 256..511 lisaient hors tableau : l'état bloqué donnait 0xFF00 pour le lieu 439 au lieu de PLACE_HAS_NO_SIDES=0xFFFF.

Le shim inclut désormais le header natif et fournit une table constante de 512 u16 en ROM. Cela supprime aussi 512 octets de BSS IWRAM. test_realgame contrôle les 512 sentinelles et leur placement intégral en ROM. Build principal 16 798 108 octets, header 0x96/checksum 0xF0, EWRAM end 0x0203F8E4 (1 820 libres), IWRAM data_end 0x030068F0 (5 648 octets de pile), `[ALL PASS]`. Capture maison inchangée, hash 50dc7a1047.

Preuve live sur le correctif : parcours depuis Title avec touches uniquement jusqu'à Place 5, contournement de la fontaine puis du stand, passage naturel dans Place 439 et poursuite au-delà du blocage jusqu'à (392,247), contrôle actif, dialogue 0. Capture inspectée leene_north_fixed.png. Poursuite au nord observée ensuite jusqu'à (392,94), devant les stands. La rencontre avec Marle n'est pas encore validée. Le scénario reproductible est `python tools/test_leene_progress.py --north-gate` ; il exige le lieu 0x1B7 et y<300, et produit leene_progress_north_gate.png.

Les anciens états build/leene_north_gate.state et leene_upper_square.state correspondent à l'ancien couple ROM/ELF, conservé dans build/diag_leene_before.gba/.elf. Ne pas les restaurer dans le nouveau build. Les nouveaux checkpoints leene_north_fixed.state et leene_upper_natural_next.state correspondent au correctif courant. Tous restent locaux et ignorés par Git.

### Progression naturelle jusqu'à Leene Square après c9d599d

`tools/test_leene_progress.py` rejoue maintenant, sans écriture mémoire ni état forcé, Title → dialogues Mom → nommage Lucca (une lettre saisie par le test) → contrôle Field → sortie sud de la maison → World → marche autour des bâtiments de Truce → entrée Place 5. Les coordonnées de la sortie World sont (26,14) en grandes tuiles, mais il faut atteindre le point marqué (424,224), pas simplement (424,232), pour que exit_found vaille 9. Un trajet direct nord rencontre d'autres bâtiments. L'ancien tools/test_world_exit.py non suivi reste intact.

Ce parcours a révélé un défaut des grandes cartes Field — le chargeur limitait width_px/height_px à 512, alors que Crono arrive à Leene Square vers (392,735). Le joueur était hors caméra. Les dimensions réelles sont désormais conservées et gba_field_stream_layers publie la fenêtre 32×22 tuiles dans l'anneau GBA 64×64 à partir de field_map.tiles et du tileset ROM. Cela suit les métatuiles modifiées par les scripts sans nouvelle copie de carte en RAM. La différence de scroll des couches natives est conservée. Le streaming démarre seulement au franchissement de la feuille initiale de 512×512, puis reste actif pour revenir dans cette zone. gba_field_rom.c est recompilé par build_realgame.ps1.

Preuves — build principal 16 797 100 octets, header 0x96/checksum 0xF0, EWRAM libre 1 820 octets et pile libre 5 136 octets, test_realgame `[ALL PASS]`. Image maison restaurée au hash 50dc7a1047 après optimisation du chemin des petites cartes. Test naturel exécuté avec succès deux fois sur le correctif final. Il vérifie Place 5, framework Field et position du leader dans le viewport à partir des scrolls matériels. Capture inspectée `leene_progress_natural.png` — Crono visible sur le chemin sud de Leene Square. Les performances des grandes cartes et les autres agencements restent à mesurer ; aucune validation globale des 512 lieux n'est déduite de ce cas.

Reprendre ensuite la rencontre avec Marle et la progression de la fête jusqu'au téléporteur, puis le portail et le déclenchement naturel du combat à Truce Canyon. Warp reste sans shear graphique et SceneTitle reste à adapter.

### Remappage `MENU_SAVE` (`FRONT_CHAPTERS` / `FRONT_SLOT_NUMBERS`) (29 décembre 2026)

- Ajout de `menu_front_remap_tile()` dans `src/gba_picture.c` pour remapper les colonnes visibles de `FRONT_CHAPTERS` (`0x1C0..0x27F`) et `FRONT_SLOT_NUMBERS` (`0x280..0x33F`) dans la zone libre `CBB 2` (`256..375`, **`0 B` RAM**, sans toucher `SBB 22` à l'indice `384`).
- Les textes natifs (`"No data"`) apparaissent désormais dans `MENU_SAVE` (`sram_02_save_screen.png`). L'alignement vertical/couleur exact des lignes de texte `No data` reste à affiner.
- Mise à jour mineure `hold=6 → hold=12` dans `tools/test_sram_roundtrip.py` et `tools/test_leene_progress.py` pour franchir de façon fiable l'appui `A` du menu de nommage.
- Build principal : `16 799 436 B` (`text=16 744 540`, **`+280 B`**, **`0 B` RAM**), header `0xB2=0x96`, `0xBD=0xF0`, `EWRAM end=0x0203F8E4` (`1 820 B` libres), `IWRAM data_end=0x03006958` (`5 544 B` pile libres).
- Suites au vert : `test_realgame.py` **`[ALL PASS]`**, `test_sram_roundtrip.py` **`[PASS]`**, `test_leene_progress.py --north-gate` **`[PASS]`**.

### Priorité des sprites `FieldObject` — portail de `Place 8` corrigé (29 décembre 2026)

- **Cause racine vérifiée** : dans `Place 8`, les objets du portail temporel (`obj[27]` et `obj[28]`, `fig=0x83`) sont placés à `(136, 47)` avec `upper_priority=0, lower_priority=0`, alors que Crono/Taban/Lucca ont `2/3`. `render_field_sprites()` dans `src/real_main.c` forçait `ATTR2_PRIO(1)` pour tous les sprites, faisant ressortir le portail bleu par-dessus les arbres avant sa cinématique.
- **Correctif `src/real_main.c`** : calcul de `gba_prio = (o->lower_priority >= 2u || o->upper_priority >= 2u) ? 1u : (u8)(3u - (o->lower_priority & 3u));` (**`+56 B` text**, **`0 B` RAM**). Les objets à priorité `0` passent en `ATTR2_PRIO(3)` derrière `BG0` et `BG1`.
- **Preuves** :
  - Build principal : `16 799 164 B` (`text=16 744 260`, `data=54 888`, `bss=406 095`), header `0xB2=0x96`, `0xBD=0xF0`, `EWRAM end=0x0203F8E4` (`1 820 B` libres), `IWRAM data_end=0x03006958` (`5 544 B` pile libres).
  - `python tools/test_realgame.py` → **`[ALL PASS]`** (`reg_02_house.png` hash inchangé `074bb95ee5`).
  - `python tools/test_leene_progress.py --north-gate` → **`[PASS]`**.
  - Diagnostic `Place 8` (supprimé) : **`diag_p8_portal_FIXED.png`** — les téléporteurs, Lucca, Crono et les arbres sont rendus exactement comme sur SNES, sans cercle bleu prématuré.
  - Vérifications complémentaires sur `eb3aa8a` : `test_sram_roundtrip.py` **`[PASS]`**, `Place 113` (`diag_p113_eb3aa8a.png`, pixel-perfect, `obj[9/10]` à `prio=(0,0)`), `SCENE_WARP` (`diag_warp_wave.gba`) `f=1200 hb=1 → f=3000 hb=0 → f=3600 NULL(Field) hb=0`.

### Rechargement VRAM `World` à la fermeture de `MENU_MAIN` (29 décembre 2026)

- **Bug critique trouvé et corrigé** : fermer `MENU_MAIN` (`B`) pour revenir sur `World 1000 AD` laissait les tuiles `menu_tiles` dans `CBB 0` (`world_after_menu_close.png` : décor entièrement corrompu par la police/icônes du menu).
- **Correctif (`src/gba_picture.c`, `src/real_main.c`)** : ajout de `gba_world_reload_vram()` appelé à la transition `MenuFrameWork → WorldFrameWork`, rechargeant `world_tile_blocks`, `world_sprite_blocks` et `WorldLoadParty()` (**`+152 B` text**, **`0 B` RAM**).
- **Preuves** :
  - ROM : `16 799 100 B` (`16.02 MB / 32.00 MB`), header `0xB2=0x96`, `0xBD=0xF0`, `EWRAM end=0x0203F8E4` (`1 820 B` libres), `IWRAM data_end=0x03006958` (`5 544 B` pile libres).
  - `python tools/test_realgame.py` → **`[ALL PASS]`**.
  - `World → L+R MENU_MAIN → B → WorldFrameWork` → **`[PASS]`** (`world_after_menu_close_PERFECT.png` : décor et sprite de Crono restaurés pixel-perfect).
  - Transitions croisées sur `189b7b8` → **`3/3 [PASS]`** : `House → MENU_MAIN → B → FieldFrameWork` (`trans_house_after_menu.png`), `World → MENU_MAIN (Settings) → B → WorldFrameWork` (`trans_world_after_settings_close.png`), `World (post-menu) → Place 5` (`trans_world_menu_then_place5.png`) — zéro fuite VRAM ou palette.

### Suppression des artefacts VRAM de `MENU_SAVE` (29 décembre 2026)

- Cause racine vérifiée dans `task-5162` : `BG2` (`SBB 22`, `menu_front_tiles`) référençait les indices `0x1C0..0x27F` (`FRONT_CHAPTERS[0..2]` = `448..639`), qui pointent directement dans les tilemaps **`se_mem[22..24]`** de la GBA (affichées sous forme de barres verticales dans les slots vides 2 et 3).
- Correctif `src/gba_picture.c` : `write_cell_vram(22u, ...)` masque désormais tout indice `>= 384u` en mode Menu (`0u` transparent).
- Build principal : `16 798 956 B` (`text=16 744 052`, **`+32 B`**, **`0 B` RAM**), header `0xB2=0x96`, `0xBD=0xF0`, `EWRAM end=0x0203F8E4` (`1 820 B` libres), `IWRAM data_end=0x03006958` (`5 544 B` pile libres).
- Suites au vert : `test_realgame.py` **`[ALL PASS]`**, `test_sram_roundtrip.py` **`[PASS]`** (`sram_02_save_screen.png` propre sur les 3 emplacements, plus aucune barre verticale ; `sram_04_restored_world.png` pixel-perfect), `test_leene_progress.py --north-gate` **`[PASS]`**.

### Protection `SBB 22` / `CBB 2` et cartes `2300 AD` / `65M BC` / `12k BC` (29 décembre 2026)

1. **Correctif `src/gba_picture.c`** :
   - Les tuiles 2bpp `menu_front_tiles` / `world_layer_3_tiles` / `effect_layer_tiles` / `scene_over_tiles` étaient copiées dans `CBB 2` jusqu'à `< 512`, alors que la tilemap `BG2` (`SBB 22`) commence à l'indice de tuile **`384` (`0x180`)**. Borne abaissée à **`< 384u`** pour éliminer tout risque d'écrasement de `se_mem[22]`.
   - `map_put` et `map_fill` utilisent désormais `picture.layer[LAYER_3].first_tile` (au lieu de `LAYER_2`) lorsque `sbb == 22u`.
   - Build principal : `16 798 924 B` (`+8 B` text, **`0 B` RAM**), header `0xB2=0x96`, `0xBD=0xF0`, `EWRAM end=0x0203F8E4` (`1 820 B` libres), `IWRAM data_end=0x03006958` (`5 544 B` pile libres).
   - `python tools/test_realgame.py` → **`[ALL PASS]`**.
   - `python tools/test_sram_roundtrip.py` → **`[PASS]`** (`game1.sav` `CTS1` `1824 B`, `sram_04_restored_world.png` pixel-perfect).
   - `python tools/test_leene_progress.py --north-gate` → **`[PASS]`**.
   - Note : les barres verticales des emplacements vides 2/3 de `sram_02_save_screen.png` proviennent en fait de **`BG1` (`se_mem[24]`, tuiles `0x304..0x3A1`)**, non de `BG2` ; à vérifier sur `menu_tiles` au prochain jalon.
2. **Cartes des autres époques vérifiées visuellement** (fixtures temporaires supprimées) :
   - `Place 260` (`bg1_front=1`, neige/falaise) : `diag_p260.png` — conforme.
   - `Place 315` (`bg1_front=0`, ruines/palais) : `diag_p315.png` — conforme.
   - `Place 405` (`bg1_front=0`, Black Omen / Zeal) : `diag_p405.png` — conforme.

### Validation SRAM `CTS1` bout en bout sur `8a5e22a` (29 décembre 2026)

Nouveau test automatisé reproductible `tools/test_sram_roundtrip.py` (`Title → Maison Place 1 → nommage Lucca → sortie World 1000 AD → accord L+R → MENU_MAIN → icône Save (5× RIGHT) → game1.sav → redémarrage à froid → CONTINUER`) :
- **`[PASS] Saved game1.sav: magic=CTS1, payload=1824 B`** (`sram_01_menu_main.png` conforme : portrait Crono, `Lightning`, `Wood Sword`, `Hide Cap`, `Hide Tunic`, `Bandana`, `PWR 5 SPD 13`).
- **`[PASS] Cold restart -> CONTINUE restored WorldFrameWork`** (`sram_03_title_continue.png` et `sram_04b_world_after_300f.png` inspectés : `World 1000 AD` pixel-perfect après la fin du fondu d'entrée — mer bleue, mouettes, Leene Square, village).
- Défaut visuel mineur relevé sur `sram_02_save_screen.png` / `sram_02_settled.png` : les emplacements vides 2 et 3 de l'écran `SAVE` affichent des barres verticales (tuiles de texte/fond à vérifier côté `gba_picture.c`).

### Priorité dynamique `BG0`/`BG1` par carte Field — `Place 112` corrigé (29 décembre 2026)

Cause racine trouvée par rendu séparé `BG0`/`BG1` de `Place 112` (`place112_bg0_only.png`, `place112_bg1_only.png`, `place112_bg1_OVER_bg0.png`) :
- En mode 1 SNES, l'ordre des plans dépend de la priorité par cellule (`L2(p=0) < L1(p=0) < L2(p=1) < L1(p=1)`). La GBA Mode 0 n'ayant pas de bit de priorité par cellule, une priorité figée `BG0 > BG1` masquait sur `Place 112` l'échelle de corde, les arbres d'automne et les bords de falaise portés par `BG1` (`LAYER_2`).
- À l'inverse, `Place 1`, `Place 2`, `Place 5`, `Place 8`, `Place 113` et `Place 439` exigent `BG0 > BG1` (table, canapé, pendule, drapeaux).
- Mesure exacte sur les tuiles superposées non vides (`mt0 != 0 && mt1 != 0`) :
  - `Place 1/2` : `L2>L1=1, L1>L2=271` → `BG0_FRONT`
  - `Place 5` : `L2>L1=8, L1>L2=318` → `BG0_FRONT`
  - `Place 8` : `L2>L1=3, L1>L2=53` → `BG0_FRONT`
  - `Place 112` : `L2>L1=299, L1>L2=5` → **`BG1_FRONT`**
  - `Place 113` : `L2>L1=0, L1>L2=139` → `BG0_FRONT`
  - `Place 439` : `L2>L1=31, L1>L2=186` → `BG0_FRONT`

Correctif implémenté dans `include/gba_field_rom.h`, `src/gba_field_rom.c` et `src/real_main.c` (`gba_field_bg1_front()` calculé à chaque chargement de carte, **1 octet** static, **`0 B` d'EWRAM/pile en plus**) :
- Build principal : `16 798 908 B` (`text=16 744 012`, `data=54 888`, `bss=406 095`), header `0xB2=0x96`, `0xBD=0xF0`, `EWRAM end=0x0203F8E4` (`1 820 B` libres), `IWRAM data_end=0x03006958` (`5 544 B` pile libres).
- `python tools/test_realgame.py` → **`[ALL PASS]`** (`reg_02_house.png` inspecté, conforme — table/canapé/pendule impeccables).
- `python tools/test_leene_progress.py --north-gate` → **`[PASS]`** (`leene_progress_north_gate.png` inspecté, conforme — drapeaux/arches/escalier impeccables).
- Diagnostic `diag_place112.gba` (supprimé après vérification) : `s_bg1_front = 1`, `diag_place112_PERFECT.png` inspecté — échelle, falaises, arbres d'automne et rocher fleuri pixel-perfect.

- **Audit des 512 cartes (`gba_field_bg1_front`)** : `BG0_FRONT = 444`, **`BG1_FRONT = 51`** (dont `112`, `125`, `127`, `128`, `142..144`, `177..183`), `skipped = 17` (sans tileset). Zéro débordement.
- **Sortie `Place 112` → `World 600 AD` vérifiée** (fixture `diag_p112_exit.gba`, supprimée) : marche sud depuis `(19, 29)` → transition vers **`WorldFrameWork`** (`diag_p112_south.png`, `diag_world_600ad_exit.png` : Truce Canyon derrière Crono, Truce Village 600 AD en bas à gauche, rendu pixel-perfect).
- **Cartes `600 AD` vérifiées visuellement** (fixtures temporaires supprimées) : `Place 114` (`bg1_front=0`, taverne `diag_p114.png`), `Place 119` (`bg1_front=0`, forêt `diag_p119.png`), `Place 125` (`bg1_front=1`, château/cathédrale `diag_p125.png`) — toutes pixel-perfect.

### Streaming grandes cartes Field et sortie Truce Canyon → Place 112 (29 décembre 2026)

1. **Sortie naturelle de `Place 113` (`Truce Canyon Est`)** : depuis `build/truce_canyon_explore.state`, marche vers le nord (`y=145`) puis l'ouest jusqu'à `exit[0]` (`x=0`) → transition naturelle vers **`Place 112` (`0x70`, Truce Canyon Ouest)** à `(488, 215)` (`world_600AD_NATURAL.png`).
2. **Correctif `src/gba_field_rom.c` (`fits_512`)** : `gba_field_stream_layers` ignorait les grandes cartes (`> 512×512 px`) tant que `camera_x <= 272 && camera_y <= 352`. Ajout du test `fits_512` (`columns <= 32 && rows <= 32` sur les deux couches) pour streamer systématiquement toute carte `> 512 px`.
   - Build principal : `16 798 668 B` (`+32 B` text, **`0 B` RAM**), header `0xB2=0x96`, `0xBD=0xF0`, `EWRAM end=0x0203F8E4` (`1 820 B` libres), `IWRAM data_end=0x03006958` (`5 544 B` pile libres).
   - `python tools/test_realgame.py` → **`[ALL PASS]`** (`reg_02_house.png` inspecté, conforme ; hash actualisé `50dc7a1047 → 36481210f3` avec streaming actif sur `Place 1` qui déclare `64×64` tuiles).
   - `python tools/test_leene_progress.py --north-gate` → **`[PASS]`** (`leene_progress_natural.png` et `leene_progress_north_gate.png` inspectés, conformes).
3. **Diagnostic `Place 112` (`diag_place112.gba`, non versionné)** : `L0=32×64`, `L1=32×32`, `ground_sheet_sets[20]=[58,59,60,255,255,255]`, `side_set_of_place[112]=0xFFFF`, `CBB0` bien chargé (`sheet 60` + `0x3E0..0x3FF`). Les tuiles `16×16` mélangées visibles sur `diag_place112_FIXED.png` (rivière / bas-droite `BG0`/`BG1`) ne viennent donc pas de `fits_512`, mais d'un défaut de priorité **par cellule** (`cell->priority` SNES non représentable nativement en Mode 0 GBA) ou d'un décalage `BG0`/`BG1` propre à `Place 112`. À investiguer au prochain jalon avant de poursuivre `Place 112 → World 600 AD`.

### Progression naturelle complète jusqu'en 600 AD et 1er combat gagné (29 décembre 2026)

Progression **100 % naturelle** depuis une nouvelle partie (aucune édition de savestate, aucun flag forcé, aucun warp forcé — uniquement les boutons GBA), sur la ROM `build/ct_gba_realgame.gba` issue de `0264b4a` / `e6a9901` :

1. **Déblocage du Téléporteur (`Place 5`)** : depuis `build/marle_FOLLOWING_crono.state` (`Place 439`), retour sud vers `Place 5` (`story[0x55]=0x0c`), dialogue naturel avec la petite fille près de la fontaine (`obj[22]` à `(344, 534)`, texte *« This is Leene Square. »* / *« A's device is all set up. »*), activant naturellement **`story[0x55]=0x8c`** (bit 7). Captures inspectées : `place5_marle_telepod_unlock.png`, `place5_test_seller.png`, `place5_girl_done.png`.
2. **Scène des bonbons (`Place 439`)** : retour nord vers `Place 439`, les deux spectateurs devant le Téléporteur sont bien cachés. Déclenchement naturel à `(392, 55)` de la scène des bonbons (*« AA: Hold your horses! I want to get some candy. »*), attente sans bouger (*« AA: Give me just a second! »*) jusqu'à `story[0x55]=0x84` et retour de Marle dans l'équipe (`obj[3] = (456, 111)`). Captures inspectées : `place8_NATURAL_entry.png`, `marle_candy_ready.png`, `place8_NATURAL_ACTUALLY_INSIDE.png`.
3. **Exposition du Téléporteur (`Place 8`) et Portail Temporel** :
   - Entrée naturelle dans `Place 8` à `(136, 191)` (`place8_NATURAL_SUCCESS.png`), discours *« Super Dimension Warp »* (`place8_lucca_talk.png`).
   - Dialogue avec Lucca (`story[0x00]: 0x08 → 0x0a`), téléportation de Crono du pod gauche `(72, 95)` vers le pod droit `(184, 95)` (`place8_AFTER_CRONO_TELEPORT.png`).
   - Dialogue avec Marle (`obj[4]`), disparition de Marle dans le Portail Temporel avec étincelles et pendentif au sol sur le pod gauche (`place8_MARLE_SUCKED_IN.png`), explication de Lucca (*« The warp field se... »*, `story[0x00]=0x0c`, `place8_PENDANT_ON_FLOOR.png`).
   - Récupération du pendentif et saut dans le Portail Temporel → transition naturelle vers **`Place 113` (`0x71`, Truce Canyon `600 AD`)** (`truce_canyon_600AD_NATURAL.png`).
4. **Premier combat naturel `Field → Battle → Field` (`Place 0x71`, Truce Canyon)** :
   - Descente dans Truce Canyon (`(136, 127) → (136, 143)`), déclenchement naturel de **`BattleGfxFrameWork`** contre **`3 × Blue Imp`** (`HPs=[70, 0, 0, 13, 13, 13]`, `battle_NATURAL_ACTIVE.png`, `battle_NATURAL_MENU.png`).
   - Combats au tour par tour avec `BTN_A` (`hold=30`) : défaite du 1er Blue Imp (`[65, 0, 0, 0, 13, 13]`), du 2e (`[61, 0, 0, 0, 0, 13]`), puis du 3e (`[57, 0, 0, 0, 0, 0]`).
   - Retour naturel sur **`FieldFrameWork`**, `Place 113` (`0x71`), Crono debout dans Truce Canyon à `57/70 HP` (`battle_NATURAL_VICTORY_CONFIRMED.png`).

### Alignement intro GBA sur `title_screen.c` SNES (`src/gba_title_screen.c`, 29 décembre 2026)

- Comparaison directe avec `native/ct/src/scene/title_screen.c` et ajout à `0 B` d'EWRAM :
  - **Amortissement complet du pendule** (`amp: 4800 → 0` sur `360` frames, fidèle à `SceneTitleSwing`).
  - **Arc de cercle trigonométrique** pour l'arrivée du `C` (`68` frames, fidèle à `SceneTitleWheelIn`).
  - **Flash jaune/doré** de la palette logo à l'apparition de `TITLE_LINE` (`tick=48..63`, fidèle à `SceneTitleColoursTwo`).
  - **Fondu d'entrée (`0 → 15`) et fondu de sortie (`15 → 0`)** sur `A`/`START` (`SceneTitleLeaveByButton`).
- **Validation** (`task-6214`) : `build/ct_gba_realgame.gba` **`16,793,572 B`** (`0xB2=0x96`, `0xBD=0xF0`, `EWRAM 10,972 B` libres, `stack 5,544 B` libres) ; `test_realgame.py` **`[ALL PASS]`**, `test_sram_roundtrip.py` **`[PASS]`** ; captures `intro_iso_f40_arc.png`, `intro_iso_f52_flash.png`, `intro_iso_f90_swing.png` et `reg_01_title.png` vérifiées.

- **Fix position pendule à gauche (fidèle SNES)** (`src/gba_title_screen.c`, `task-6239`, `task-6250`) : le pivot du pendule est désormais **fixe sur la gauche** (`pend_piv_x = 50`, aligné sur `centre_x = 0x20` de `title_screen.c`), sans dérive vers le centre-droit. Phase 1 (`tick=0..59`) : pendule seul oscillant à gauche ; puis arc du `C` (`tick>=60`), flash doré, glissement de `CHRONO TRIGGER` (`emblem_rest_x=46`, `x_shift=-10`, `word_scroll_x=-2`). Captures `intro_left_f55.png`, `intro_left_f95.png`, `intro_left_f140.png`, `intro_left_final.png` vérifiées. ROM **`16,793,396 B`** (`EWRAM 10,972 B` libres, `stack 5,544 B` libres), `test_realgame.py` **`[ALL PASS]`**.

### Attract mode / démo automatique (`src/gba_title_screen.c`, `src/real_main.c`, 29 décembre 2026)

- Après `720` frames (`~12 s`) sans appui sur l'écran d'accueil, `gba_run_title_demo()` (`0 B` d'EWRAM supplémentaire, réutilise `s_place_cache`) enchaîne `4` cartes iconiques (`5` Leene Square, `112` Truce Canyon, `340` Ocean Palace, `10` labo de Lucca) en panoramique musical avec fondu d'entrée/sortie et bandeau `DEMO`.
- Retour instantané à l'écran titre sur `A`/`START`/`B` ou en fin de boucle.
- **Mode plein écran sans bandeau `DEMO`** (`src/real_main.c`, `task-6190`) : bandeau retiré pour fidélité SNES (`demo_v3_ocean.png`, `non-black=12800`, plein écran).
- **Validation** (`task-6190`) : `build/ct_gba_realgame.gba` **`16,793,188 B`** (`0xB2=0x96`, `0xBD=0xF0`, `EWRAM 10,972 B` libres, `stack 5,544 B` libres), `test_realgame.py` **`[ALL PASS]`**.

### Panneau `Battle` `BG2` style Chrono Trigger (`src/gba_picture.c`, 29 décembre 2026)

- Remplacé le fond noir pur (`colour 0`) des banques de texte `Battle` (`14`/`15`) par le **bleu nuit Chrono Trigger `RGB15(2, 3, 14)`** et ajouté un liseré de séparation net (tuile `371` dans `CBB 2`, `0 B` d'EWRAM) entre le HUD `BG2` et l'arène.
- **Validation** (`task-6120`) : `build/ct_gba_realgame.gba` **`16,792,588 B`** (`0xB2=0x96`, `0xBD=0xF0`, `EWRAM 10,972 B` libres, `stack 5,544 B` libres) ; `test_realgame.py` **`[ALL PASS]`** ; `test_battle_transition.py` **`[PASS]`** (`battle_live_ready.png` & `battle_live_enemy_defeated.png`, `non-black = 9255 → 12568`).

### Correctif écran titre & pendule affine (`src/gba_title_screen.c`, 29 décembre 2026)

- **Double bug corrigé** : `CBB 1` (`0x06004000`) restait vide (`0` octet non nul après `dma3_cpy` sur buffer pile) et le cadrage `tex_py = -28` poussait la boule du pendule (`y=144..215`) hors écran GBA (`160 px`).
- Remplacé `dma3_fill`/`dma3_cpy` par des copies 16-bit directes `vram_zero16`/`vram_copy16`, ajouté `scale_q8 = 435` (`1.7×`) pour faire tenir toute la chaîne et la boule dorée au-dessus du menu, et centré l'ensemble de `+24 px` (`x_shift = 16`, `emblem_rest_x = 72`, `piv_x = 80`, `word_scroll_x = -24`).
- **Résultats vérifiés** (`task-6052`, `task-6064`) :
  - `CBB1_nz = 0 → 3090`, `SBB24_nz = 59 → 82` (82/82 cellules de `title_pendulum_map`).
  - Oscillation confirmée sur `title_anim_f50.png`, `title_anim_f90.png`, `title_anim_f160.png`.
  - `reg_01_title.png` et `sram_03_title_continue.png` : pendule doré net derrière `C`/`T`, `CHRONO TRIGGER` parfaitement centré sur `240 px`, musique `0x30` (`RMS=337.1`), `0 B` d'EWRAM ajouté.
  - ROM : **`16,792,476 B`** (`0xB2=0x96`, `0xBD=0xF0`), `EWRAM end = 0x0203D524` (`10,972 B` libres), `stack = 5,544 B` libres.
  - `test_realgame.py` **`[ALL PASS]`**, `test_sram_roundtrip.py` **`[PASS]`**.

- **Polish menu titre** ([src/gba_ui.c](file:///D:/CT/native/gba/src/gba_ui.c), ajouté à [build_realgame.ps1](file:///D:/CT/native/gba/build_realgame.ps1)) : libellés épurés `> NOUVELLE PARTIE` / `> CONTINUER`, boîte abaissée à `row 14` et centrée (`col 5..24`) pour laisser respirer le pendule doré et le logo `TRIGGER`. ROM **`16,792,348 B`** (`0xB2=0x96`, `0xBD=0xF0`, `EWRAM 10,972 B` libres, `stack 5,544 B` libres), `test_realgame.py` **`[ALL PASS]`**, `test_sram_roundtrip.py` **`[PASS]`** (`reg_01_title.png`, `sram_03_title_continue.png`).

### Optimisation mémoire EWRAM (`+9 152 B` libres, 29 décembre 2026)

- [src/gba_state.c](file:///D:/CT/native/gba/src/gba_state.c) : `GBA_ARENA_BYTES` ramené de `32 Ko` à `24 Ko` (`btlgfx_screen_state` consomme `15 232 B` au pic, laissant **`9 344 B`** de marge interne). `gba_state` ajouté dans [build_realgame.ps1](file:///D:/CT/native/gba/build_realgame.ps1) pour une build reproductible.
- [src/gba_picture.c](file:///D:/CT/native/gba/src/gba_picture.c) : `s_line_scratch` (`win_edges`/`win_rows`) réduit de `256` à `226` lignes (`gba_window_bounds.h` borne à `0..223` + sentinelle `224`).
- **Résultats vérifiés** (`task-6015`, `task-6016`) :
  - ROM : **`16,792,252 B`** (`16.01 MB / 32.00 MB`, **`-8,192 B`**), `0xB2=0x96`, `0xBD=0xF0`.
  - **`EWRAM end = 0x0203D524` (`10,972 B` libres vs `1,820 B` avant, `×6` de marge)** ; `IWRAM data_end = 0x03006958` (`5,544 B` pile libres).
  - `test_realgame.py` **`[ALL PASS]`**, `test_sram_roundtrip.py` **`[PASS]`**, `test_leene_progress.py --north-gate` **`[PASS]`**, `test_battle_transition.py` **`[PASS]`** (relinké avec le nouvel `gba_state.o` + `gba_picture.o`).

### Vérification `SCENE_TITLE` (`build/diag_scene_title.gba`, 29 décembre 2026)

- Fixture locale `build/diag_scene_title.gba` (diagnostic forcé, non versionnée) : entre bien en `SceneFrameWork` (`frame_work.1`) à `f=1200..1800`.
- Capture inspectée `build/tests/diag_scene_title_f1200.png` (`non-black=1431`, identique à `f=1800`) : le **pendule doré natif 8bpp** s'affiche nettement, mais décalé à droite (`x ≈ 190 px`) faute de centrage `scroll_x` GBA `240×160`.
- **Boîte d'ère `MENU_SAVE`** (`sram_05_load_occupied.png`, `row 17..18, col 4..12`) : **corrigée** dans [src/gba_picture.c](file:///D:/CT/native/gba/src/gba_picture.c) en remplissant le trou `0x0000` de `BG2` (`r=16..19, c=0..15`) par `0x0100`. `sram_05_load_occupied.png` (`non-black=12720`) est désormais **100 % propre** : fond bleu nuit uniforme, 3 cadres gris continus, `1` `The Millennial Fair`, `2` `No data`, `3` `No data` sans aucun artefact.
- **Build & suites après fix** (`task-5826`) : `build/ct_gba_realgame.gba` **`16,800,332 B`** (`0xB2=0x96`, `0xBD=0xF0`, `EWRAM 1,820 B` libres, `stack 5,544 B` libres) ; `test_realgame.py` **`[ALL PASS]`**, `test_sram_roundtrip.py` **`[PASS]`** (`CTS1`, `1,824 B`).

### Vérifications autonomes (`08fba9d`, 29 décembre 2026)

- `python tools/test_leene_progress.py --north-gate` : **`[PASS]`** (Place `0x1B7`, `y=287`).
- `python tools/test_scene_future.py build/diag_future_centered.gba build/diag_future_centered.elf --state build/diag_future_centered_f2400.state` : **`[PASS]`** (Future → bouton → fondu → redémarrage → titre Mode 1).
- **`Battle` `Cyclone` complet** (`diag_btl_full.gba` temporaire avec le nouveau `gba_picture.o`, supprimée ensuite) : **`MP 8 → 6`**, **`Blue Imp` `HP 13 → 0`** (ennemi vaincu et disparu sur `btl_full_tech.png`, panneau noir `BG2` proprement au-dessus de Crono). Diagnostic forcé.
- **`Battle` `Tonic`** : menu `Tonic : 2 Item` confirmé ; sur ce timing, Crono `70 → 66 HP`, `8 MP`, `bag_counts[0]=2` (décrémentation non encore observée).
- **`MENU_SAVE` slot 1 occupé** (`sram_05_load_occupied.png`, capturé pendant `test_sram_roundtrip.py` `[PASS]`) : **corrigé** dans [src/gba_picture.c](file:///D:/CT/native/gba/src/gba_picture.c) en remplaçant les tuiles vides `992..1007` (`palette 0`) de `BG1` par le motif gris adjacent (`col 21`) sur les 3 slots (`r=2..12, c=22..25`) et `0` ailleurs. Les 3 slots (`1` `The Millennial Fair`, `2` `No data`, `3` `No data`) sont désormais 100 % continus et lisibles.
- **Validation après fix** (`task-5777`) : `build/ct_gba_realgame.gba` **`16,800,268 B`** (`0xB2=0x96`, `0xBD=0xF0`, `EWRAM 1,820 B` libres, `stack 5,544 B` libres) ; `test_realgame.py` **`[ALL PASS]`**, `test_leene_progress.py --north-gate` **`[PASS]`** (`Place 0x1B7`, `y=287`), `test_sram_roundtrip.py` **`[PASS]`** (`CTS1`, `1,824 B`).
- **Diagnostic `Tonic` (`tonic2_01_menu.png` / `tonic2_02_target.png`, fixture supprimée)** : menu `Tonic : 2 Item` et main de ciblage sur Crono bien visibles ; `bag_counts[0]` reste à `2` sur le timing `hold=60` testé (le `Blue Imp` avait attaqué entre-temps, `HP 70 → 65 → 66`).

### Audit visuel multi-époques (`17` lieux Field, 29 décembre 2026)

- Fixture temporaire `build/diag_place_audit.gba` (supprimée après test) utilisant `real_main.c` et `gba_picture.c` actuels avec `-Wl,--wrap=quick_save_return` pour charger chaque lieu (avec `s_last_place` vérifié égal à `req`). **Diagnostic forcé** (pas progression naturelle).
- **`17/17` lieux chargés en `field_frame_work.0` sans crash ni corruption de palette/tuiles** :
  - Lot 1 : `115` (`0x073`), `118` (`0x076`), `128` (`0x080`, ascenseur 2300 AD), `146` (`0x092`, montagnes/Denadoro), `152` (`0x098`), `155` (`0x09B`, cuisine Guardia Castle 600 AD), `160` (`0x0A0`, grotte/coffres).
  - Lot 2 : `121` (`0x079`, salle à manger Guardia Castle), `130` (`0x082`, escalier rouge), `135` (`0x087`, Zenan Bridge), `138` (`0x08A`, cuisine Guardia Castle 600 AD avec chef), `175` (`0x0AF`), `180` (`0x0B4`, escalier/gargouille Magus Castle), `185` (`0x0B9`), `250` (`0x0FA`, base 2300 AD avec boîte de dialogue ouverte), `290` (`0x122`, grotte), `425` (`0x1A9`, hutte 65M BC avec peaux de tigre).
- Lot 3 (`task-5846`, 29 décembre 2026) : `8` nouveaux lieux distincts chargés sans crash ni corruption sur `31410d2` — `200` (`0x0C8`, coffre scellé violet), `220` (`0x0DC`, usine/grilles 2300 AD), `270` (`0x10E`, Millennial Fair), `310` (`0x136`, Black Omen/Zeal), `340` (`0x154`, Ocean Palace / 2 statues Nu dorées), `360` (`0x168`, bibliothèque de Zeal), `380` (`0x17C`, grotte/lianes), `450` (`0x1C2`, Ocean Palace). (`240` et `400` restent sur `s_last_place=1`.) **Total : `25` lieux multi-époques vérifiés visuellement.**
- Lot 4 (`task-5897`, 29 décembre 2026) : `10` salles supplémentaires chargées sans crash ni corruption (`193..199, 201..203` : `0x0C1..0x0CB`, dont salles de coffre scellé `199`/`202` et grottes `195`/`197`).
- Lot 5 (`task-5929`, 29 décembre 2026) : `13/15` lieux supplémentaires OK (`20` Guardia Forest + save point, `40`, `60`, `100` Blackbird, `165`, `190`, `210`, `265`, `300`, `325` Black Omen, `390`, `440`, `470` ; `80` et `495` restent sur `s_last_place=1`).
- Lot 6 (`task-5963`, 29 décembre 2026) : `13/15` lieux supplémentaires OK (`10` labo de Lucca, `30`, `50` manoir du maire, `70`, `90`, `170`, `230`, `330` Ocean Palace, `350` grotte à torches, `370`, `410` Ocean Palace, `430`, `480` ; `280` et `460` restent sur `s_last_place=1`). **Total : `61` lieux multi-époques vérifiés visuellement sans crash ni corruption.**
- Non-régression sur `26cb367` (`task-5964`) : `test_sram_roundtrip.py` **`[PASS]`** (`CTS1`, `1,824 B`), `test_leene_progress.py --north-gate` **`[PASS]`** (`Place 0x1B7`, `y=287`).
- Garde de bornes `mt_count = tset_b.size / sizeof(MapTile)` ajouté dans `build_layer_64x64()` et `gba_field_load_place()` ([src/gba_field_rom.c](file:///D:/CT/native/gba/src/gba_field_rom.c)).
- `SCENE_TITLE` (`task-5843`, `task-5872`) : `scene_number=2`, `scene_light=15`, `scene_title_shows=1` confirmés sur `diag_scene_title.gba` (`title_screen.c:77` : `picture.layer[LAYER_2].scroll_x = -0xC0`).
- Item *Tonic* (`task-5881`) : `battle_items[0] = 0x80bd`, menu `Tonic : 2 Item` et main de ciblage sur Crono visibles, ATB en recharge (`tonic3_after.png`, `bag_counts[0]` encore `2` sur cette séquence).

### Diagnostic Battle Tech & Item (`build/diag_btl_tech.gba`, 29 décembre 2026)

- Fixture temporaire construite depuis `build/diag_btl_separated.c` (supprimée après test) avec `game.techniques_counted[0] = 1`, `game.techniques[0] = 0x80` (*Cyclone*), `game.bag_items[0] = 0xBD`, `game.bag_counts[0] = 2` (*Tonic*). Wrappers `--wrap=quick_save_return` et `--wrap=FieldPrepareBattle`. **Diagnostic forcé** (pas une rencontre naturelle).
- **Tech (`Cyclone`)** : ouverture via `DOWN` (`hold=30`) + `A` (`hold=60`) → `diag_btl_tech_menu.png` affiche `Cyclone` + `MP` ; confirmation → **`MP` passe de `8` à `6`**, Crono exécute l'animation de saut/croissant doré de `Cyclone` (`diag_btl_tech_after.png`).
- **Item (`Tonic`)** : ouverture via `2× DOWN` + `A` → `diag_btl_item_menu.png` affiche `Tonic : 2 Item` ; confirmation → `diag_btl_item_after.png` (début d'exécution/message, pas encore attendu jusqu'à la décrémentation de `bag_counts[0]`).
- **Observation visuelle mineure** : pendant le saut de `Cyclone`, le sprite `OBJ` de Crono passait devant le panneau noir `BG2` (`windows_low = 0`) — **corrigé** dans [src/gba_picture.c](file:///D:/CT/native/gba/src/gba_picture.c) en passant les sprites de combattants/effets (`sp->tile >= BATTLE_COMMON_TILES`) de `ATTR2_PRIO(0)` à `ATTR2_PRIO(1)` (la main/UI commune reste en priorité `0` devant `BG2`).
- **Validation après fix priorité** : `test_realgame.py` **`[ALL PASS]`** (`16,800,044 B`, `0xB2=0x96`, `0xBD=0xF0`, `EWRAM 1,820 B` libres, `stack 5,544 B` libres) ; `test_battle_transition.py` sur fixture temporaire relinkée avec `gba_picture.o` **`[PASS]`** (`battle_live_ready.png`, `battle_live_enemy_defeated.png` : la barre `BG2` reste au-dessus des combattants, la main reste visible).

### Correctif MENU_SAVE (`src/gba_picture.c`, 29 décembre 2026)

- **`menu_front_remap_tile()`** décalé de `256` (`0x100`, tuile vide de fond de `BG2`) vers **`257..370`** (`FRONT_CHAPTERS` `0x1C0..0x27F` sur `col < 17` → `257..358`, `FRONT_SLOT_NUMBERS` `0x280..0x33F` sur `col < 2` → `359..370`, toujours `< 384 / SBB 22`).
- **`tiles_changed()` / `tiles_clear()` / `tile_at()`** pour `menu_front_tiles` :
  - Utilisent **`write_tile_vram_4bpp()`** (au lieu de `write_text_tile_vram_4bpp()`) pour garder le pixel `0` transparent sur les cadres gris de `MENU_SAVE`.
  - Élargi la plage interceptée à `(first + count) > 0x1C0u && first < 0x340u` et ajouté `memset` dans `tiles_clear()`.
  - Isolé le tampon RAM de `menu_front_tiles` dans la moitié haute de `s_over_letters` (`142..255`) et empêché `tiles_changed()` de `menu_front_tiles` d'écraser les tuiles VRAM `>= 256` via `CT_TEXT_VRAM`.
- **Résultats observés** :
  - Build `build/ct_gba_realgame.gba` : `text=16 744 996`, `data=54 888`, `bss=406 095`, `ROM fixed!` (`EWRAM end=0x0203F8E4`, `1 820 B` libres ; `IWRAM data_end=0x03006958`, `5 544 B` pile libres).
  - `python tools/test_sram_roundtrip.py` : **`[PASS]`** (`CTS1`, `1824 B`, cold restart → `CONTINUE` → `WorldFrameWork`).
  - Inspection visuelle `build/tests/sram_02_save_screen.png` : **100 % propre** — fond bleu nuit net, cadres gris propres, `1`, `2`, `3` et les 3 `No data` transparents lisibles, main nette, zéro artefact.
  - **Cause et fix des lettres `"old"` / `"Y"`** : sur `MENU_SAVE`, le moteur natif pré-dessine la boîte `"Erase old save? / Yes / No"` sur `BG0` (`col 22..29`, `row 0..11`) en la cachant via HDMA tant que `menu_question_open == false`. `picture_send()` efface désormais ce rectangle dans `se_mem[28]` lorsque `menu_screen == 6 && !menu_question_open`.
  - Note : `test_realgame.py` et `test_leene_progress.py --north-gate` étaient `[ALL PASS]`/`[PASS]` sur l'itération précédente (`257..370` + `write_tile_vram_4bpp`) et seront relancés dans cette vérification.

Points visuels vérifiés après la progression naturelle (29 décembre 2026) :
- `marle_naming_screen.png` : **NON un bug**. Vérification directe de `menu_face_tiles`/`menu_face_colours` (`build/tests/all_8_menu_faces.png` + `menu_pictures.py`) : `member_row=1`, `BANK=0xFF0000`, `face[1]` provient directement des octets bruts consécutifs de `Chrono Trigger (USA).sfc` (portrait officiel de Marle, `face[5]` étant Ayla).
- `place8_lucca_talk.png` : **NON un bug**. `BG2` (`rows 1..10`) contient intégralement les 4 lignes non rognées ; la 1re ligne était simplement en cours d'animation de scroll natif lors de la capture.
- `Place 8` / `Place 113` : le cercle bleu du portail temporel (`OAM[28..39]`, `pal 7/8`, `prio=1`) s'affiche de façon prématurée/persistante en haut de l'écran avant sa séquence scriptée (défaut visuel mineur non bloquant).
- `battle_NATURAL_MENU.png` : texte `Att. mp` hérité littéralement de `s_battle_window_text[1]` côté moteur natif (`native/ct`).

### Scène Future, scripts communs et état courant après ff96df1

Sortie Future vérifiée ensuite — le premier appui A à f2400 précède la fin de SCRIPT_LOOP_FRAMES (commande 357), puis le script atteint sa boucle d'attente 359. Le second appui entraîne le fondu, system_restart et le titre GBA Mode 1. `tools/test_scene_future.py` vérifie scene_number 7/light 15 au départ, puis Mode 1/light 0 et demande restart consommée, avec capture `future_live_title_return.png`. Test exécuté avec le couple ROM/ELF diag_future_centered et son état f2400, en rendant une frame après restauration pour rafraîchir le framebuffer Python.

Diagnostic Warp — construit depuis real_main actuel, demande forcée SCENE_WARP | SCENE_KEEPS_PICTURE après la phase Field initiale. À f1200..3000, framework Scene actif, luminosité 15 et chaîne Flow valide. À f3600, le wrapper a observé SceneRun == FLOW_DONE puis relancé GameMain, framework Field rétabli et chaîne 2 niveaux (`diag_warp_flow_f3600.png`). Les changements de couleurs sont observés, mais la déformation de colonnes reste absente car SceneWarpSendColumns est encore vide. Ce diagnostic ne prouve pas une transition naturelle ni le retour via le caller Field original.

Après ces tests, build principal et test_realgame relancés. Pas de nouveau changement ROM dans cette étape. Les prochains travaux graphiques concernent le shear du Warp et SceneTitle ; conserver les distinctions entre fin de script et fidélité visuelle.

Le pack omettait entièrement `convert.scene_core`, alors que data_load appelait data_bind_scene_core. Les pointeurs scene_scripts/scene_script_starts étaient nuls ; la stabilité de SceneFrameWork ne prouvait pas l'exécution des scripts. Le convertisseur est maintenant inclus. Le pack local contient 14 334 576 octets et 426 sections (32 modules). L'index et le blob assembleur sont recompilés à chaque build. La régression contrôle désormais dans le savestate que les six tables scene_core pointent dans la ROM. L'identifiant mémoire libretro 2 n'a pas fourni la bonne vue IWRAM dans cet essai ; utiliser les offsets vérifiés du savestate.

Rendu Future — scene_fine_tiles est transféré en 8bpp réel dans CBB0 et BG0 passe en 8bpp. Les 256 couleurs BG sont copiées. SceneMapPut publie directement chaque cellule avec map_put, car les écritures successives via map_at scratch perdaient les cartes. scene_video.o est recompilé en renommant sa fonction SceneMapPut pour conserver les autres fonctions natives sans doublon. Les cartes scene_maps sont reconnues avant l'affectation de picture.layer. Le cadrage centre BG0 et les sprites de Future avec un décalage 8 pixels horizontal et 32 vertical. Le chemin de retour Field réactive BG0/BG1/BG2 en 4bpp.

Musique — le séquenceur conserve maintenant EVENT_MARK et SoundSongMark le renvoie, avec remise à zéro lors du changement de morceau. Ce chemin n'a pas encore été testé sur une attente de marqueur non nul. Il ne faut pas attribuer le déblocage de Future à ce changement ; l'absence des scripts scene_core était le défaut prouvé.

Preuve live — diagnostic `diag_future_centered` construit depuis real_main avec transition forcée vers SCENE_FUTURE après la phase Field initiale. À f2400, scene_number 7, scene_light 15, framework Scene actif et main_chain 1 niveau. Capture inspectée `diag_future_centered_f2400.png` — planète et texte « BUT... THE FUTURE REFUSED TO CHANGE! » visibles dans la fenêtre GBA. Pas encore de validation d'entrée naturelle dans cette scène ni de son redémarrage par bouton.

État principal — ROM 16 796 428 octets, header 0x96/checksum 0xF0, EWRAM end 0x0203F8E4 (1 820 octets libres), IWRAM data_end 0x03006AF0 (pile 5 136 octets libres), `[ALL PASS]` incluant le contrôle scene_core. Captures titre/Field/dialogue inchangées. Les pages Battle Tech et Item ont été observées aux niveaux natifs 1 et 2 dans le diagnostic initial, mais restent vides avec les acquis/inventaire de cette partie. Aucun usage de Tech/Item n'est donc validé.

À reprendre — tester SCENE_WARP et SCENE_TITLE avec les vrais scripts enfin présents, auditer les autres allocations/marges desktop des scènes, tester Future jusqu'au redémarrage, puis reprendre la progression naturelle. Les diagnostics restent sous build, sans binaires suivis.

### Diagnostic Battle du 28 décembre, après d3c2a50

Cycle natif de combat observé avec le diagnostic `diag_btl_separated` — quick_save_return réel appelé, puis départ forcé Place 0x71 et demande Battle ; Crono placé deux cases à gauche de l'ennemi pour éviter la superposition créée par l'ancien diagnostic. À f3200, Battle actif, commandes et jauge visibles. Deux confirmations A (hold60/wait180, hold60/wait900) font passer les HP de l'ennemi de 13 à 0, Crono à 65. Après six séquences A hold60/wait240, retour à field_frame_work.0, field_requests.battle false, battle_done true et chaîne Flow à 2 niveaux. Puis 240 frames montrent Crono revenu dans Canyon, ennemi vaincu absent (`diag_btl_separated_field_return.png`). Ceci valide le chemin natif avec déclenchement forcé, pas encore l'événement naturel du chapitre.

Le panneau GBA retire désormais une colonne d'espacement native avant HP ou les noms selon le style de jauge. La jauge tient entièrement sur 30 colonnes (`diag_btl_separated_ready.png`). ROM principale 16 786 748 octets, header valide, EWRAM libre 1 820 octets, pile libre 5 144 octets, `[ALL PASS]`. Scénario reproductible pour cette fixture explicite — `python tools/test_battle_transition.py build/diag_btl_separated.gba build/diag_btl_separated.elf`. Les tailles/offsets ARM de Fighter et FieldRequests utilisés sont documentés dans le script. Les scènes, Tech/Item, palettes de nombreux ennemis et dissolution restent à traiter.

Panneau Battle sur BG2 — les six lignes de cellules publiées par battle_text_put sont conservées sous forme d'entrées GBA (384 octets). Le font Battle est chargé dans CBB2 aux indices 0..255, avec zéro opaque décalé dans les palettes 14/15. La palette passe par gba_video_set_bg_palette pour survivre au flush. Le panneau se place sur les six premières ou dernières lignes de tuiles visibles, selon windows_low. Les règles et textes Battle restent natifs, mais les transitions raster, cadres et bande des messages ne sont pas encore reproduits intégralement.

Capture vérifiée `diag_btl_panel_f3200.png` — menu Att./Tech/Item, HP 70, MP 8, jauge ATB et curseur visibles, Crono sur le décor Canyon. Framework battle_frame_work.0, main_chain.kept 8. Le diagnostic utilise maintenant un wrapper void de quick_save_return qui appelle d'abord la vraie fonction avant de forcer Place 0x71. Les anciens diagnostics contournaient cette initialisation et ne pouvaient pas prouver le fonctionnement des stats. Le panneau affiche les 30 premières colonnes natives sur 32 ; la jauge à droite est encore tronquée. Tester ensuite la navigation/attaque et l'ennemi, puis victoire/retour.

ROM principale après cette adaptation 16 786 684 octets, header valide 0x96/checksum 0xF0, EWRAM end 0x0203F8E4 (1 820 octets libres), pile 5 144 octets libres, `[ALL PASS]`. Les savestates temporaires `build/diag_btl_panel_f3200.state` et ROM/ELF correspondants sont uniquement locaux.

Remappage des poses Battle — `src/gba_picture.c` conserve désormais l'identité de la pose par buffer natif de combattant dans `tiles_changed`. Le flush OAM reconstruit les quatre tuiles de chaque partie depuis figure_tiles/figure_poses en ROM, applique les inversions horizontales par tuile, puis les copie dans les 128 premières tuiles OBJ. Les sprites communs utilisant cette zone sont également reconstruits depuis battle_common_tiles, les tuiles d'effets 512..1023 restent intactes. L'historique des poses est invalidé au nettoyage du tileset Battle.

Validation de cette étape — ROM principale 16 786 220 octets, header 0x96/checksum 0xF0, EWRAM end 0x0203F764 (2 204 octets libres), pile 5 144 octets libres, `[ALL PASS]`. Diagnostic temporaire `diag_btl_pose` relinké avec les wrappers précédents, framework Battle actif à f1600/f2600/f4000, chaîne Flow respectivement 10/13/8 niveaux. Captures inspectées `diag_btl_pose_f1600.png` et `diag_btl_pose_f4000.png` — Crono correctement représenté sur le décor Canyon, curseur de ciblage visible à f4000. Les ennemis et la fenêtre ATB ne sont pas encore validés. La reconstruction ROM des poses ne reproduit pas encore les modifications destructives de tuiles telles que la dissolution des ennemis, ni les palettes propres au-delà des 16 banques GBA. Pas de preuve de victoire/retour Field.

Affichage Battle, étape suivante — `picture_send()` copie maintenant `picture.more_colours[0..127]` vers les banques OBJ 8..15 lorsque battle_sprite_tiles est actif. Ces banques portent les curseurs, chiffres et états du moteur natif. Transfert 16 bits, sans ajout de RAM. Build principal 16 785 292 octets, header valide, EWRAM libre 2 228 octets, pile libre 5 144 octets, régression `[ALL PASS]`. Le rendu Battle après ce transfert n'est pas encore validé visuellement.

Sur le diagnostic précédent (avant ce transfert de palette), la capture `diag_btl_lines_f4000.png` montre toujours le décor Canyon et des sprites corrompus. `figures[0].present` vaut 1, framework Battle actif, chaîne Flow 8 niveaux. Piste de rendu précise à traiter — `fighter_pictures.c` écrit les poses par tile_at(&battle_sprite_tiles, place), avec FIGURE_TILES = 0x400 et plusieurs milliers de tuiles logiques. Le backend tile_at renvoie un scratch et tiles_changed ne transmet pas les tuiles 4bpp des combattants. Le flush OAM masque les indices sur 10 bits. Il faut une stratégie de remappage/streaming GBA pour les poses, sans créer un tableau complet en EWRAM. Ne pas considérer les combattants ou l'ATB comme validés.

Suite du diagnostic — `FieldPrepareBattle` instrumenté temporairement par `--wrap` confirme l'entrée dans `battle_frame_work.0` vers f1400 mGBA, avec un ennemi éligible sur trois ennemis actifs et un retour true. Les frames mGBA ne correspondent pas au compteur de boucle locale (la demande conditionnée par `frame == 360` arrive plus tard que f360 mGBA).

Deuxième défaut corrigé — `btlgfx_screen_state.c` demandait 293 760 octets pour ses 4 320 lignes desktop, dépassant l'arène de 32 Ko. `include/gba_battle_lines.h` préserve les déclarations partagées puis borne les tables privées à 224 lignes, soit 15 232 octets. Le build recompile cet objet et actualise libct_btlgfx.a. À f1600, le diagnostic constate `battle_frame_work.0`, `line_tables = 0x02000000`, `s_arena_used = 15232`, `main_chain.kept = 10`. Capture `diag_btl_lines_f1600.png` inspectée — décor Canyon présent, combattants et fenêtre ATB pas encore visibles. Pas de preuve de victoire/retour Field.

Régression principale après ce correctif — ROM 16 785 260 octets, header 0x96/checksum 0xF0, EWRAM libre 2 228 octets, pile libre 5 144 octets, `[ALL PASS]`. Le diagnostic de Flow accepte maintenant `--require-battle` pour exiger l'observation du framework et de tables allouées en EWRAM, sans prétendre valider la victoire.

Le diagnostic local `build/diag_btl_real.gba` corrompait `main_chain` à la frame 381, après la demande de combat. `main_chain.kept` passait à 32768 et son contenu ainsi que `battle_request` devenaient le motif `00800743`. Le LR lu dans le savestate pointait dans `WindowRoundDraw`.

Cause identifiée dans `system/circle_window.c` — les producteurs de fenêtres parcouraient les lignes desktop -2048..2272, alors que le backend GBA fournit 256 entrées. `include/gba_window_bounds.h`, injecté seulement lors de la compilation des trois producteurs système, borne ces parcours à 0..223 (224 inclus pour le dernier bord). Les sources natives restent intactes.

Preuves après correction — ROM principale 16 785 388 octets, header valide, EWRAM libre 2 228 octets et pile IWRAM libre 5 144 octets, régression `[ALL PASS]`. Le diagnostic relinké avec `--wrap=quick_save_return` conserve sa chaîne Flow valide jusqu'à 640 frames et affiche bien Place 0x71 à f440 (`diag_btl_bounded_f440.png`). Il reste dans `field_frame_work.0` à cette frame. Cela ne valide pas encore Battle ni son retour.

Outil reproductible en lecture seule — `python tools/diagnose_battle_flow.py ROM_DIAGNOSTIQUE ELF_CORRESPONDANT --frames 640`. Le diagnostic ancien échoue à f381, le diagnostic corrigé reste dans la limite de 24 niveaux. Les ROM/ELF temporaires restent dans build et ne sont pas versionnés.

1. **`Field → World 1000 AD`** *(validé)* : sortie réelle jouable vérifiée (`real_transition_world_1000ad.png`, `real_transition_world_scrolled.png`) et `8 / 8` époques pixel-perfect dont Zeal `0x1F5` (`c5d4331`).
2. **Finaliser `BattleRun()` (`btlgfx` + ATB)** :
   - Tester un vrai déclenchement `Field → Battle → Field` (pour conserver `screen_colours` et le décor de la salle sous `BattleRun()`).
   - Vérifier les sprites combattants, la fenêtre ATB (`effect_layer_tiles` sur `BG2`), les commandes Attaquer / Tech / Objet, la victoire et le retour propre en `Field`.
3. **Finaliser `SceneRun()`** :
   - Vérifier la luminosité (`scene_light` / `picture.brightness`) et le chargement `scene_tiles` pour `SCENE_FUTURE`, `SCENE_WARP`, `SCENE_TITLE`.
   - Remplacer si besoin les stubs compacts de `warp` et `flight_lamps` dans `src/gba_scene_compact.c`.
4. **Validation SRAM bout en bout** :
   - Tester `SAVE` depuis `MENU_MAIN` → redémarrage → sélection de `CONTINUER` sur l'écran titre → restauration exacte du lieu et des stats.
5. **Playthrough de bout en bout** :
   - Garder `tools/test_realgame.py` au vert (`[ALL PASS]`) après chaque changement.
   - Valider la progression Chapitre 1 et les chapitres suivants jusqu'à la fin.
