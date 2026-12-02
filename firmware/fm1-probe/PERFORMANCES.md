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

Le Pi 5 a piloté la dalle, le jack audio et le haut-parleur du vrai Brain en USB. Felucca a tourné 125 s lors de l’essai de démarrage automatique, avec une fin de flux vérifiée et zéro trame manquante. Ce montage valide la séparation entre le moteur d’émulation et les périphériques du Modulox. Le mode autonome dans le boîtier reste à valider. Les essais ont rétabli le build Brain `1.7.0-dev.1` d’origine. La validation physique des jacks MIDI et du modèle 16/8 reste à faire.

## Charge réelle de Felucca et horloge invitée

À 240 MHz, Felucca 1.8.4 exécute une instruction pendant 97,9 % des cycles, y compris sans note jouée. Sa boucle principale tourne sans attente et redessine l’écran en continu. L’interruption audio occupe 18,5 % des cycles, soit environ 44 millions d’instructions par seconde, avec une note comme avec huit. Le reste du budget de 240 MHz sert à la boucle d’interface.

`FM1_GUEST_MHZ` règle l’horloge du processeur invité, de 1 à 240. Les minuteries et le DAC invités gardent leur cadence réelle. Seul le nombre d’instructions disponibles par seconde change. Sur PC x86‑64 avec le JIT, pour l’accord de huit notes de `--polyphony` avec Felucca 1.8.4 :

| Horloge invitée | Temps réel pour 2,00 s invitées | Audio comparé à 240 MHz |
|---:|---:|---|
| 240 MHz | 0,672 s | Référence, `pcm=b7908f66 lcd=b8f13e44` |
| 60 MHz | 0,227 s | Corrélation 0,97, mêmes niveaux, pas de saut d’échantillon anormal |
| 40 MHz | 0,164 s | Corrélation 0,97, mêmes niveaux, pas de saut d’échantillon anormal |
| 35 MHz | non retenu | Signal dégradé : corrélation 0,01, niveau en baisse de 32 %, sauts doublés |

Le seuil de Felucca se situe entre 35 et 40 MHz. Les empreintes PCM et LCD de référence ne valent qu’à 240 MHz, car le rendu dépend de l’instant où la boucle d’interface est interrompue. Le V15 et le comportement à l’écoute sur le boîtier restent à mesurer avec cette option.

```sh
FM1_GUEST_MHZ=60 firmware/fm1-probe/target/release/modulox-fm1-probe /chemin/felucca-1.8.4.fwsc --polyphony
```

L’option s’applique aussi à `--jit`, `--realtime`, `--link` et `--play`. Pour le banc embarqué, passer `-D FM1_GUEST_MHZ=60` à `idf.py`. La bibliothèque Xtensa compile avec cette option. L’image ESP32‑S3 correspondante reste à construire et à mesurer sur un boîtier.

Pour l’ESP32‑S3, la cible passe de 240 à environ 40 millions d’instructions invitées par seconde pour Felucca. L’interpréteur embarqué en a exécuté environ 1,4 million par seconde lors de l’essai du 2 décembre. L’écart à combler est donc d’environ 28 fois avec l’horloge réduite. À 240 MHz hôte, 40 millions d’instructions invitées par seconde laissent 6 cycles par instruction. Sur PC, le moteur compact à cache borné interprète à 151 millions d’instructions par seconde contre 160 pour le moteur de référence. La taille des caches explique donc peu l’écart sur le S3. Atteindre 6 cycles par instruction demande une traduction du code Pi32v2 en code Xtensa natif, à l’import ou sur le boîtier.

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
