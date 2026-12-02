# Notes de Claude · FM‑1 sur Modulox

Session du 2 décembre 2026, à partir de `codex/fm1-on-modulox` (`71444e2`). Question posée : faire tourner en temps réel les firmwares FM‑1 d’origine sur le Brain ESP32‑S3.

## État

Le temps réel sur l’ESP32‑S3 n’est pas atteint. Un levier réduit l’écart d’environ 170 fois à environ 28 fois pour Felucca 1.8.4. Il est intégré au banc sous le nom `FM1_GUEST_MHZ`.

Toutes les mesures viennent d’un PC x86‑64 sous WSL, avec Felucca 1.8.4. Aucune mesure n’a été faite sur un boîtier : le Modulox n’apparaissait pas sur l’USB du poste. Le V15 n’a pas été testé, faute du paquet. L’image ESP32‑S3 n’a pas été construite, faute d’ESP‑IDF 5.4.1. La bibliothèque Rust Xtensa compile avec `compact/build.sh` et exporte `modulox_fm1_probe_clocked`.

## Mesures

Scénario de `--polyphony`, JIT x86‑64, horloge invitée de 240 MHz.

| Phase | Cycles avec instruction exécutée | Part passée en interruption |
|---|---:|---:|
| Une note, 1,0 s | 97,9 % | 18,4 % |
| Accord de huit notes, 2,0 s | 97,9 % | 18,5 % |

La boucle principale de Felucca tourne sans attente et redessine l’écran : 68 959 révisions LCD pendant les deux secondes de l’accord. L’interruption audio coûte environ 44 millions d’instructions par seconde, quelle que soit la polyphonie.

Balayage de l’horloge invitée, accord de huit notes, audio comparé au rendu à 240 MHz après alignement :

| Horloge | Temps hôte | Corrélation | Niveau RMS | Saut maximal entre échantillons |
|---:|---:|---:|---:|---:|
| 240 MHz | 0,672 s | 1,000 | 1 357 | 988 |
| 120 MHz | — | 0,975 | 1 348 | 972 |
| 80 MHz | — | 0,978 | 1 361 | 1 034 |
| 60 MHz | 0,227 s | 0,974 | 1 356 | 1 037 |
| 50 MHz | — | 0,980 | 1 366 | 903 |
| 45 MHz | — | 0,977 | 1 361 | 1 043 |
| 40 MHz | 0,164 s | 0,974 | 1 353 | 1 011 |
| 35 MHz | — | 0,014 | 926 | 2 161 |
| 30 MHz | — | 0,013 | 962 | 2 291 |

Les temps hôte viennent du banc du dépôt. Le seuil de Felucca est entre 35 et 40 MHz. À 240 MHz, les empreintes restent celles de la documentation : `frames=88192 pcm=b7908f66 lcd=b8f13e44`. Elles changent aux autres horloges, car le rendu dépend de l’instant où la boucle d’interface est interrompue. La corrélation de 0,97 plutôt que 1 n’a pas été expliquée en détail et l’écoute reste à faire.

Interpréteur sur PC, accord de huit notes à 240 MHz : 160 millions d’instructions par seconde pour le moteur de référence, 151 pour le moteur compact à cache borné (`ICACHE_BITS = 14`, `bops` limité à 2^15). Le cache borné coûte donc environ 6 % sur PC.

## Lecture pour l’ESP32‑S3

L’essai embarqué du 2 décembre a exécuté 112,9 millions de cycles invités en 80 s, soit environ 1,4 million d’instructions par seconde. Avec l’horloge à 40 MHz, Felucca en demande 40 millions. Il reste un facteur 28. À 240 MHz hôte, cela laisse 6 cycles par instruction invitée.

L’interpréteur ne peut pas descendre à ce coût. La voie restante est une traduction du code Pi32v2 en code Xtensa natif, à l’import sur l’ordinateur ou sur le boîtier. Pistes notées, aucune vérifiée :

- Sur l’ESP32‑S3, les adresses de données et d’instructions de la PSRAM passent par la même table MMU. Du code écrit en PSRAM devrait pouvoir s’exécuter par l’adresse miroir, comme le fait le composant `elf_loader` d’Espressif.
- `fm1-core` décode déjà les instructions en micro‑opérations (`Fast`) et contient des générateurs x86‑64, ARM64 et WebAssembly. Un générateur Xtensa peut partir de là.
- Une traduction hors ligne peut se valider sur PC contre les empreintes de référence avant tout essai matériel.
- Réglages non mesurés du banc embarqué : il compile en `opt-level=z`, le code tourne depuis la flash et la RAM invitée est en PSRAM.

## À faire ensuite

1. Construire l’image avec `-D FM1_GUEST_MHZ=60` et la mesurer sur un 32/16.
2. Mesurer le V15 avec `FM1_GUEST_MHZ` sur le Pi 5. S’il tourne aussi à vide, l’horloge réduite peut supprimer ses coupures sur l’accord de huit notes.
3. Écouter Felucca à 60 et 40 MHz sur le pont USB.
4. Décider du prototype de traduction Pi32v2 vers Xtensa.

## Rejouer les mesures

`bench/` compte les instructions par phase, la part en interruption, les révisions LCD et enregistre le PCM. `cmp.py` compare les enregistrements à celui de 240 MHz et demande NumPy.

```sh
cd firmware/fm1-probe/claude/bench
mkdir -p out
cargo build --release
for mhz in 240 120 80 60 50 45 40 35 30; do
  target/release/fm1-bench /chemin/felucca-1.8.4.fwsc jit $mhz out/pcm_$mhz.raw
done
python3 cmp.py out
```
