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
