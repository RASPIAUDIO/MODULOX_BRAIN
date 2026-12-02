# FM‑1 sur Modulox · bilan pour les nouveaux modèles

L’objectif est d’importer un fichier `.fwsc` FM‑1 d’origine, de le lancer sur le Modulox et de jouer sur le boîtier après l’import. Le firmware FM‑1 contient du code Pi32v2. Le Brain actuel utilise un ESP32‑S3 Xtensa. L’émulateur doit donc exécuter les instructions Pi32v2 et reproduire les périphériques attendus par le firmware, dont le DAC, l’écran et les entrées MIDI. Le code de référence est [fm1-emu à la révision épinglée](https://github.com/joakimeriksson/fm1-emu/tree/364138f70a030d95d2003dbf16f5d191ffaffe01).

## Où la vitesse bloque

| Matériel et scénario | Temps invité | Temps réel | Résultat |
|---|---:|---:|---|
| Brain ESP32‑S3 32/16, Felucca 1.8.4 en mode interprété | 0,183 s | 80,13 s | Le firmware est encore en cours de démarrage. Il reste 6,19 Mio de PSRAM au minimum. |
| Pi 5 à 2,4 GHz, JIT ARM64, Felucca 1.8.4, accord de huit notes | 2,00 s | 1,42 s | Le moteur a de la marge sur ce passage. |
| Pi 5 à 2,4 GHz, JIT ARM64, FM‑1 V15, même accord | 2,00 s | 2,38 s | Le calcul dépasse la durée de lecture. Des coupures ont aussi été mesurées sur le boîtier avec le pont USB. |
| PC x86‑64, JIT, FM‑1 V15, même accord | 2,00 s | 1,05 s | Le moteur a de la marge sur ce passage. Les résultats audio et LCD concordent avec le Pi. |

Sur l’ESP32‑S3, le démarrage mesuré est environ 437 fois plus lent que le temps invité. Ce chiffre concerne le portage interprété à cache borné. Sur le Pi 5, le V15 demande environ 19 % de débit de calcul supplémentaire pour cet accord, avant toute marge pour les transferts. Le profilage attribue environ 44 % des cycles de calcul au code généré par le JIT. Les essais de compilation ciblée Cortex‑A76 et de raccourcissement des lectures mémoire ARM64 ont donné respectivement environ 2,39 s et 2,37 s pour le même accord.

Un premier changement du décodeur embarqué réduit la liste de classes à vérifier en l’indexant sur le premier octet. Sur le même Brain, le point de contrôle à 100 ms invités est passé de 44,53 à 40,71 s réelles, soit 8,6 % de temps en moins. En 80,00 s réelles, l’essai a atteint 470,52 ms invités, contre 183,18 ms en 80,13 s pour la référence. La PSRAM libre est descendue à 5,75 Mio et la première note du scénario restait à venir. Sur PC, les neuf points de contrôle de Felucca correspondent à la référence pour les cycles, le PCM et l’écran.

### Options de compilation et cache du Brain

| Variante du décodeur indexé | Taille de l’image | Temps invité atteint en 80 s |
|---|---:|---:|
| Rust `opt-level=z`, limite à 32 768 micro-opérations en cache | 1 445 840 octets | 470,52 ms |
| Rust `opt-level=z`, limite portée à 65 536 | 1 446 368 octets | 471,89 ms |
| Rust `opt-level=s`, limite initiale | 1 511 664 octets | 628,96 ms |
| Rust `opt-level=3`, limite initiale | 1 708 544 octets | Image hors du slot OTA de 1 572 864 octets |

Le relevé avec le cache agrandi comptait 3 173 blocs, 21 097 micro-opérations et zéro purge. Le second cœur invité était encore à l’arrêt. La compilation `s` est retenue pour le banc. Elle a atteint 600 ms invités en 75,50 s, avec les mêmes empreintes PCM et LCD que la référence PC jusqu’à ce point, et un minimum de 5,45 Mio de PSRAM libre. Le démarrage mesuré demande encore environ 127 fois le temps invité. Le retour au build Brain d’origine a été vérifié après les deux essais OTA.

### Où passent les 80 secondes sur le S3

Sur la même carte, un build de diagnostic a chronométré les appels avec `esp_timer_get_time()`. Il a atteint 600 ms invités en 75,54 s, contre 75,50 s sans instrumentation. Les trois points de contrôle ont conservé les cycles et les empreintes LCD et PCM de la référence. Pour reproduire la mesure, définir `FM1_PROFILE=1` lors de la compilation avec `compact/build.sh`, puis lancer l’essai OTA de 80 s.

| Fonction chronométrée | Appels en 80 s | Temps cumulé |
|---|---:|---:|
| Boucle du premier cœur invité (`run_blocks`) | 12 549 | 78,52 s |
| Construction des blocs (`build_block`) | 5 072 | 4,57 s |
| Décodage (`decode_any`) | 35 008 | 2,58 s |
| Détection des boucles d’attente (`probe_loop`) | 60 | 1,46 s |

Les appels sont imbriqués. Même si on attribue la totalité des trois dernières lignes à des périodes distinctes, au moins 69,9 s restent dans la boucle du cœur en dehors de ces opérations. Supprimer tout le coût mesuré du décodage économiserait au plus 3,2 % des 80 s sur ce démarrage. Ce profil inclut les accès mémoire et les périphériques servis par la boucle. Il ne donne pas une mesure isolée du coût de chaque instruction.

### Première note calculée directement sur le Brain

Sur l’ESP32-S3 32/16, Felucca 1.8.4 a exécuté le scénario depuis le paquet d’origine. Le Pi a transmis le fichier et recueilli les journaux. Le S3 a calculé les pixels et les échantillons stéréo.

| Point du scénario, horloge FM‑1 à 240 MHz | Temps réel depuis le début | Résultat calculé sur le S3 |
|---|---:|---|
| 1 s invitée | 202,46 s | Écran `d069881f`, silence conforme à la référence |
| Appui C4 à 1,75 s | 444,09 s | Début de l’intervalle de la note |
| Relâchement à 2,30 s | 624,90 s | 24 192 trames, crêtes gauche et droite 6 525, PCM `3c469467` |
| Début de l’accord à 2,70 s | 757,24 s | 17 664 trames de relâchement, PCM `1e152b9b` |

Les sept points atteints ont les mêmes cycles, trames, crêtes et empreintes LCD et PCM que sur ordinateur. La note seule a demandé 180,81 s pour 550 ms musicales, soit environ 329 fois le temps disponible. À la limite de 900 s, le S3 était à 3,141 s invitées, pendant l’accord, avec au minimum 4,83 Mio de PSRAM libre. Brain est revenu sur son build confirmé. La comparaison porte sur les échantillons calculés avant le DAC.

### Banc avec coprocesseur

Le Pi 5 a piloté la dalle, le jack audio et le haut-parleur du vrai Brain en USB. Felucca a tourné 125 s lors de l’essai de démarrage automatique, avec une fin de flux vérifiée et zéro trame manquante. Ce montage valide la séparation entre le moteur d’émulation et les périphériques du Modulox. Le mode autonome dans le boîtier reste à valider. Les essais ont rétabli le build Brain `1.7.0-dev.1` d’origine. La validation physique des jacks MIDI et du modèle 16/8 reste à faire.

## Mesurer un nouveau modèle

Sur un modèle Linux ARM64 ou x86‑64, compiler le lecteur en mode release et lancer le même test avec les deux paquets d’origine depuis la racine du dépôt.

```sh
cargo build --release --locked --manifest-path firmware/fm1-probe/Cargo.toml
firmware/fm1-probe/target/release/modulox-fm1-probe /chemin/felucca-1.8.4.fwsc --polyphony
firmware/fm1-probe/target/release/modulox-fm1-probe /chemin/FM-1_015.fwsc --polyphony
```

Le test injecte les notes en logiciel. Garder les sorties complètes avec le modèle de carte, le processeur, sa fréquence et la mémoire. Lire `host_us` sur la ligne `phase=eight_notes`. La limite de temps réel pour les deux secondes invitées est de 2 000 000 µs, marge pour l’audio et l’écran à vérifier ensuite. Pour le V15, la référence de cette phase est `frames=88256 pcm=8fe0442b lcd=2fd68172`. Pour Felucca 1.8.4, elle est `frames=88192 pcm=b7908f66 lcd=b8f13e44`.

| Paquet | SHA‑256 |
|---|---|
| `felucca-1.8.4.fwsc` | `fdc33af18a8af69a5c4a490afe94e116a5b486608ebb0a17ecb6e539ee3c4ebe` |
| `FM-1_015.fwsc` | `db1642b2b6fa5c2cccb11ffd13878068bb28601678d3644049f99dc40e7edb8a` |

Le résultat du banc donne la capacité de calcul sur un scénario précis. La validation suivante relie le nouvel hôte au Modulox en USB. Elle vérifie le son et l’écran pendant une session de jeu, avec `missing_frames=0`, `i2s_errors=0`, correspondance des empreintes et retour au Brain d’origine. Si le nouveau modèle utilise un autre microcontrôleur, le portage embarqué du décodeur est dans `compact/`. Adopter les paramètres de mémoire et de carte du modèle avant tout essai OTA. [Commandes de compilation et de validation matérielle](README.md)

Le banc accepte aussi une horloge FM‑1 de 60 à 240 MHz, par exemple `--polyphony 120`. Le champ `starved_halves` compte, pour chaque phase, les demi-tampons que le firmware invité semble avoir manqué de remplir. Le temps hôte et les ruptures du flux physique se mesurent séparément.

Sur le Pi 5, le V15 a pris 2,385 s à 240 MHz et 1,994 s à 120 MHz pour deux secondes d’accord, avec le même PCM et zéro demi-tampon manqué. À 100 MHz, il a pris 1,937 s avec un demi-tampon manqué et un PCM différent. Felucca à 60 MHz a pris 0,480 s avec zéro demi-tampon manqué pendant l’accord et un PCM différent de celui à 240 MHz. À horloge identique, les 84 points mesurés sur PC et Pi concordent pour les cycles, le LCD, les trames, les crêtes, le PCM et les demi-tampons.
