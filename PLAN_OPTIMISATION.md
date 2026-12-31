# Proposition de travail autonome pour une nuit

Budget proposé de six heures, à partir de la ROM `3c933a00`. Priorité à la régularité des déplacements à la fête de Leene et à la suppression du flash au menu de nom. Le premier objectif à tester est de tenir deux rafraîchissements ou moins par mise à jour dans la traversée de la fête, soit environ 30 mises à jour/s. Ce résultat reste à mesurer.

| Temps indicatif | Travail | Critère de sortie |
|---|---|---|
| 0 h à 0 h 40 | Recompiler à froid. Rejouer les trois scénarios et identifier les adresses du BIOS en attente, les interruptions et les appels réels de copie mémoire. Relever les durées sur des fenêtres de jeu variées. | Référence reproductible, médiane et 95e centile du nombre de rafraîchissements par mise à jour. |
| 0 h 40 à 2 h | Mesurer le coût de gba_field_stream_layers. Tester les bandes entrantes au déplacement de la caméra et suivre les modifications locales des cartes. Garder la lecture intégrale comme repli lorsque les scripts ou la parallaxe rendent la zone incertaine. | Vérifier les portes, les changements de décor à caméra fixe, les bords de carte et le retour de menu. Aucune tuile périmée. |
| 2 h à 3 h 15 | Isoler le coût du tri, des palettes et de l’OAM dans sync_real_field_sprites. Essayer de ne masquer que les emplacements libérés et de conserver les palettes inchangées. Invalider les caches aux transitions et lors des fondus. | Tester une foule, les croisements de personnages et les inversions de priorité, le tunnel et la sortie de combat. |
| 3 h 15 à 4 h 15 | Reproduire le défaut du menu de saisie du nom image par image. Vérifier quand l’affichage est réactivé par rapport au chargement des tuiles, des palettes et de l’OAM. Tester une publication groupée en VBlank si les mesures la justifient. | Plus de tuiles parasites à l’ouverture ni de résidus au retour. Vérifier la réactivité et le son pendant la transition. |
| 4 h 15 à 5 h 20 | Rejouer depuis le titre jusqu’au premier combat du canyon. Selon le temps disponible, reprendre les sauvegardes CTS2 avant Yakra et au retour de Marle. | Distinguer les trajets réussis depuis le titre, ceux repris depuis une sauvegarde et les diagnostics techniques. |
| 5 h 20 à 6 h | Recompiler la variante retenue, refaire les mesures comparatives et contrôler la SRAM, l’audio et la mémoire. Mettre à jour README et HANDOFF. | Une ROM dans build, rapport avant/après, limites et commits locaux. |

## Règles de décision proposées

- Mesurer séparément chaque variante dans mGBA, avec les mêmes commandes et délais de départ de 0, 5, 10, 15 et 20 VBlank. Comparer les positions, le défilement et les cartes au même état du jeu. Documenter les essais bloqués par un personnage ou un dialogue.
- Pour une optimisation de vitesse, viser un gain d’au moins 5 % sur la scène ciblée ou une baisse mesurable des ralentissements. Réexaminer toute perte de plus de 2 % ailleurs. Écarter une variante si le gain ne se répète pas ou si une régression reste inexpliquée.
- Vérifier les tuiles OBJ une fois les transferts terminés. Contrôler les chemins naturels, les effets de palette et les sauvegardes. Refuser toute nouvelle corruption graphique, perte de son, perte de progression ou rupture de compatibilité SRAM.
- Respecter les limites de 32 Mio de ROM, 256 Kio d’EWRAM et 4 096 octets minimum entre les données IWRAM et la pile utilisateur. Garder les canaux DMA audio disponibles. Conserver les sources amont intactes.
- Si une piste échoue, garder la dernière variante validée et passer à la suivante. Réserver les 40 dernières minutes au bilan. Aucun push, aucune intervention sur le MiSTer et aucune modification des sauvegardes originales.
