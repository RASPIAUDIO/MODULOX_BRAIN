# Felucca natif sur le Modulox Brain 32/16

Ce banc compile le moteur et l’interface de Felucca en Xtensa. L’ESP32‑S3 fait tourner l’interface sur le cœur 0 et produit le PCM stéréo à 44,1 kHz sur le cœur 1. Le pilote Brain envoie les pixels sur la dalle et les échantillons par I2S au WM8960. Le PC sert à charger l’application et à lire les journaux. [Port CoreS3 utilisé comme base](https://github.com/hugelton/Felucca/tree/d187f2fb33564db862219f3c155e629bd8ffd5f2/platforms/m5stack)

L’image de test enchaîne 30 secondes de rendu. Elle affiche Felucca, injecte une note et un accord MIDI, rejoue l’accord avec la polyphonie activée sur la première piste, puis lance le motif de démonstration de Felucca. Pendant le motif, le bouton central du Brain commande lecture et arrêt. L'entrée TRS MIDI du Brain est lue sur UART2, GPIO 21. Le jack audio et le haut-parleur utilisent les réglages de volume du banc. Le stockage de Felucca est en PSRAM pendant cet essai. Après la mesure, le lanceur vérifie le retour au build Brain et à la partition d’origine.

## Construire et lancer

Avec ESP-IDF 5.4.1, récupérer le commit et les sous-modules de Felucca. Générer les assets avec Python, Pillow avec libraqm et fontTools. Pour une compilation IDF sous Windows, les assets peuvent être générés sous WSL depuis le même dossier.

```sh
git clone https://github.com/hugelton/Felucca.git felucca-src
git -C felucca-src checkout d187f2fb33564db862219f3c155e629bd8ffd5f2
git -C felucca-src submodule update --init --recursive
(cd felucca-src && sh platforms/gen.sh)

idf.py -C firmware/fm1-probe -B /chemin/build-felucca \
  -D SDKCONFIG=/chemin/build-felucca/sdkconfig \
  -D FELUCCA_SOURCE=/chemin/felucca-src build

python firmware/fm1-probe/run_ota.py --port COM66 --native-felucca \
  /chemin/build-felucca/modulox_sine_32m16m.bin
```

Utiliser le port série du Brain connecté. Sur Linux, ce sera généralement `/dev/ttyACM0`. La commande écrit l’application dans le slot OTA inactif. Le délai de secours embarqué provoque le retour à Brain même si le PC perd la connexion de données. Le test écrit sa flash de travail en RAM.

`prepare.py` reprend la couche de portage de la révision Felucca indiquée, avec ses notices. Le code DSP, les assets et les licences associés proviennent de ce dépôt et de ses sous-modules épinglés. [Licences et crédits de Felucca](https://github.com/hugelton/Felucca/blob/d187f2fb33564db862219f3c155e629bd8ffd5f2/LICENSING.md)

## Version pour le configurateur

Pour construire l’image utilisée par le configurateur, ajouter `-D FELUCCA_WEB_PANEL=ON` dans un autre dossier de build. Depuis la racine du dépôt, exécuter `python firmware/fm1-probe/native/package_panel.py /chemin/build-felucca-web/modulox_sine_32m16m.bin editor/dist`. Le script installe le binaire et son manifeste dans le catalogue Felucca du 32/16.

Le configurateur utilise Web Serial pour envoyer les gestes et lire le miroir LCD, et Web MIDI pour les contrôleurs externes. Le Modulox confirme son premier démarrage après la connexion du navigateur, une fois l’écran et l’audio démarrés. Avant cette confirmation, le retour à Brain est automatique au bout de 120 s. [Utiliser la façade dans le configurateur](../../../editor/README.md#felucca-sur-modulox)

La version `1.7.0-felucca.4` compile le noyau SAW/LP en RAM d’instructions et active le partage des voix ANALOG testé par `dual_early`. Le diagnostic `FLINFO` fournit le nombre de sous-blocs parallélisés (`parallelBlocks`) et le nombre de blocs hors délai (`renderLate`). Le noyau et la répartition s’activent selon les conditions décrites ci-dessous.

L’image jouable a été installée et confirmée par le protocole USB du configurateur sur le Brain 32/16. Avec huit notes USB tenues sur SOFT PAD, elle a traité 14 148 sous-blocs parallèles pendant la lecture de 28 captures du miroir LCD. Les compteurs de retard, d’erreur d’écriture et de rupture I2S sont restés à zéro.

## Lire les mesures

- `wall_us` inclut l’attente du DMA I2S. `render_us` additionne la durée des appels audio de Felucca. `render_max_us` est le temps maximal d’un appel.
- Un bloc de 128 trames dispose de 2 902 µs à 44,1 kHz. `late` signale un calcul prenant plus, en incluant l’attente du verrou. `underruns` compte les débordements de la file de descripteurs libres de l’I2S. `writes_failed` compte les écritures échouées ou incomplètes.
- `voices` indique le nombre maximal de voix simultanées effectivement actives. `shed` compte les voix que Felucca a retirées en réponse à une surcharge. Les compteurs décrivent l’essai sur le boîtier.
- Pour refaire la comparaison en mode interprété, compiler `compact/build.sh` avec `FM1_PROBE_MHZ=40 FM1_PROBE_SCENARIO=midi8 FM1_STACK_COUNTER=1` et le paquet officiel 1.8.3, puis lier le projet IDF dans un dossier distinct avec `FM1_PROBE_ARCHIVE` et `FM1_PROBE_SECONDS=650`. Lancer `run_ota.py` avec l’image interprétée et le paquet 1.8.3. Les événements et limites de phase du passage d’usine sont les mêmes.

## Comparer deux boîtiers physiques

`compare_polyphony.py` rejoue le même test sur le FM‑1 (paquet officiel Felucca 1.8.3) et le Brain 32/16 (Felucca.3, port natif de la même révision DSP). La piste 1 joue **ANALOG / SOFT PAD / POLY**. Le script charge le preset d’usine par Program Change et fixe les valeurs MIDI de chorus à 60, delay à 20, réverbération à 70, niveau de piste à 86, panoramique au centre et release à 38. Huit notes de référence sont d’abord jouées seules. Viennent ensuite trois passages de 1 à 8 notes tenues pendant six secondes à chaque palier, à la vélocité 90.

1. Sur chaque boîtier, partir d’un projet de test vierge et garder la piste 1 sélectionnée sur **ANALOG**. Utiliser les paramètres globaux d’usine à 120 BPM (chorus rate 40, depth 60, delay 1/8, feedback 60, color 70, mix 90, réverbération HALL, size 90, damp 60, valeurs internes Felucca). Garder le transport arrêté, le routage MIDI `CH1–4`, les réglages d’arpégiateur et de slicer désactivés et les CC en assignation d’usine. Laisser l’écran sur HOME et fermer la façade web au moment de lancer le script, pour libérer le port série du S3.
2. Sur FM‑1, activer la console USB dans les menus Felucca et utiliser `2ND CORE OFF` pour le passage de référence, puis redémarrer. Noter le bootloader du FM‑1 dans le relevé. Un essai supplémentaire avec le second cœur actif s’effectue dans un autre dossier en réglant `2ND CORE ON`, en redémarrant et en ajoutant `--fm1-core2`.
3. Relier successivement chaque jack casque à la **même entrée ligne stéréo** du PC, avec le même câble. Couper l’écoute directe sur les enceintes. Garder les réglages de l’entrée ligne fixes et régler le niveau casque de chaque appareil pour avoir de la marge à huit notes. Au besoin faire un passage court avec `--repeats 1` pour vérifier la capture. L’USB du FM‑1 reçoit les notes MIDI et expose sa console. Celui du S3 reçoit les mêmes octets MIDI via le protocole série Felucca déjà utilisé par le configurateur.

Depuis `firmware/fm1-probe/native`, en remplaçant les exemples de ports, de nom MIDI et d’index audio par les valeurs de `--devices` :

```powershell
python -m pip install numpy sounddevice pyserial mido python-rtmidi
python compare_polyphony.py --devices
python compare_polyphony.py fm1 --serial COM71 --midi-out 'Felucca 0' --audio-input 30 --output fm1-pass1
python compare_polyphony.py s3 --serial COM58 --audio-input 30 --output s3-pass1
```

Chaque dossier contient `audio.wav` (jack stéréo à 48 kHz), `trace.json` (horodatages, compteurs bruts et identité de la carte) et `paliers.csv` (notes repérées, écrêtage, creux d’énergie, transitoires suspects et compteurs par palier). Un palier est retenu quand toutes les notes demandées restent présentes, que les compteurs restent stables et que l’écoute du WAV confirme l’absence de craquements. L’analyse automatique examine le sustain après l’attaque et permet de localiser les paliers dans le WAV pour vérifier aussi les transitions. Les compteurs du FM‑1 signalent les blocs audio en retard et les voix retirées. Ceux du S3 dans le firmware déjà publié signalent les ruptures et erreurs I2S. Une référence seule absente ou une erreur de capture invalide le passage.

Felucca 1.8.3 plafonne à huit voix partagées. Si les deux boîtiers atteignent huit voix propres, le test donne un plafond de cette version sur ce patch. Pour mesurer la marge de calcul au-delà, il faudra utiliser une charge plus lourde à huit voix ou compiler deux variantes avec le même plafond relevé.

Le développeur a [relevé 17 % de charge à huit voix sur le FM‑1 avec ANALOG / SAW LEAD](https://github.com/hugelton/Felucca/blob/d187f2fb33564db862219f3c155e629bd8ffd5f2/firmware/src/eng_adpcm.c#L16-L24), lors d’un essai Felucca 1.7.0 sur un seul cœur DSP. Les [mesures historiques du Modulox S3](../mesures/felucca-native-s3.csv) donnent huit voix avec le patch de démarrage forcé en POLY, environ 40 % du cœur audio et zéro rupture I2S sur l’accord de deux secondes. Les versions, les réglages et la méthode de chronométrage diffèrent. Comparer les nouvelles captures côte à côte pour évaluer ce patch.

### Mesurer le temps de rendu sur le S3

Ajouter `-D FELUCCA_POLYPHONY_BENCH=ON` à la commande de compilation native, dans un dossier de build distinct, puis lancer `run_ota.py --native-felucca` depuis Brain avec l’image compilée. Le banc coupe le haut-parleur, laisse le jack actif et lance les trois balayages SOFT PAD. Il joue ensuite trois accords SAW LEAD en POLY, avec les envois d’effets du preset d’usine. Chaque accord dure douze secondes et les dix dernières servent à mesurer la charge en régime établi. Le firmware revient automatiquement sur Brain.

`held_min` donne le minimum de voix maintenues dans la fenêtre. `steady_render_us` divisé par la durée de `steady_frames` donne la charge moyenne du rendu sur le cœur audio. `meter_cpu_pct` est la lecture de fin de palier du même indicateur Felucca (`song.cpu_q8`) qu’affiche la console du FM‑1. Le chronométrage du pire bloc, les ruptures I2S, les écritures échouées, les voix retirées et les crêtes PCM restent dans le journal série.

Sur le Brain 32/16 à 240 MHz, les trois passages ont tenu les huit voix sur chaque patch. Les 27 paliers n’ont enregistré ni bloc en retard, ni rupture I2S, ni voix retirée, ni écrêtage PCM. L’entrée ligne du PC n’a reçu que le bruit de fond pendant l’essai. La validation porte sur le flux numérique avant le codec. Le binaire Felucca.3 a été réinstallé après l’essai et son identité ainsi que le niveau de jack initial ont été vérifiés. [Relevé de tous les paliers](../mesures/felucca-polyphonie-s3.csv)

| Patch à huit voix | Rendu moyen en régime établi | Indicateur Felucca | Pire bloc sur les trois passages |
|---|---:|---:|---:|
| SOFT PAD | 36,95 % | 36 % | 1 491 µs |
| SAW LEAD | 38,25 % | 37 % | 1 540 µs |

À huit voix sur SAW LEAD, l’indicateur Felucca donne 37 % sur ce S3 et 17 % dans le relevé publié sur le FM‑1. L’essai FM‑1 utilisait Felucca 1.7.0. Son accord exact et ses réglages d’effets ne sont pas détaillés dans le relevé. Le bloc audio disposait de 2 902 µs sur le S3, soit au moins 1 362 µs de marge sur le rendu de SAW LEAD lors de ces trois accords.

### Profiler les étapes du DSP sur le S3

Avec le banc de polyphonie, ajouter `-D FELUCCA_AUDIO_EXPERIMENT=profile` pour chronométrer un accord SOFT PAD et deux accords SAW LEAD. Le compteur de cycles Xtensa mesure le rendu des voix, les autres opérations des pistes, les bus d’effets et la réverbération incluse dans ces bus. `steady_render_us` couvre le rendu du bloc entier. Les empreintes CRC32 des trames PCM sont calculées après le rendu et comparées à chaque phase, y compris les fins de notes.

Les variantes `o3`, `iram` et `saw` utilisent la même séquence et les mêmes compteurs. `o3` compile le moteur en `-O3`. `iram` place aussi les routines chaudes du moteur ANALOG, du mixage et de la réverbération HALL en RAM d’instructions. `saw` spécialise en plus les boucles ANALOG qui jouent une dent de scie sans bruit ou sans drive, en sélectionnant la boucle avant de parcourir les échantillons. Ces réglages s’activent via l’option du banc.

| Variante | Charge moyenne SOFT PAD | Charge moyenne SAW LEAD | Pire bloc SAW LEAD | Minimum de RAM interne libre |
|---|---:|---:|---:|---:|
| Référence `-O2` | 36,96 % | 38,26 % | 1 503 µs | 103,7 Kio |
| `-O3` | 35,61 % | 37,46 % | 1 659 µs | 103,7 Kio |
| `-O3` + IRAM | 34,42 % | 36,00 % | 1 246 µs | 78,7 Kio |
| `-O3` + IRAM + spécialisation SAW | 35,89 % | 38,09 % | 1 309 µs | 81,2 Kio |

Sur SAW LEAD, la référence consacre 23,26 points de charge aux voix, 3,60 aux autres opérations des pistes, 6,57 aux effets (dont 4,56 à HALL) et 4,84 au reste du rendu. Les quatre variantes ont tenu huit voix sans rupture I2S et avec des empreintes PCM identiques sur les huit phases. Le meilleur gain est de 2,26 points de charge et utilise 25 Kio de RAM interne supplémentaire. La spécialisation SAW seule dans cette version augmente le temps des voix par rapport à la variante IRAM. [Mesures DSP par phase](../mesures/felucca-profil-dsp-s3.csv)

### Noyau SAW/LP et répartition de quatre voix par cœur

`kernel` ajoute à `iram` un noyau pour la dent de scie ANALOG avec son filtre passe-bas et sans bruit. Le noyau calcule la correction anti-repliement aux seuls échantillons proches d’un rebouclage de phase, avance la rampe de gain par additions et applique les bornes du filtre avec les instructions min/max de l’Xtensa. Il conserve les coefficients et les arrondis entiers d’origine. Les autres formes d’onde, le bruit et les plages de phase hors du domaine du noyau suivent le chemin d’origine.

`dual_ref` ajoute le partage des voix à `iram`. `dual` combine ce partage avec `kernel`. Le cœur audio prépare les enveloppes et la modulation dans l’ordre d’origine. À huit voix ANALOG, chaque cœur calcule quatre voix dans un tampon séparé avant la somme entière. Les effets et la sortie I2S restent sur le cœur audio. Le partage s’applique aux blocs ANALOG sans SPREAD ni transition de moteur. `dual_early` peut envoyer les quatre premières voix pendant la préparation des quatre suivantes, lorsque les huit notes sont maintenues.

Le CSV distingue le temps écoulé jusqu’au rendu complet d’un bloc et le temps de calcul des voix sur le cœur 0. `parallel_blocks` indique combien de sous-blocs de 32 échantillons ont été distribués. `core0_voice_blocks` doit valoir quatre fois ce nombre sur les accords à huit voix. Les empreintes PCM couvrent aussi les attaques, le relâchement et les queues d’effets. [Relevé du noyau et de la répartition sur deux cœurs](../mesures/felucca-saw-dual-s3.csv)

| Variante sur SAW LEAD, huit voix | Temps de rendu moyen / budget du bloc | Pire bloc sur deux passages | Calcul des voix sur le cœur 0 |
|---|---:|---:|---:|
| `iram`, DSP d’origine sur un cœur | 36,00 % | 1 246 µs | 0 % |
| `kernel`, noyau optimisé sur un cœur | 31,38 % | 1 125 µs | 0 % |
| `dual_ref`, DSP d’origine sur deux cœurs | 28,07 % | 1 007 µs | 11,24 % |
| `dual`, noyau optimisé sur deux cœurs | 25,77 % | 952 µs | 8,81 % |
| `dual_early`, départ anticipé des quatre voix du cœur 0 | 25,67 % | 930 µs | 8,82 % |

Chaque variante tient huit voix, sans retard de bloc, rupture I2S, voix coupée ni écrêtage PCM. Les cinq images produisent les mêmes empreintes PCM pour les huit phases, y compris SOFT PAD. Avec `dual_early`, le cœur 0 traite quatre voix pour chacun des 27 564 sous-blocs analysés sur les deux accords SAW LEAD. Le chronométrage du bloc complet inclut l’attente entre cœurs. Il s’agit du budget temps réel, dont l’échéance est à 2 902 µs. Les 17 % publiés sur le FM‑1 restent une référence externe sur un autre build. L’essai a utilisé des images OTA temporaires et le binaire du configurateur a été rétabli.

### Répartition des effets entre les deux cœurs

Les options du banc `fx_split`, `fx_pipe` et `fx_pipe_delay` reprennent le partage 4 + 4 de `dual_early`. Elles conservent les entrées, les états, les coefficients et les arrondis des effets, puis additionnent les sorties avant le mixage stéréo. Les transitions de réverbération et les modèles autres que HALL suivent le traitement série habituel.

- `fx_split` envoie HALL au cœur 0 avec un second réveil après les voix. Le cœur audio calcule le chorus et le delay en parallèle.
- `fx_pipe` confie HALL au même travailleur, qui reste disponible après ses quatre voix. Un autre partage de voix éventuel libère le travailleur avant de lui envoyer la prochaine tâche.
- `fx_pipe_delay` réutilise également le travailleur, qui calcule le chorus et le delay. Le cœur audio garde HALL. Les deux sorties sont réunies lorsque les calculs sont terminés.

`Felucca effects` relève les sous-blocs d’effets distribués, les cycles passés à calculer sur le cœur 0 et son attente entre les voix et les effets. Ces mesures renseignent le temps de rendu et l’utilisation du second cœur. Les options s’appliquent aux images du banc.

| Variante sur SAW LEAD à huit voix | Temps de rendu / budget audio | Dont bus d’effets | Pire bloc |
|---|---:|---:|---:|
| `dual_early`, effets en série | 25,67 % | 6,55 % | 922 µs |
| `fx_split`, HALL avec un second réveil | 26,42 % | 7,26 % | 937 µs |
| `fx_pipe`, HALL sur le travailleur déjà réveillé | 24,00 % | 6,14 % | 907 µs |
| `fx_pipe_delay`, chorus et delay sur le travailleur déjà réveillé | 22,74 % | 4,89 % | 853 µs |

La meilleure variante distribue 27 564 sous-blocs d’effets sur les deux accords SAW LEAD. Le cœur 0 consacre 2,13 % de son temps au chorus et au delay, et 2,72 % à attendre les entrées d’effets après les voix. Le gain de 2,93 points correspond au temps écoulé jusqu’à la fin du bloc. Les quatre variantes donnent les mêmes empreintes PCM sur les huit phases, dont SOFT PAD. Les huit voix ont été maintenues sans retard de rendu, erreur d’écriture, rupture I2S, voix coupée ni écrêtage. [Mesures du partage des effets](../mesures/felucca-effets-dual-s3.csv)

### Variante `opt` : 17,08 %

La variante `opt` part de `fx_pipe_delay` et garde les mêmes empreintes PCM (`88b70584`, `5d3bcfc3`, `6a5500e5`). Elle se compile avec `-D FELUCCA_AUDIO_EXPERIMENT=opt` ; `FELUCCA_OPT` est un masque qui active chaque étape séparément.

| Étape cumulée sur SAW LEAD à huit voix | Temps de rendu / budget audio | Pire bloc |
|---|---:|---:|
| `fx_pipe_delay` remesuré | 22,75 % | 853 µs |
| Noyau SAW en passes séparées, fins de lignes HALL sur le travailleur | 20,43 % | 785 µs |
| Travailleur éveillé pendant le demi-tampon, voix prises à la demande, master du bloc précédent sur le travailleur | 17,72 % | 711 µs |
| Code et tables de chaque bloc en RAM interne | 17,40 % | 654 µs |
| Sans les compteurs fins, master par pas de quatre échantillons, ordre de priorité du travailleur | 17,08 % | 619 µs |

Les trois premières lignes de `opt` sont mesurées avec les compteurs fins (`FELUCCA_OPT & 512`), qui coûtent environ 0,25 point. La dernière ligne est `FELUCCA_OPT=3519`. Les huit voix sont maintenues sans retard, rupture I2S, voix coupée ni écrêtage. Le travailleur occupe le cœur 0 en attente active pendant le rendu de chaque demi-tampon, soit environ 17 % du temps. Le placement en RAM interne fait passer le minimum de RAM interne libre de 66,6 à 46,5 Kio. Le master n’est confié au travailleur que si le métronome est muet et `USB LEVEL FIXED` éteint ; sinon il reste sur le cœur audio. [Journal de la mesure finale](../mesures/felucca-opt-s3.log)

## Résultats sur le Modulox 32/16

Felucca 1.8.3 a joué en stéréo pendant 30 s sur le Brain à 240 MHz. Le pilote a terminé 452 transferts de l’image 240 × 240 vers la dalle. Le haut-parleur a été mesuré au micro UMIK‑1. Le niveau RMS sur la phase polyphonique était de −32,4 dBFS au micro, contre −102,0 dBFS pendant l’attente silencieuse. Le logiciel a retrouvé le build Brain `828f50a9ed5d9fdb1da6a814189c37c659906ac69a0f4da3a177fbdd7a719a25` dans `ota_0` après l’essai. L’image mesure 912 864 octets. Le minimum de RAM interne libre était d’environ 104 Kio et celui de PSRAM libre de 14,67 Mio. [Mesures natives par phase](../mesures/felucca-native-s3.csv)

| Phase native | Voix actives au pic | Durée jouée | Temps cumulé dans le rendu | Pire bloc de 128 trames |
|---|---:|---:|---:|---:|
| Une note MIDI | 1 | 1,001 s | 180 ms | 818 µs |
| Huit Note On, preset d’usine | 1 | 2,000 s | 362 ms | 889 µs |
| Même accord, mode polyphonique | 8 | 2,000 s | 791 ms | 1 549 µs |
| Séquence de démonstration | 8 | 5,500 s | 2 321 ms | 2 588 µs |

Pendant l’accord polyphonique, le rendu a occupé environ 40 % du cœur audio. Le pire bloc a conservé 1 353 µs sur un budget de 2 902 µs. Le banc a compté zéro dépassement de délai, zéro débordement de la file I2S, zéro écriture en erreur et zéro voix retirée sur les 30 s. Le niveau acoustique vient du haut-parleur. Les compteurs stéréo sont mesurés dans le flux I2S. Le jack audio et l’entrée MIDI TRS restent à tester avec des câbles et des appareils externes.

### Comparaison avec le paquet officiel Felucca 1.8.3

Les deux essais ont utilisé le même Modulox avec son ESP32‑S3 à 240 MHz. L’horloge du processeur FM‑1 émulé était de 40 MHz. Les deux scénarios envoient les mêmes notes MIDI sur le preset d’usine. L’accord à huit voix actives figure séparément dans le tableau natif, avec la première piste réglée en polyphonie.

| Phase du scénario d’usine | Interpréteur sur le S3 | Portage natif avec sortie I2S | Rendu cumulé en natif |
|---|---:|---:|---:|
| Note de 1 s | 76,63 s | 1,001 s | 180 ms |
| Huit Note On sur 2 s | 150,21 s | 2,000 s | 362 ms |

Le rapport des durées observées pendant les huit Note On est de 75,1. Le temps natif inclut la cadence de lecture du codec. Le temps émulé comprend le calcul des échantillons et de l’écran virtuel. Les adaptations d’horloge, de DAC et de niveau rendent les échantillons natifs et émulés différents. Sur le S3 et le PC, le même interpréteur et le même paquet produisent des cycles, empreintes LCD et PCM et compteurs de demi-tampons identiques aux six points. À la fin du second essai, le lanceur a de nouveau retrouvé le build Brain d’origine. [Relevé comparatif et empreintes](../mesures/felucca-183-comparaison-s3.csv)
