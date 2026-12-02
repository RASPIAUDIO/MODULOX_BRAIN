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

## Lire les mesures

- `wall_us` inclut l’attente du DMA I2S. `render_us` additionne la durée des appels audio de Felucca. `render_max_us` est le temps maximal d’un appel.
- Un bloc de 128 trames dispose de 2 902 µs à 44,1 kHz. `late` signale un calcul prenant plus, en incluant l’attente du verrou. `underruns` compte les débordements de la file de descripteurs libres de l’I2S. `writes_failed` compte les écritures échouées ou incomplètes.
- `voices` indique le nombre maximal de voix simultanées effectivement actives. `shed` compte les voix que Felucca a retirées en réponse à une surcharge. Les compteurs décrivent l’essai sur le boîtier.
- Pour refaire la comparaison en mode interprété, compiler `compact/build.sh` avec `FM1_PROBE_MHZ=40 FM1_PROBE_SCENARIO=midi8 FM1_STACK_COUNTER=1` et le paquet officiel 1.8.3, puis lier le projet IDF dans un dossier distinct avec `FM1_PROBE_ARCHIVE` et `FM1_PROBE_SECONDS=650`. Lancer `run_ota.py` avec l’image interprétée et le paquet 1.8.3. Les événements et limites de phase du passage d’usine sont les mêmes.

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
