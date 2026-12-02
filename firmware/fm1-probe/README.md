# FM‑1 sur Modulox

[Bilan de performance et commandes pour qualifier un nouveau modèle](PERFORMANCES.md)

Le banc utilise le noyau [fm1-emu](https://github.com/joakimeriksson/fm1-emu) à la révision `364138f70a030d95d2003dbf16f5d191ffaffe01`. Il charge le paquet [Felucca 1.8.4](https://github.com/hugelton/Felucca/releases/tag/v1.8.4) d’origine et mesure l’horloge invitée, le temps hôte et les sorties LCD et PCM sur le même scénario d’appuis. Le paquet vérifié porte le SHA-256 `fdc33af18a8af69a5c4a490afe94e116a5b486608ebb0a17ecb6e539ee3c4ebe`. Pour le test d’exécution sur le S3, il est reçu en PSRAM après le démarrage du banc.

## Reproduire le test

Pour la référence sur ordinateur, exécuter `cargo run --release --locked --manifest-path firmware/fm1-probe/Cargo.toml -- /chemin/felucca-1.8.4.fwsc`. Le scénario joue un C4, puis un accord C4–E4–G4 à 240 MHz invités.

1. Installer un toolchain Xtensa Rust avec ses sources. Le banc a été compilé avec [esp-rs 1.97.0.0](https://github.com/esp-rs/rust-build/releases/tag/v1.97.0.0) et ESP-IDF 5.4.1.
2. Sous Linux ou WSL, définir `FM1_PACKAGE` vers le paquet officiel et lancer `bash firmware/fm1-probe/compact/build.sh /chemin/fm1-emu /chemin/travail`. Le script prend le checkout amont épinglé, compacte les données du décodeur dans un dossier de travail, puis compile le banc sur ordinateur et pour Xtensa. `FM1_RUST_TOOLCHAIN` permet de choisir le nom du toolchain, par défaut `esp`.
3. Dans un shell ESP-IDF, lancer `idf.py -C firmware/fm1-probe -B /chemin/build -D FM1_PROBE_ARCHIVE=/chemin/travail/probe/target/xtensa-esp32s3-espidf/release/libmodulox_fm1_probe.a build`. Si `CARGO_TARGET_DIR` est défini, prendre l’archive dans ce dossier.
4. Lancer `python firmware/fm1-probe/run_ota.py --port COMx /chemin/build/modulox_sine_32m16m.bin /chemin/felucca-1.8.4.fwsc` sur un 32/16 identifié, avec Python et pySerial. Le script interroge Brain, envoie le banc dans le slot OTA inactif, puis attend la console du banc. Le banc vérifie l’empreinte du paquet avant de l’exécuter et redémarre dans le Brain confirmé après la mesure. L’application de test est conçue pour un premier démarrage OTA avec retour possible.

Le budget par défaut est de 80 secondes réelles. Pour mesurer la première note et l’accord sur le S3, ajouter `-D FM1_PROBE_SECONDS=900` à la commande de compilation ESP-IDF. Le lanceur lit le budget annoncé par la carte. Le minuteur de secours embarqué reste actif même si le câble USB de données est déconnecté et que la carte reste alimentée. Pour comparer une fréquence différente, définir par exemple `FM1_PROBE_MHZ=60` lors de la compilation avec `compact/build.sh`. Le script utilise alors cette horloge pour la référence PC et le banc Xtensa. L’ESP32-S3 reste à sa fréquence normale de 240 MHz.

## Contrôle d’équivalence

Le compactage conserve les masques, la priorité et les opérandes de chaque instruction. Il écarte les échantillons de décodage pour lesquels aucun autre masque ne peut correspondre. Le décodeur compact utilise aussi le premier octet pour sélectionner les classes candidates, dans l’ordre du décodeur de référence. Sur ordinateur, les deux variantes ont donné les mêmes cycles invités, empreintes LCD, volumes et empreintes PCM aux neuf points de contrôle de Felucca 1.8.4.

## Mesure sur le Modulox du 2 décembre 2026

| Mesure | Résultat |
|---|---:|
| Application de test | 1 444 080 octets |
| Paquet Felucca vérifié par le boîtier | 610 286 octets |
| 24 002 560 cycles invités, soit 100 ms à 240 MHz | 44,53 s réelles |
| 43 962 449 cycles invités, soit 183,18 ms | 80,13 s réelles |
| Minimum de PSRAM libre pendant le test | 6,19 Mio |
| Retour OTA | Brain `1.7.0-dev.1`, même identifiant de build, slot `ota_0` confirmé |

Le délai de mesure a été atteint pendant le démarrage du firmware invité, avant la première note et avant le premier menu visible. Le temps hôte sur cet intervalle est environ 437 fois le temps invité. Le slot d’essai est invalidé au retour. Le résultat mesure le portage interprété à cache borné de cette révision. La latence de jeu, le séquenceur et les sorties physiques du FM‑1 restent à mesurer.

Avec le décodeur indexé, le même boîtier a atteint le point de contrôle de 100 ms en 40,71 s, puis celui de 250 ms en 64,89 s, avec les mêmes empreintes que le PC. À la limite de 80,00 s, il avait exécuté 112 924 029 cycles invités, soit 470,52 ms à 240 MHz. Le banc a mesuré un minimum de 5,75 Mio de PSRAM libre et a vérifié le retour au même Brain.

Le script embarqué utilise désormais `opt-level=s`. Sur le 32/16, cette compilation a atteint 628,96 ms invités en 80,00 s et produit une image de 1 511 664 octets. [Comparaison des profils de compilation et du cache](PERFORMANCES.md#options-de-compilation-et-cache-du-brain)

## Exécution sur Raspberry Pi 5

Le JIT du Raspberry Pi 5 a exécuté 4,5 secondes invitées en 3,12 secondes réelles, avec les neuf empreintes LCD et PCM de la référence PC. La partie qui joue l’accord a exécuté 1,2 seconde invitée en 0,89 seconde réelle.

Le scénario temps réel enregistre des notes dans le séquenceur de Felucca, relâche les touches, puis démarre la lecture. Il a tourné 60 secondes sur le Pi 5 avec 2 647 058 trames consommées, zéro trame manquante dans le tampon de test et un minimum de 2 695 trames en réserve (61 ms). Le JIT a pris 42,40 secondes cumulées sur les 60 secondes. Le scénario a relevé 476 révisions d’écran et un signal après le relâchement des touches. Ce premier essai utilise une horloge de lecture simulée.

```sh
rustup target add aarch64-unknown-linux-musl
CARGO_TARGET_AARCH64_UNKNOWN_LINUX_MUSL_LINKER=rust-lld cargo build \
  --manifest-path firmware/fm1-probe/Cargo.toml --release --locked --target aarch64-unknown-linux-musl
# Sur le Pi après avoir copié l'exécutable et le paquet
./modulox-fm1-probe felucca-1.8.4.fwsc --jit
./modulox-fm1-probe felucca-1.8.4.fwsc --realtime
```

### Charge polyphonique du V15

`./modulox-fm1-probe FM-1_015.fwsc --polyphony` mesure le temps de rendu sur le processeur hôte. Le scénario envoie une note MIDI, la relâche, puis maintient un accord de huit notes pendant deux secondes invitées à 240 MHz. Il publie les durées, les cycles, le nombre de trames, la crête et les empreintes PCM et LCD par phase. La même commande accepte Felucca 1.8.4.

| Paquet d’origine | Durée invitée de l’accord | Pi 5 à 2,4 GHz | PC x86-64 |
|---|---:|---:|---:|
| FM‑1 V15 | 2,00 s | 2,38 s | 1,05 s |
| Felucca 1.8.4 | 2,00 s | 1,42 s | 0,68 s |

Sur les six phases de chaque paquet, le PC et le Pi ont produit les mêmes cycles, trames, crêtes et empreintes. L’accord V15 exige environ 19 % de débit de calcul supplémentaire sur le Pi pour atteindre le temps réel, avant toute marge pour les transferts. Le profilage du passage V15 attribue environ 44 % des cycles CPU au code généré par le JIT. La compilation ciblée Cortex‑A76 a donné entre 2,39 et 2,40 s sur ce passage. Une variante qui raccourcit les lectures ARM64 d’octets et de demi-mots a donné 2,37 s pour le V15, avec les mêmes empreintes. Le lecteur garde le moteur épinglé à la révision de référence.

## Pont USB vers le Modulox

Le Pi émet environ 176,5 kB/s de PCM stéréo 16 bits et envoie les bandes LCD modifiées. Le S3 centre les 240 × 240 pixels du FM‑1 sur sa dalle 280 × 240. Le banc utilise les pilotes d’écran et de codec du Brain, avec le jack casque à 63 % et le haut-parleur désactivé. L’essai passe par le slot OTA inactif et se termine par un retour au Brain confirmé.

```sh
idf.py -C firmware/fm1-probe -B /chemin/build-link \
  -D SDKCONFIG=/chemin/sdkconfig-link -D FM1_LINK_PROBE=ON build

# Sur le Pi avec le Modulox 32/16 branché en USB et pySerial installé
python3 run_ota.py --port /dev/ttyACM0 --stream-executable ./modulox-fm1-probe \
  modulox_sine_32m16m.bin felucca-1.8.4.fwsc
```

Le banc vérifie la continuité PCM entre le Pi et les blocs confiés au DMA I2S. Une écoute au casque ou une capture analogique qualifie la sortie après le codec. Le DAC invité tourne à 44 117,65 Hz et le Modulox à 44 100 Hz en nominal. Le tampon absorbe cette différence pendant l’essai court. Pour un usage continu, le débit doit être ajusté sur la consommation mesurée du S3. [Architecture et E/S fm1-emu](https://github.com/joakimeriksson/fm1-emu#how-it-works)

Le 2 décembre 2026, Felucca a tourné 60 secondes sur le Pi 5 relié en USB au Modulox 32/16. Le banc a relevé 2 651 136 trames PCM stéréo reçues et confiées à I2S, zéro trame manquante et zéro erreur I2S. L’empreinte PCM `db4a3c5d` correspondait à celle du Pi. Le pilote LCD a terminé 2 486 transferts de bandes et l’écran de Felucca a été observé sur le Modulox. Après l’essai, le script a vérifié le retour au même build de Brain `1.7.0-dev.1` dans le slot confirmé `ota_0`. L’image de test a occupé le slot OTA inactif.

Le séquenceur de référence sur PC produit des groupes d’attaques espacés de deux secondes. À l’écoute sur le Modulox, des claquements ont été signalés. Un second essai a transmis des tons de 440 Hz et de 660 Hz suivis d’un accord de Felucca capturé sur PC. Pour ce signal de 31,5 secondes, les 1 389 150 trames envoyées à I2S et leur empreinte `9255719b` correspondent à la référence, avec zéro trame manquante et zéro erreur I2S.

Le haut-parleur est resté désactivé pendant le test du séquenceur et celui du jack. Lors du premier essai au micro, le pilote du WM8960 a signalé un défaut d’activation. Les deux essais suivants ont rapporté une activation correcte. Avec l’UMIK‑1 placé à environ 10 cm de la grille, l’essai de calibration a mesuré les tons 660 Hz, 990 Hz, puis 660 Hz dans l’ordre attendu. Le haut-parleur était en mode gauche et droite à −24 dB. Le boîtier a reçu 771 750 trames PCM sans perte, le pilote du codec a confirmé l’activation et le script a rétabli Brain.

La façade expose le choix du canal, le niveau et l’état du haut-parleur. Chaque nouvelle session démarre avec le haut-parleur coupé.

Le jack casque a ensuite été relié au Line In Realtek du PC. Une porteuse continue à 440 Hz, séparée par des silences, a été envoyée pendant 36 secondes. Les 1 587 600 trames correspondaient aux données soumises à I2S, sans perte. Sur les deux canaux du Line In, une perturbation à 50 Hz domine et environ 30 % des échantillons saturent, même pendant les silences. En débranchant le câble côté Modulox, la composante à 50 Hz passe de −4,2 à environ −47,5 dBFS et l’écrêtage disparaît.

Avec l’USB et le Line In sur le même PC, la capture retrouve les notes MIDI à 329,6 Hz et 440 Hz de Brain, sans écrêtage. Le pont a ensuite restitué 811 440 trames d’un étalon stéréo suivi du signal d’un accord de Felucca, sans perte ni erreur I2S. Le Line In a détecté le 440 Hz injecté sur le premier canal PCM et le 660 Hz sur le second. Ils arrivent respectivement sur les canaux 2 et 1 de cette capture. L’origine de cette permutation reste à établir. La fondamentale à 261,63 Hz et sa première harmonique à 523,25 Hz se retrouvent dans le signal Felucca capté. Aucun échantillon de cette capture n’écrête.

## Lecteur piloté depuis le navigateur

Sur le Pi, placer `control.py`, `control.html`, `control.css` et `control.js` dans le même dossier. Lancer le lecteur avec l’exécutable ARM64 construit plus haut.

```sh
python3 control.py --binary ./modulox-fm1-probe --data ./firmwares --port 8765
```

Le port est local au Pi. Ouvrir `http://127.0.0.1:8765` depuis le Pi. Si le serveur SSH autorise le transfert de port, `ssh -L 8765:127.0.0.1:8765 <utilisateur>@<pi>` permet d’utiliser cette adresse depuis un autre ordinateur. Le serveur SSH du Pi d’essai refuse ce transfert. Importer un paquet `.fwsc`, le sélectionner et démarrer. Les boutons, les sept encodeurs, le Master et les 27 touches pilotent le firmware invité. Les touches se jouent à la souris, au toucher ou au clavier. **Maintien** conserve les notes de la façade jusqu’au prochain appui ou jusqu’à **Relâcher les touches**. Web MIDI transmet les notes et permet d’assigner les commandes à des messages Note ou CC.

L’import stocke le paquet octet pour octet. Chaque empreinte SHA‑256 a sa propre flash virtuelle et les écritures invitées sont enregistrées atomiquement. Sur le Pi 5, Felucca a produit un signal pendant un accord tenu par l’API web et a retrouvé le preset `ANALOG 01` dans le slot utilisateur U01 après arrêt et redémarrage.

Pour l’essai avec le boîtier, copier aussi `run_ota.py` et l’image du pont USB sur le Pi. Utiliser un dossier de données dédié au banc ou arrêter le lecteur qui l’utilise déjà.

```sh
python3 run_ota.py --port /dev/ttyACM0 --stream-executable ./modulox-fm1-probe \
  --web-port 8765 --web-data ./firmwares modulox_sine_32m16m.bin felucca-1.8.4.fwsc
```

Cette session de table démarre le paquet indiqué, puis rend le boîtier au Brain confirmé après environ 70 secondes. Pour changer de paquet sur ce banc physique, relancer une session avec le nouveau paquet pris en charge par le lanceur. La façade sans boîtier permet de changer de paquet directement et sert l’aperçu LCD. L’installation permanente du pont et le réglage de la cadence USB pour une session prolongée restent à valider.

Sur le Pi 5 et le Modulox 32/16, les requêtes de la façade ont déclenché un accord tenu, un pas d’encodeur et un aller-retour Note On / Note Off. Le boîtier a traité 3 037 440 trames stéréo sans manque ni erreur I2S et 145 bandes LCD. La correspondance PCM et le retour à Brain `1.7.0-dev.1` ont été vérifiés. Le câble analogique était débranché pendant ce test.

## Pont réutilisable et lancement automatique

L’image `FM1_LINK_SERVICE` garde l’I2S actif entre deux lecteurs. Le Pi mesure le nombre de trames en attente sur le S3 quatre fois par seconde et corrige son débit pour suivre l’horloge I2S. Le lecteur prépare une seconde de PCM sur le Pi pour couvrir les premières compilations du JIT. Il charge d’abord 6 144 trames dans le Modulox et cadence le reste sans écarter de trames. La boucle vise ensuite une réserve mesurée d’environ 3 584 trames. Le test unitaire simule dix minutes avec des écarts allant jusqu’à ±1 600 ppm.

```sh
idf.py -C firmware/fm1-probe -B /chemin/build-bridge-32 \
  -D SDKCONFIG=/chemin/sdkconfig-bridge-32 \
  -D FM1_LINK_SERVICE=ON -D MODULOX_MODEL=s3-32m16m build
idf.py -C firmware/fm1-probe -B /chemin/build-bridge-16 \
  -D SDKCONFIG=/chemin/sdkconfig-bridge-16 \
  -D FM1_LINK_SERVICE=ON -D MODULOX_MODEL=s3-16m8m build
```

Le 16/8 produit `modulox_sine.bin` avec la flash DIO de 16 Mio et sa table de partitions d’origine. Le 32/16 produit `modulox_sine_32m16m.bin` pour la flash octale de 32 Mio. Le banc refuse d’envoyer une image quand son identifiant ou sa disposition ne correspond pas au boîtier.

```sh
# Essai de changement de firmware, puis retour au Brain
python3 run_ota.py --service-trial --port /dev/ttyACM0 \
  --stream-executable ./modulox-fm1-probe --web-port 8765 --web-data ./firmwares \
  modulox_sine_32m16m.bin felucca-1.8.4.fwsc
```

L’option explicite `--service-install` à la place de `--service-trial` fait du pont l’image de démarrage quand l’essai confirme le flux USB. Brain reste dans l’autre slot. Une fois le lecteur arrêté, `modulox-fm1-probe --restore-brain /dev/ttyACM0` demande son retour. Le pont propose aussi la restauration par appui simultané de deux secondes sur les boutons gauche et droite du Modulox. Le firmware garde son écran d’attente et remplit l’I2S de silence lorsque son hôte est déconnecté.

Lancer `control.py` avec `--continuous --device <chemin-du-pont>` pour retrouver le dernier paquet et relancer le lecteur quand le pont réapparaît. L’unité `modulox-fm1.service` attend l’exécutable et les fichiers de la façade dans `~/.local/lib/modulox-fm1`, ainsi qu’un lien `~/.local/share/modulox-fm1/bridge` vers le port stable sous `/dev/serial/by-id`. Copier l’unité sous `~/.config/systemd/user` et activer le service utilisateur pour une installation destinée à démarrer seule. Un gestionnaire utilisateur actif au démarrage du Pi permet l’exécution sans ouverture de session.

L’accès depuis un autre ordinateur peut utiliser un tunnel SSH autorisé ou une adresse HTTPS sur le réseau. Pour cette seconde option, passer `--bind <IP-du-Pi> --https-origin https://<nom-du-pi>:8765 --certificate <certificat> --private-key <clé> --token-file <fichier>`. Le certificat doit être approuvé par le navigateur et correspondre au nom utilisé. Le navigateur demande l’identifiant `modulox` et la chaîne contenue dans le fichier, qui doit compter au moins 24 caractères ASCII imprimables. Le service reste local par défaut.

Sur le Pi 5, [Felucca 1.8.3](https://github.com/hugelton/Felucca/releases/tag/v1.8.3) et le [M‑VAVE V15](https://github.com/m-vave/fm1_open) ont aussi exécuté les 4,5 secondes du scénario avec LCD et PCM, en respectivement 3,15 et 3,84 secondes. Les 18 points de contrôle concordent avec la référence x86-64. Le V15 a utilisé son paquet de mise à jour relayé par le [Firmware Hub](https://thefirmwarehub.com/fw/mvave/FM-1_015.fwsc), empreinte SHA‑256 `db1642b2b6fa5c2cccb11ffd13878068bb28601678d3644049f99dc40e7edb8a`.

Sur le pont réutilisable du 32/16, Felucca 1.8.4 a envoyé 887 936 trames. Le V15 a ensuite démarré à froid sur le même pont et envoyé 2 072 896 trames. Les empreintes PCM entre émetteur et récepteur concordent et les deux sessions ont terminé sans trame manquante ni erreur I2S. Les réserves mesurées étaient de 3 456 à 3 840 trames pour Felucca et de 3 200 à 3 840 pour le V15. Le banc a vérifié le retour au même Brain.

### Rafraîchissement de la dalle

Le lecteur détecte les colonnes modifiées dans chaque bande de huit lignes. Sur un pont compatible, il n’envoie que le rectangle modifié et compresse les suites de pixels RGB565 identiques. Une bande peu compressible peut toujours être transmise au format brut. Le lecteur impose un budget de 160 kB/s à l’écran pour préserver le flux audio. Le pont calcule une empreinte sur les pixels et coordonnées dessinés pour vérifier qu’ils correspondent aux données du lecteur.

Sur le Pi 5, deux exécutions du même scénario Felucca de 60 secondes ont utilisé un port série simulé et le décodeur C++ du pont. Le premier écran complet est passé de 704 à 122 ms. Le volume transmis pour l’écran est passé de 9 545 772 à 763 647 octets. Les deux modes ont produit les mêmes 2 651 136 trames PCM, avec l’empreinte `db4a3c5d` et sans manque dans le tampon simulé.

Sur le Modulox 32/16, les 30 premières bandes sont arrivées à la dalle en 144 puis 131 ms sur deux essais avec compression. Le temps part de l’ouverture de la session USB et s’arrête à la fin du dernier transfert SPI, après le démarrage du firmware invité sur le Pi.

Le test de démarrage a confirmé le pont dans le slot OTA, redémarré le S3, puis lancé le lecteur par un service systemd utilisateur temporaire sur le Pi 5. Le lecteur a ouvert automatiquement son dernier paquet Felucca 1.8.4 et répondu à un appui maintenu. La session a duré 125 secondes. À 115 secondes, le compteur logiciel était toujours à zéro trame manquante et la réserve mesurée était de 3 456 trames. Le service a terminé avec une vérification PCM et I2S réussie. Le test a ensuite restauré le build Brain d’origine dans `ota_0`. L’unité durable est fournie pour installation.

## Décision pour la suite

Retenir un hôte ARM64 pour le prototype de lecture temps réel des paquets FM‑1 d’origine. Le Pi 5 a exécuté le paquet directement et fourni les trames au Modulox à travers son USB existant. Le S3 reste l’interface avec la dalle et le codec. Ce montage de table permet de travailler sur les commandes et la latence sans modifier la carte.

La qualification doit encore couvrir la latence analogique jusqu’au jack, les connecteurs MIDI avec un appareil externe et le modèle 16/8 sur un boîtier.

### Rejouer l'accord de huit notes directement sur le S3

Utiliser `FM1_PROBE_SCENARIO=midi8 FM1_PROBE_MHZ=40 FM1_STACK_COUNTER=1` avec `compact/build.sh`, puis compiler l'image de mesure avec `-D FM1_PROBE_SECONDS=900`. Le banc accepte de 30 à 240 MHz invités. Le scénario `midi8` transmet la même suite de notes MIDI que `--polyphony 40` sur ordinateur et garde les six mêmes limites de phase. Pour l'accord, lire `interval_us` à `guest_ms=6600` et `starved_halves` sur la ligne `phase=eight_notes`. Le budget est de 2 000 000 µs pour produire cet accord en temps réel. Le scénario par défaut reste celui des trois touches en façade. [Résultats matériels et comparaison avec Claude](PERFORMANCES.md#comparaison-avec-les-recherches-de-claude)

## MIDI sur jack

Le firmware Brain initialise l’entrée MIDI TRS sur le GPIO 21 et laisse le TX à `UART_PIN_NO_CHANGE`. Le pont reprend l’entrée sur UART2 à 31 250 bit/s. Les octets rejoignent l’entrée MIDI TRS du firmware invité. Les relâchements envoyés par le navigateur ne concernent que ses propres notes et pédales.

Le FM‑1 invité émet par son USB MIDI virtuel. Quand le GPIO du circuit MIDI OUT du Modulox est confirmé, `-D FM1_MIDI_TX_GPIO=<gpio>` active le transfert de ces messages vers l’UART physique. La valeur par défaut conserve la sortie physique inactive. Le brochage de la sortie et les deux connecteurs restent à qualifier avec du matériel MIDI externe. [Ports décrits par RaspiAudio](https://raspiaudio.com/product/brain/)

Le bouclage interne de l’UART, avec `-D FM1_LINK_SERVICE=ON -D FM1_MIDI_LOOPBACK_TEST=ON`, sert à vérifier le trajet numérique sans appareil MIDI branché. Cette image de test utilise `--service-trial` et revient à Brain. L’essai réel a transmis les six octets d’un Note On / Note Off sans perte. Felucca a produit un pic de 6 525, puis son signal est revenu sous 100 après le relâchement. Dans la même session, la façade a activé le haut-parleur à −30 dB puis l’a coupé, avec état confirmé par le codec. Le pont a traité 3 019 264 trames audio sans perte ni erreur I2S, puis le script a vérifié le retour au build Brain d’origine.

Sur ce même boîtier, l’intervalle entre l’envoi de la note par l’UART et la fin du premier bloc DMA I2S contenant un échantillon d’amplitude absolue d’au moins 256 est passé de 121,5 à 76,0 ms après réduction de la réserve audio. Un bloc représente 5,8 ms. Le second essai a traité 80 accords de huit notes depuis l’API du navigateur. Sur l’ensemble des 3 019 264 trames, les empreintes PCM entre le Pi et l’I2S concordent, sans perte ni erreur. La réserve pendant les accords était de 1 152 à 1 408 trames. Le pic de mémoire résidente observé pour le lecteur sur le Pi était de 65,8 Mio. Le banc a vérifié le retour au même Brain.

Le réglage expérimental de `player.rs` utilisait `PREFILL=1792`, `STARTUP_FRAMES=3072` et une cible de 1 280 trames avec un gain de correction de 0,0000025. Le lecteur livré conserve la réserve standard de 3 584 trames. Le FM‑1 V15 a reproduit des coupures lors d’accords de huit notes avec les deux réserves sur le Pi 5. La validation précédente du V15 couvre le démarrage et le scénario de jeu plus léger.

## Utiliser le kit sur le Pi 5

Décompresser l’archive dans un dossier de travail. `sha256sum -c SHA256SUMS` vérifie les fichiers. Choisir `modulox_sine_32m16m.bin` pour le 32/16 et `modulox_sine.bin` pour le 16/8. Les commandes `--service-trial` et `--service-install` décrites plus haut distinguent l’essai avec retour automatique de l’installation opt-in. Utiliser un fichier `.fwsc` d’origine fourni séparément et installer pySerial pour communiquer avec le Modulox.

Pour recréer l’archive à partir du dépôt, utiliser `package_bridge.py --arm64 <exécutable> --bridge-16 <image-16> --bridge-32 <image-32> --engine-license <licence-fm1-emu> --output <archive.zip>`.
