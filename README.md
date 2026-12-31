# Chrono Trigger — Game Boy Advance (`native/gba`)

[Robo](#robo-au-dôme-de-proto) · [Guardian](#guardian-du-dôme-darris) · [2300 AD](#fuite-de-guardia-et-arrivée-en-2300-ad) · [Performances du combat](#performances-du-dragon-tank) · [Dragon Tank](#évasion-et-dragon-tank) · [Procès de Crono](#procès-de-crono-et-prison-de-guardia) · [Bilan nocturne](#bilan-des-optimisations-nocturnes) · [Synchronisation du titre](#synchronisation-du-titre) · [Ouverture des menus](#ouverture-des-menus) · [Rendu direct](#mesures-du-rendu-direct) · [Défilement par bandes](#défilement-par-bandes) · [Sprites du terrain](#sprites-du-terrain-sur-gba) · [Lignes des dialogues](#lignes-des-dialogues) · [Tri des sprites](#tri-des-sprites-du-terrain) · [Caches du terrain](#caches-des-décors-et-des-sprites) · [Audio et fondus](#audio-et-fondus-sur-mister) · [Retour de Marle](#retour-de-marle-en-1000-ad)

État historique vérifié (transition `CONTINUER → World` sans flash, Mode 7 `f-1` + `center_round`, SRAM `CTS2` et équivalence PCM re-vérifiée après `b89a920`) :
* **ROM principale (`build/ct_gba_realgame.gba`)** : **`17 431 924 B`** (`16,62 Mo / 32,00 Mo`), header `0xB2 = 0x96`, checksum `0xBD = 0xF0`.
* **Mémoire hardware GBA** : `EWRAM end = 0x0203D524` (**`10 972 B` libres**), `IWRAM data_end = 0x030067E8` (**`5 912 B` de pile libre**).
* **Comparaison SNES/GBA (`test_title_intro.py --pixels`)** : **`1 946` phases**, `0` divergence, `max_hardware_drift = 0`, **`1 288` images consécutives `f813..f2100` identiques en RGB5**. Silhouettes verrouillées **`f180=0.996`**, **`f300..f1800=1.000`** et écarts RGB5 **`f180=2 626`**, **`f300=179`**, **`f540=405`**, **`f780=184`**.
* **Sauvegarde SRAM `CTS2` (`src/gba_core_bridge.c`, `src/real_main.c`)** : en-tête `12 B` (`"CTS2"`, longueur, CRC-32 IEEE `64 B` ROM, `0 B` EWRAM), invalidation préalable, verify-after-write 8 bits, refus des débordements (`-1`), rétro-compatibilité `CTS1` et **transition noire propre vers `WorldFrameWork`** (suppression du flash de palette Field). Validé par `test_sram_integrity.py` (`8/8 [ALL PASS]`) et `test_sram_roundtrip.py` (`[PASS]`, incluant le rejet d'un bit inversé dès l'écran titre).
* **Mixage audio (`test_music_equivalence.py`)** : re-vérifié **`[PASS]`** (`4 096` appels, **`2 490 368 B` PCM identiques** à `d322edc`).
* **Banc affine `BG2` & profilage ARM7TDMI (`tools/bench_affine_bg2.py`, graphismes 100 % originaux)** : `vert_1x = 0 px` (3 modes), `vert_7_5 | center_hblank = 0 px (0.00, 0.00)`, `tilt_m12_7_5 = 244 px`, `tilt_p29_7_5 = 115 px`, `rot_45_1p25 | center_round = 60 px` (`486 cycles/frame` vs `14 524` HBlank), et CRC-32 bit-à-bit (`657 223 cycles`) vs table nibble (`223 646 cycles`). Voir `HANDOFF.md`.
* **Graphismes du titre** : 49 phases d'échantillonnage en ROM pour les sprites, textes et colonnes Mode 2 ; publication au même moment que la SNES, flash jaune et fondu natifs. `build_realgame.ps1` lance automatiquement `tools/build_title_samples.py` sur la ROM utilisateur vérifiée ; ses **641 728 octets** générés restent dans `build/`, jamais dans Git. VRAM OBJ : **448/1024 tuiles**, soit **17 280 octets récupérés**. Aucun tampon d'image en RAM.
* **Mixage optimisé (`cc694f4`, inchangé ici)** : blocs de 32 échantillons, noyau ARM en IWRAM, séquenceur en ROM. Son test historique compare **2 490 368 octets PCM identiques** à l'ancien mixeur sur cinq morceaux, pauses et effets ; il n'a pas été relancé pour les seuls changements graphiques.
* **Menu et démo** : un premier appui passe l'intro vers `> NOUVELLE PARTIE` / `> CONTINUER`, un second confirme. Le menu montre l'onde calmée et les couleurs finales ; sa réactivité est contrôlée par la régression. La démo attend la fin de l'intro complète, ou 720 frames d'inactivité dans le menu, puis permet le retour au titre.
* **Panneau `Battle` `BG2`** : fond bleu nuit Chrono Trigger `RGB15(2, 3, 14)` et liseré de séparation net (tuile `371` dans `CBB 2`, `0 B` d'EWRAM), `battle_live_ready.png` / `battle_live_enemy_defeated.png` vérifiés.
* **Tests relancés sur ce correctif** : `tools/test_realgame.py` **`[ALL PASS]`**, comparaison SNES/GBA avec audit de chaque image sans rotation **`[PASS]`**, `tools/test_sram_roundtrip.py` **`[PASS]`** (parcours aux touches jusqu'à SAVE, `CTS1`, `1 824 B`, redémarrage à froid et World restauré). Les autres parcours décrits ci-dessous sont des validations historiques.
* **Correctifs récents (`189b7b8` → `b1cdb0f`)** :
  * `189b7b8` : `gba_world_reload_vram()` restaure les tiles/sprites World au retour de `MENU_MAIN → B → World`.
  * `eb3aa8a` : priorités `FieldObject` (`upper_priority` / `lower_priority`) corrigent le portail temporel de `Place 8`.
  * `30b0ee3` + correctif HDMA `MENU_SAVE` : remappage `MENU_SAVE` décalé vers `CBB 2` `257..370` (sans écraser la tuile vide `0x100`), pixel `0` transparent, et masquage de la boîte pré-dessinée `"Erase old save? / Yes / No"` (`BG0 col 22..29, row 0..11`) tant que `menu_question_open == false` (`sram_02_save_screen.png` **100 % propre**).
  * `b1cdb0f` : en `Battle`, les combattants/effets (`sp->tile >= BATTLE_COMMON_TILES`) passent en `ATTR2_PRIO(1)` derrière le panneau noir `BG2` (`BG_PRIO(0)`), tandis que la main du curseur reste en priorité `0` devant `BG2`.
  * Diagnostics forcés documentés (`fc91295`, `48e8955`, `8c44166`, `5687635`, `26cb367`) : *Cyclone* (`MP 8 → 6`, `Blue Imp 13 → 0`) et *Tonic* (`0x80bd`) visibles dans les sous-menus `Battle` ; **`61`** lieux Field multi-époques (`1000 AD`, `600 AD`, `2300 AD`, `65M BC`, `12 000 BC`, `Magus Castle` / `Black Omen` / `Blackbird`) chargés sans crash ni corruption.

Rencontre naturelle de **Marle** débloquée dans `Place 439` (`story[0x54] |= 0x80u` de `Place 0` restauré dans `src/real_main.c` et `src/gba_native_stubs.c`). Parcours naturel depuis une nouvelle partie validé jusqu'au choc et à la cinématique complète de la cloche de Leene (`marle_natural_VISIBLE.png`, `marle_dlg_01.png` : `GIRL: Hey!!`, `story[0x54]` `0x80 → 0x00 → 0x50`). ROM `16 798 636 B`, `EWRAM 1 820 B` libres, pile IWRAM `5 544 B` libres, `tools/test_realgame.py` `[ALL PASS]`.

Onde `SCENE_WARP` hardware (`II_HBLANK`) implémentée dans `src/gba_scene_compact.c` / `src/real_main.c` (`0 B` d'EWRAM supplémentaire, `BG0`/`BG1` en contre-phase pilotés par `scene_moving.warp.slope`, désactivée hors Warp). Captures live vérifiées sur diagnostic forcé (`diag_warp_wave_f1200.png`, `diag_warp_wave_f1800.png`). ROM `16 798 604 B`, `EWRAM 1 820 B` libres, pile IWRAM `5 544 B` libres, `tools/test_realgame.py` `[ALL PASS]`.

Escalier nord de Leene Square débloqué — la table des bordures GBA utilisait 512 octets pour une API native de 512 mots 16 bits, provoquant des lectures hors limites dans les lieux supérieurs à 255. Table typée via le header natif, constante en ROM, et contrôle des 512 entrées ajouté à la régression. Passage naturel Place 5 → Place 439 puis marche au-delà du blocage observés. Reproduction : `python tools/test_leene_progress.py --north-gate`. ROM 16 798 108 octets, EWRAM libre 1 820 octets, pile libre 5 648 octets, `[ALL PASS]`. La progression vers Marle reste à poursuivre.

Progression naturelle jusqu'à Leene Square vérifiée — nouvelle partie, dialogues, nommage, sortie maison, World et entrée Place 5 avec touches uniquement (`tools/test_leene_progress.py`). Le streaming Field corrige le joueur hors caméra sur les grandes cartes au-delà de 512×512, en utilisant les métatuiles natives. ROM actuelle 16 797 100 octets, EWRAM libre 1 820 octets, pile libre 5 136 octets, régression `[ALL PASS]`. Rencontre avec Marle et progression jusqu'au portail restent à poursuivre.

Sortie Future testée — bouton après la présentation, fondu et redémarrage vers le titre Mode 1, avec `tools/test_scene_future.py` sur une fixture explicite. Le diagnostic Warp confirme également la fin de SceneRun et la reprise de GameMain, mais son shear graphique reste à implémenter. Aucun événement naturel de chapitre n'est prouvé par ces transitions forcées.

Scène Future désormais observée en live — scripts communs ajoutés au pack (426 sections), carte publiée directement, BG0 8bpp, palette 256 couleurs et cadrage 240×160. La planète et le texte du scénario sont visibles à luminosité 15 dans un diagnostic à transition forcée. La régression vérifie les six pointeurs scene_core. ROM actuelle 16 796 428 octets, EWRAM libre 1 820 octets, pile libre 5 136 octets, `[ALL PASS]`. Warp, les effets avancés et l'entrée naturelle dans Future restent à valider.

Cycle Battle natif observé dans le diagnostic Truce Canyon avec départ/demande forcés — commandes, attaque, HP ennemi 13→0, puis retour effectif au Field avec battle_done et ennemi absent. La jauge tient sur 30 colonnes. ROM principale 16 786 748 octets, `[ALL PASS]`, EWRAM libre 1 820 octets, pile libre 5 144 octets. L'événement naturel du chapitre et Tech/Item ne sont pas encore validés. Voir `tools/test_battle_transition.py` et `HANDOFF.md`.

Panneau Battle BG2 observé en live — Att./Tech/Item, HP 70, MP 8 et jauge ATB dans le diagnostic Truce Canyon initialisé par le vrai quick_save_return. ROM 16 786 684 octets, EWRAM libre 1 820 octets, pile libre 5 144 octets, `[ALL PASS]`. Le cadrage horizontal, les cadres/messages et la validation attaque/ennemis/victoire restent à poursuivre.

Rendu Battle des poses — remappage depuis les graphismes ROM avec historique des deux buffers natifs. Crono et le curseur de ciblage sont désormais visibles dans le diagnostic Truce Canyon, décor conservé. ROM 16 786 220 octets, EWRAM libre 2 204 octets, pile libre 5 144 octets et `[ALL PASS]`. Ennemis, ATB, effets destructifs sur les tuiles et victoire/retour restent à valider.

Dernier ajout de rendu Battle — transfert des palettes propres aux curseurs/chiffres/états vers les banques OBJ 8..15. ROM 16 785 292 octets et régression `[ALL PASS]`, sans hausse de RAM. Les poses des combattants nécessitent encore un remappage de leurs tuiles logiques vers la VRAM GBA et ne sont pas validées visuellement.

Correctif Battle suivant — allocation privée des tables de lignes ramenée de 293 760 à 15 232 octets via `include/gba_battle_lines.h`. Entrée réelle dans BattleGfxFrameWork observée dans le diagnostic Truce Canyon et tables allouées en EWRAM. ROM principale 16 785 260 octets, `[ALL PASS]`. Affichage des combattants, ATB, victoire et retour Field restent à vérifier.

Dernier correctif local après `d3c2a50` — bornage des producteurs de fenêtres aux 224 lignes natives via `include/gba_window_bounds.h`. Il supprime une corruption mémoire observée pendant la transition vers Battle. ROM principale 16 785 388 octets, régression `[ALL PASS]`, EWRAM libre 2 228 octets, pile IWRAM libre 5 144 octets. L'entrée Battle et son retour restent à valider. Voir le diagnostic détaillé dans `HANDOFF.md`.

Portage natif **Game Boy Advance (ARM7TDMI, 16,78 MHz, 240×160)** construit à partir des sources **`native/ct`** (`jeff-strutb/chronotrigger`) et de la ROM légale fournie localement (`references/Chrono Trigger (USA).sfc`, **aucune donnée protégée versionnée**).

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

**Validation mGBA, ROM `229d2f6f`.** Deux parcours aux touches, sans modification de la mémoire du jeu. Le premier va de la fête au bureau du superviseur. Le second repart à froid de la sauvegarde du bureau, détruit les trois éléments du Dragon Tank, vérifie le gain de 500 G et retrouve le contrôle sur le pont `0x1C`. À la destruction du corps, Crono a 115 PV et Lucca 109 PV. La version installée sur le MiSTer reste `2e66268d`.

### Procès de Crono et prison de Guardia

La version du MiSTer est `2e66268d` (`CTGBA.gba`). Le correctif suivant est local, testé sous mGBA. Au retour des témoignages, des tuiles de la salle d’audience apparaissaient avec le défilement du décor précédent. La GBA masque désormais les transferts dès la prise de contrôle par le terrain, même entre deux cartes du même moteur. Elle applique `picture.off` et `picture.brightness` après la mise à jour vidéo.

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

## État vérifié (`ct_gba_realgame.gba` & `ct_gba_nativecore.gba`)
* **ROM unifiée moteur réel (`build/ct_gba_realgame.gba`)** :
  * Taille : **`16 785 500 B`** (`16,01 Mo / 32,00 Mo`), `text = 16 730 604 B`, `data = 54 888 B`, `bss = 406 187 B`, header `0xB2 = 0x96`, `0xBD = 0xF0` (**valide**, **0 warning / 0 erreur**).
  * **Mémoire hardware GBA respectée** (`arm-none-eabi-nm` + vérifié par `tools/test_realgame.py`) : `EWRAM 0x02000000..0x0203F74C` (`2 228 B` libres sous `0x02040000`), `IWRAM data_end = 0x03006AE8` (**`5 144 B` de pile libre** sous `__sp_usr = 0x03007F00`).
  * **Contrôles `Field` & sortie réelle vers `World 1000 AD` (`55c4a98`)** : ajout de `pads_read()` dans `src/real_main.c` et sauvegarde/restauration de `walk_step` / `field_view_align` au retour des overlays (`MENU_NAMING` écrasait `walk_step.leader_height` de `1` à `0`). Cycle complet **`Title → House 1F → MENU_NAMING → marche → exit[13,10] → World 1000 AD → scroll`** validé en live (`real_transition_world_1000ad.png`, `real_transition_world_scrolled.png`).
  * **World Map `8 / 8` époques (`0x1F0..0x1F7`)** : streamer zéro-RAM `gba_world_stream_layers()` + garde `include/gba_map_load_guard.h` neutralisant les overflows widescreen `48 Ko` (`WorldLoadLongLayer3`) et `72 Ko` (`load_wide_clouds`), copie 16-bit `pal_obj_mem` (corrige le décalage `DMA3` `2 mod 4`), `CBB 4 = 1 024` tuiles et inversion priorité `BG0`/`BG1` pour Zeal `0x1F5` (`c5d4331`). Toutes les 8 époques tournent sans crash ni corruption avec **Crono pixel-perfect**.
  * **Backend SRAM multi-slots (`src/gba_core_bridge.c`)** : `game1.sav` (`0x0100`), `game2.sav` (`0x0900`), `game3.sav` (`0x1100`), `common.sav` (`0x1900`) avec en-tête `CTS1` (`1 824 B` / `2 040 B`) ; `gba_set_pending_save_slot()` recharge le slot après `start_game()`, `configure_game_video()` restaure Mode 0 après `gba_restart_requested`. **`Place 2` restaurée intégralement**.
  * **Menu `60 FPS` + 8 portraits pixel-perfect (`src/gba_picture.c`)** : `menu_face_tiles` (`1024..1311`) remappés dans les 332 tuiles vierges de `menu_loaded_tiles` (`508..759` et `408..443`, 0 RAM). **Lucca** (`MENU_NAMING`) et **Crono** (`MENU_MAIN`) 100 % pixel-perfect, retour `B` → `Field` validé.
  * **Instrumentation non invasive (`tools/gba_probe.py`)** : lecture live `VRAM=0x001000`, `IWRAM=0x019000`, `EWRAM=0x021000`, `SP=0x54`, `PC=0x5C` (0 surcoût ROM/EWRAM).
  * **5 moteurs unifiés & tous testés en live dans mGBA headless (`src/real_main.c` & `src/gba_picture.c`)** :
    * `FieldFrameWork` (`Place 1`, `Crono`, `Mom`, `Cat`, dialogue proportionnel `BG2`, marche libre, `RMS = 3630,3`).
    * `MenuFrameWork` (`MENU_NAMING` saisie `AA` + `MENU_MAIN` stats/équipement/6 icônes à `60 FPS`).
    * `WorldFrameWork` (`1000 AD`, Château de Guardia & Truce via `gba_world_stream_layers()`, `RMS = 2910,8`).
    * `BattleGfxFrameWork` (`BattleRun()`, sprites `btlgfx` `MISS`/`Zz`/chrono/chiffres/main dorée, `RMS = 4168,4`).
    * `SceneFrameWork` (`SceneRun(SCENE_FUTURE)`, boucle stable `VBlankIntrWait`, `RMS = 2164,5`).
  * **Surcouches GBA propres (0 modification de `native/ct/`)** :
    * `include/system/flow.h` (`FLOW_DEPTH = 24`, `FLOW_KEEP = 64` → **`-69,4 KB` EWRAM**).
    * `include/world/world_objects.h` (`WORLD_OBJECTS = 64` → **`-180,0 KB` EWRAM**).
    * `src/gba_scene_compact.c` (`libct_scene.a` : `679,7 KB → 12,9 KB` → **`-666,8 KB` EWRAM**).
    * `src/gba_picture.c` (`s_line_scratch` union → **`-8,0 KB` EWRAM** ; `picture_lines()` sans `memset` par appel → **`60 FPS`** dans les menus ; rendu `BG2` `menu_front_tiles` 2bpp + flush `map_at()`/`map_changed()` + décomposition OAM `16×16` `[t, t+1, t+16, t+17]` avec inversion de priorité GBA).
  * **`OVERLAY` EWRAM actif (`gba_cart_ct.ld`)** : `.ovl_field` (`field_map` rechargé par `FieldComeBackFromMenu()`) ∥ `.ovl_menu` ∥ `.ovl_world` ∥ `.ovl_scene` (`field_state.o` `20,7 KB` permanent en `.ewram_bss` ; `.data` de `scene_video.o` / `race_load.o` / `whirl_scene.o` / `handle_manager.o` placés en `.ewram`).
  * **Point d'entrée réel `GameMain()` actif (`src/real_main.c`)** : **`7 / 7` bibliothèques `native/ct` linkées (`413` objets, 0 stub de gameplay)** : `libct_field.a` (`83`), `libct_battle.a` (`54`), `libct_btlgfx.a` (`92`), `libct_menu.a` (`55`), `libct_world.a` (`60`), `libct_scene.a` (`33`), `libct_data.a` (`36`), `text_*.o` (`6`), `sys_obj` (`3`). `MenuNewGameMemory()` initialise les vrais noms, stats, inventaire et paramètres.
  * **Cycle complet `Title → Field → MENU_NAMING → Field → MENU_MAIN → Field` vérifié visuellement** :
    * Écran titre Mode 1 officiel (`RMS = 309,7`), transition `A`/`START` → `Crono's House 1F` (`Crono`, `Mom`, `Cat` + *Peaceful Days* `RMS = 3575,0`).
    * `MenuOpen(MENU_NAMING)` réel à `60 FPS` (saisie `AA`, validation `START`, réinsertion dynamique `"MOM: That's right, AA!"`).
    * `MenuOpen(MENU_MAIN)` réel via `L+R` (`LV 1`, `HP 70/70`, `MP 8/8`, `Lightning`, `Wood Sword`, `Hide Cap`, `Tunic`, `Bandana`, `PWR 5 SPD 13`, 6 icônes) + fermeture `B` → `FieldComeBackFromMenu()`.
  * **Pack de données complet zéro-copie (`ct_gamedata.bin`)** : **`31 / 31` modules, `32 / 32` `data_bind_*()`** (`13,66 Mo`, `420` sections alignées 4 octets) avec recherche `O(N)` au démarrage.
  * **Écran titre officiel Mode 1 intégré sans EWRAM (`src/gba_title_screen.c`)** : pendule affine hardware (`BG2`, `BG_WRAP` OFF), logo `CHRONO TRIGGER` exact, aiguilles dorées, thème `0x30` (`RMS = 312,8`), prêt à `f = 160` → transition directe sur `A`/`START`.
  * **Gameplay natif vérifié** : `GameMain()` → `FieldRunPlace()` (`Crono`, `Mom`, `Cat` en sprites `field_figures` zero-copy avec tri Y, dialogue proportionnel `BG2` `MOM: Finally!...` → `Uh...you know...! Oh, dear, I've forgotten her name!`, thème *Peaceful Days* `0x1E`, **`RMS = 3624,8`**).
  * **Build & suite de non-régression** : `powershell -ExecutionPolicy Bypass -File build_realgame.ps1` et `python tools/test_realgame.py` (`[ALL PASS]`).
* **ROM Chapitre 1 stable (`build/ct_gba_nativecore.gba`)** :
  * `14 371 392` octets (**`13,71 Mo / 32,00 Mo`**, header `0xB2 = 0x96`, checksum `0xBD = 0xF0` **valide**, **0 warning / 0 erreur**).
  * Slice jouable Chapitre 1 avec sauvegarde SRAM (`NOUVELLE` / `CONTINUER`), équipe en chenille, combat ATB, 8 époques `1536×1024`, 83 musiques + SFX.
* **Pack de données officiel zéro-copie (`ct_gamedata.bin`)** :
  * `tools/pack_gba_data.py` → `build/datapack/ct_gamedata.bin` (**`9,59 Mo`**, **`224` sections alignées 4 octets**).
  * **`18` modules `native/ct/src/data/*_tables.c` compilés sans modification** et liés au boot via `src/gba_data_pack.c` (`0x08xxxxxx`).
* **Chargeur temps réel de toutes les 512 cartes** : `src/gba_field_rom.c` (`FIRST = 0x100`, `BG1+BG2` `64×64`, palettes `1..7`, collisions, `place_exits`, `place_chests`).
* **Couche moteur `native/ct` complète compilée sur ARM7TDMI (`377 / 377` fichiers `.c` !)** :
  * `field/` (`83/83`), `world/` (`60/60`), `battle/` (`54/54`), `scene/` (`33/33`), `menu/` (`55/55`), `btlgfx/` (`92/92`), `data/*_tables.c` (`36/36`), `system` fenêtres (`3/3`).
  * **Test de linkage réel** : **`294` objets (`field + battle + btlgfx + sys + data + backend GBA`) linkés avec `LINK EXIT: 0`**, zéro symbole manquant (`gba_cart_ct.ld` `.ewram_bss`).
* **Slice jouable actuel** : progression Chapitre 1 (Maison de Crono 1F/2F, Maman `+200 G`, coffre, Leene Square `P:5` / Marle, Téléporteur `P:7` / Lucca, Portail `600 AD` / embuscade Imp), équipe en chenille dynamique, combat ATB avec Techs & Double Techs + `TONIQUE X2` + `FUIR` immédiat, 8 époques `1536×1024`, 83 musiques + SFX en `IWRAM_CODE`.

## Build & tests headless (`mgba_libretro.dll`)
```bash
export DEVKITPRO=/d/devkitPro
python tools/pack_gba_data.py              # génère build/datapack/ct_gamedata.bin (18 modules)
python tools/convert_gba_title_logo.py     # extrait le vrai logo CHRONO + aiguilles
make                                       # compile la ROM GBA
python tools/headless_test.py build/ct_gba_nativecore.gba
```

## Progression naturelle vérifiée (29 décembre 2026)
Parcours complet validé **100 % naturellement** (boutons GBA uniquement, aucun flag/savestate/warp forcé) depuis une nouvelle partie sur `build/ct_gba_realgame.gba` :
* `Title` → Maison de Crono → nommage Lucca → `World 1000 AD` → `Place 5` (Leene Square) → `Place 439` (cloche de Leene)
* Rencontre & choc avec Marle → pendentif → recrutement & nommage de Marle
* Dialogue fille fontaine (`Place 5`, `story[0x55]=0x8c`) → scène des bonbons (`Place 439`, `story[0x55]=0x84`)
* `Place 8` (Telepod Exhibit) : démo téléportation de Crono → disparition de Marle dans le Portail Temporel → pendentif → saut dans le Portail Temporel
* Arrivée en **`600 AD` (`Place 0x71`, Truce Canyon)** → déclenchement naturel de **`BattleGfxFrameWork`** contre **`3 × Blue Imp`** → victoire (`HPs [70, 0, 0, 13, 13, 13] → [57, 0, 0, 0, 0, 0]`) → retour naturel **`FieldFrameWork`** (`Place 0x71`)

Le portail temporel de `Place 8` (`obj[27/28]`, `priority=0`) est désormais correctement masqué derrière les arbres grâce au respect de `upper_priority`/`lower_priority` dans `src/real_main.c`. Le portrait de Marle sur `MENU_NAMING` (`face[1]` brut depuis `0xFF0000`) et le texte `BG2` de `Place 8` (`rows 1..10`) ont été vérifiés conformes.

## Vérifications complémentaires (`8a5e22a` → `f8354ab`)
* **Priorité dynamique `BG0`/`BG1` (`8a5e22a`)** : `gba_field_bg1_front()` calcule l'ordre des plans à partir des priorités par cellule SNES (`BG0_FRONT = 444`, `BG1_FRONT = 51` sur les 512 cartes, `17` sans tileset). Corrige `Place 112` (Truce Canyon Ouest : échelle, falaises, arbres), `Place 125`, `Place 142/144` et `Place 260`.
* **Cartes multi-époques vérifiées** : `Place 112`, `114`, `119`, `125`, `129`, `131`, `142`, `144`, `260`, `315`, `405` + sortie `Place 112 → World 600 AD`.
* **SRAM `CTS1` bout en bout** (`tools/test_sram_roundtrip.py`) : **`[PASS]`** (`game1.sav` `CTS1` `1824 B`, redémarrage à froid → `CONTINUER` → `World 1000 AD` restauré pixel-perfect).
* **Menus (`f8354ab`)** : les 6 panneaux de `MENU_MAIN` (`Equip`, `Item`, `Tech`, `Settings`, `Order`, `Save`) navigués sans crash ; indices `BG2 >= 384` masqués pour supprimer les barres verticales des slots vides de `MENU_SAVE`.

## Prochaines étapes
* Re-vérifier visuellement sur la ROM `17 432 116 B` le nettoyage `s_battle_window_text` (combat réel sans résidu `Att. mp`), les noms par défaut (`Crono`) en combat/dialogue et l'extinction propre de `tunnel_frame_work` (`Place 8 → Place 0x71`).
* Implémenter si besoin le rendu Mode 7/fenêtre de `tunnel_picture.c` (`show_flight`) et investiguer la priorité `prio=3` transitoire à l'atterrissage en `Place 0x71` ainsi que les chiffres `HP/MP` roulants en combat.
* Poursuivre la progression naturelle en `600 AD` (`Place 113 → Place 112 → World 600 AD → Truce Village → Guardia Castle 600 AD → Manoria Cathedral → Yakra`).
* Vérifier `SceneTitle` et les autres scènes/effets (`SCENE_WARP` en transition naturelle).
