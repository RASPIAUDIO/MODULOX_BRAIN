# FM‑1 sur Modulox · bilan sur ESP32‑S3

L’objectif est d’importer un fichier `.fwsc` FM‑1 d’origine, de le lancer sur le Modulox et de jouer sur le boîtier après l’import. Le firmware FM‑1 contient du code Pi32v2. Le Brain actuel utilise un ESP32‑S3 Xtensa. L’émulateur doit donc exécuter les instructions Pi32v2 et reproduire les périphériques attendus par le firmware, dont le DAC, l’écran et les entrées MIDI. Le code de référence est [fm1-emu à la révision épinglée](https://github.com/joakimeriksson/fm1-emu/tree/364138f70a030d95d2003dbf16f5d191ffaffe01).

## Où la vitesse bloque

La cible est le même ESP32‑S3 que dans le Modulox du banc. Felucca 1.8.4 produit la note et l’accord attendus directement sur la carte. À 60 MHz invités, trois touches en façade demandent environ 113 secondes réelles par seconde d’accord. À 40 MHz invités, l’accord MIDI de huit notes de Claude a pris **161,13 s pour 2 s de son**, soit 80,6 fois le temps disponible. Les six phases concordent avec la référence ordinateur à 40 MHz, dont les 88 192 trames stéréo, l’empreinte PCM `05a46ede` et un demi-tampon signalé pendant l’accord. Le Modulox est revenu sur son build Brain d’origine. Ce chronométrage inclut les calculs sur le S3 et la présentation aux points de contrôle. [Mesures sur le boîtier](mesures/s3-felucca.csv)

### Autre voie pour jouer Felucca sur le S3

Le portage Felucca pour Modulox a depuis joué en temps réel sur le Brain 32/16. En mode polyphonique, l’accord de huit voix a demandé 791 ms cumulées de synthèse pour deux secondes de son et n’a signalé aucune rupture I2S. [Portage natif et mesures](native/README.md)

Felucca dispose déjà d’un portage de recherche sur M5Stack CoreS3, fondé sur une version qui s’identifie comme 1.8.3. Il compile le synthétiseur en natif, avec l’interface sur le cœur 0 et le rendu audio à 44,1 kHz sur le cœur 1. L’auteur décrit un motif de démonstration joué sur le haut-parleur et une sortie USB audio. Sa démo propose volume et lecture, et laisse à intégrer le clavier, les encodeurs, le MIDI et les sauvegardes. Pour un premier instrument Modulox autonome, reprendre ce port et adapter son fichier matériel à l’I2S, au codec et à l’écran Brain est la piste la plus directement étayée. La polyphonie maximale, les effets et la marge de calcul restent à mesurer sur le Modulox. [Port CoreS3 épinglé](https://github.com/hugelton/Felucca/tree/d187f2fb33564db862219f3c155e629bd8ffd5f2/platforms/m5stack)

Cette voie fournit une image Modulox par instrument porté. L’import arbitraire d’un binaire FM‑1 d’origine reste le domaine de l’émulateur. Felucca 1.8.4 publie ses moteurs et sépare la couche matérielle. Pour le V15, le projet FM1 Open de M‑VAVE livre le moteur de l’appareil sous forme de bibliothèque binaire. Les sources visibles de son application et de sa version web ne suffisent pas à établir qu’un port fidèle du firmware d’usine est disponible. [Sources de Felucca 1.8.4](https://github.com/hugelton/Felucca/tree/v1.8.4) · [SDK de M‑VAVE](https://github.com/m-vave/fm1_open#readme)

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

### Accord sur le même S3 à 60 MHz invités

L’ESP32‑S3 est resté à 240 MHz. Seule l’horloge du processeur FM‑1 émulé a été abaissée. La note et l’accord ont été comparés à une référence PC calculée à cette même horloge. Les empreintes changent avec la fréquence invitée.

| Mesure sur Felucca 1.8.4 | Interpréteur | Avec accélération de la boucle de démarrage |
|---|---:|---:|
| Atteindre 600 ms invitées | 48,25 s | 4,69 s |
| Atteindre l’appui C4 à 1,75 s | 139,20 s | 96,86 s |
| Calculer les 550 ms de note | 61,41 s | 61,65 s |
| Calculer les 1,2 s d’accord C4–E4–G4 | 135,23 s | 135,76 s |
| Atteindre la fin du scénario à 4,5 s | 441,38 s | 401,06 s |

L’accord a produit 52 864 trames stéréo, avec 52 781 trames différentes à gauche et à droite. Les empreintes PCM `23c6725d` et LCD `62402a5b` concordent sur ordinateur et sur le S3. Un gain de démarrage d’environ 43 s conserve donc presque entièrement le coût de la synthèse.

Pour reproduire la variante accélérée, utiliser `FM1_PROBE_MHZ=60 FM1_STACK_COUNTER=1` avec `compact/build.sh`, puis le budget OTA de 900 s. La variante reconnaît trois instructions décodées qui incrémentent un compteur en RAM, le relisent via le pointeur de pile et bouclent jusqu’à une limite. Elle regroupe seulement les tours complets qui précèdent le prochain événement. Les accès aux périphériques, aux mots de code et les cas de débordement passent par le chemin habituel. Les neuf points de chaque essai sur carte concordent avec la référence PC et les deux retours au Brain d’origine ont été vérifiés. Sur ordinateur, les deux variantes ont également concordé aux 54 points de contrôle de Felucca 1.8.3, 1.8.4 et du V15, à 60 et 240 MHz.

### Débit à viser sur le même chipset

Avec `FM1_PROFILE=1 FM1_PROBE_MHZ=60`, la référence sur ordinateur compte les micro-opérations interprétées et les tentatives d’exécution en pas simple. La ligne `FM1 dispatch` précédant `guest_ms=3900` correspond à l’accord. Le compteur inclut les pas spéculatifs des sondes de boucle et regroupe les adresses par régions de 256 octets. Il mesure une fréquence de passage dans le code invité, distincte du temps hôte passé à chaque adresse.

Cet accord a mobilisé 70 890 182 passages en 1,2 seconde invitée, répartis sur 278 régions. À 240 MHz invités, le même scénario en a mobilisé 282 264 119. À 60 MHz invités, un seul cœur hôte à 240 MHz dispose donc d’environ **4,06 cycles par passage**, avant les périphériques et l’audio. La région la plus fréquentée, à `0x02012400`, représente 6,05 % des passages à cette fréquence. Les dix premières en représentent 40,43 %.

Pour un moteur de traduction native, le dernier essai a aussi mesuré la mémoire que l’allocateur ESP-IDF annonce comme exécutable. Lors de chaque dessin de l’écran, le plus grand bloc libre `MALLOC_CAP_EXEC | MALLOC_CAP_32BIT` mesurait **0 octet**, alors que le minimum de PSRAM libre sur l’essai était de 4,75 Mio. Ce résultat porte sur le profil de mémoire et l’image testés. Un prototype sur ce chipset peut partir de blocs Xtensa compilés dans l’image du banc et mesurer leur débit avant de concevoir le chargement d’un cache de traduction par firmware.

Le critère pour juger un moteur Xtensa est de calculer en moins de 1,2 s les 52 864 trames de cet accord, avec les états LCD et PCM de la référence à 60 MHz. Une fois cette étape passée, le test matériel doit encore maintenir le débit I2S sans rupture et mesurer la latence MIDI. Le banc actuel vérifie les échantillons en mémoire.

### Blocs Xtensa précompilés sur le Modulox 32/16

Felucca 1.8.4 a exécuté directement sur le S3 douze blocs de code invité spécialisés en instructions Xtensa. L'accord C4–E4–G4 de 1,2 s a pris **135,15 s** avec ces blocs, contre **135,76 s** avec la seule accélération de la boucle de démarrage. Les blocs ont traité 12 026 903 instructions pendant l'accord. Les neuf points du scénario concordent avec la référence ordinateur à 60 MHz invités, y compris les 52 864 trames de l'accord et leur empreinte `23c6725d`. Brain a redémarré dans sa partition d'origine. Une mesure par variante donne un écart inférieur à 0,5 %, insuffisant pour conclure à un gain reproductible.

Le banc classe les blocs de flash invitée selon leur fréquence de passage et leur longueur pendant cet accord. Il compile une sélection dans l'application de mesure. Le boîtier charge ensuite le paquet FM‑1 d'origine et compare les instructions décodées, leurs opérandes et leurs attributs avant de choisir le chemin spécialisé. Les autres blocs passent dans l'interpréteur. Les interruptions et les accès mémoire continuent de passer par le bus émulé. Ce prototype mesure la spécialisation de blocs connus. Un traducteur capable de produire du Xtensa à l'import d'un nouveau paquet reste à développer.

Dans `compact/build.sh`, ajouter `FM1_PROBE_MHZ=60 FM1_STACK_COUNTER=1 FM1_NATIVE_BLOCKS=32` aux paramètres de compilation habituels. Le banc vérifie d'abord neuf points sur ordinateur avec et sans spécialisation, puis construit l'archive pour le S3. La première variante à douze blocs dupliquait le code pour les deux bus invités et occupait 1 557 120 octets. La version publiée partage le code des blocs entre les deux bus. Son image à 32 blocs occupe 1 564 624 octets dans la partition OTA de 1 572 864 octets. [Construction et essai OTA](README.md)

Sur le même S3, ces 32 blocs ont traité 16 550 014 instructions de l'accord. L'intervalle a pris **139,85 s**, contre 135,76 s avec la seule accélération du démarrage. Les neuf points concordent avec la référence ordinateur. Le scénario de 4,5 s s'est terminé en 414,77 s, puis le boîtier est revenu au même Brain. Sur ordinateur, les registres et l'état de la machine ont aussi concordé aux 209 787 arrêts d'un essai à budgets d'exécution variables. Felucca 1.8.3 et le V15 ont chacun conservé leurs neuf points avec ces blocs spécialisés sur Felucca 1.8.4.

### Comparaison avec les recherches de Claude

Le banc de Claude au commit `709ac59` a été recompilé sur PC avec la révision épinglée de `fm1-emu` et rejoué pour Felucca 1.8.4 et le V15. L'accord MIDI de huit notes dure deux secondes après le démarrage. La corrélation mesure le canal gauche entre 4,8 et 6,5 s, après alignement temporel sur le rendu à 240 MHz. Le banc du dépôt mesure aussi les demi-tampons que le firmware invité semble avoir manqué de remplir pendant l'accord entier. Les deux valeurs décrivent des propriétés différentes du son. [Note et banc de Claude](https://github.com/RASPIAUDIO/MODULOX_BRAIN/blob/709ac59d48d2651464719a50bd309e1dc7543445/firmware/fm1-probe/claude/NOTES.md) · [Mesures par fréquence et par firmware](mesures/horloges-midi8.csv)

| Firmware | Horloge invitée | Corrélation avec 240 MHz | Demi-tampons signalés pendant l'accord |
|---|---:|---:|---:|
| Felucca 1.8.4 | 60 MHz | 0,9735 | 0 |
| Felucca 1.8.4 | 45 MHz | 0,9765 | 0 |
| Felucca 1.8.4 | 40 MHz | 0,9736 | 1 |
| Felucca 1.8.4 | 35 MHz | 0,0141 | 342 |
| V15 | 120 MHz | 1,0000 | 0 |
| V15 | 60 MHz | 0,8816 | 7 |
| V15 | 40 MHz | 0,0494 | 13 |

**Felucca.** Sur ce passage, le compteur indique zéro à 41, 42, 43, 44 et 45 MHz, un à 39 et 40 MHz, et 77 à 38 MHz. À 240 MHz, 18,5 % des observations de Claude sur le cœur invité 0 tombaient dans une interruption. À 40 MHz, cette proportion monte à 94,9 % et le nombre de révisions du LCD pendant l'accord descend de 68 959 à 8 237. Ce sont des observations de l'état du processeur invité. Pour accélérer encore la synthèse, le prochain essai devrait mesurer le temps hôte dans une boucle audio complète, puis en regrouper les accès RAM et les opérations arithmétiques jusqu'au prochain événement observable. Par exemple, le profil PC de l'accord à 40 MHz compte 147 831 visites à `0x02008602`, un bloc avec lectures 16 bits, soustraction et multiplication. Le débit réel de cette piste reste à mesurer.

**V15.** Sur PC, les 88 256 trames stéréo de l'accord sont identiques octet par octet à 104, 120 et 240 MHz avec le pilote du dépôt, qui avance par tranches de 4 096. À 102 et 110 MHz, le compteur reste à zéro, mais les échantillons diffèrent. Sur Pi 5, trois essais à 104 MHz donnent 1,961 à 1,973 s de calcul pour deux secondes de son. À 120 MHz, trois essais donnent 1,995 à 2,007 s. La marge à 104 MHz est de 27 à 39 ms sur ce seul passage, avant le transfert audio et l'écran. Elle reste à tester sur le pont sous charge.

**Méthode.** Les compteurs et empreintes `pc_*` du CSV viennent de `--polyphony <MHz>`. Les colonnes `claude_*` reprennent son pilote à pas de 4 099 et son analyse `cmp.py`. La comparaison octet par octet utilise le même pilote ramené à 4 096 et la phase entière, délimitée par le nombre de trames de chaque phase. Aux fréquences qui saturent le V15, changer la taille du pas peut changer le PCM. Le compteur de demi-tampons est l'heuristique de l'émulateur. La mesure physique du débit de la sortie I2S relève du pont. [Définition du compteur](https://github.com/joakimeriksson/fm1-emu/blob/364138f70a030d95d2003dbf16f5d191ffaffe01/crates/fm1-soc/src/refill.rs)

**PSRAM.** ESP-IDF 5.4.1 documente le chargement de sections exécutables de l'application en PSRAM au démarrage. Le banc a mesuré zéro octet libre dans l'allocateur exécutable avec sa configuration actuelle. Un cache capable de recevoir de nouvelles traductions après l'import d'un paquet reste une piste distincte à qualifier si le moteur atteint le débit voulu. [Documentation Espressif pour l'ESP32-S3](https://docs.espressif.com/projects/esp-idf/en/v5.4.1/esp32s3/api-guides/external-ram.html)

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

Le banc accepte aussi une horloge FM‑1 de 30 à 240 MHz, par exemple `--polyphony 120`. Le champ `starved_halves` compte, pour chaque phase, les demi-tampons que le firmware invité semble avoir manqué de remplir. Le temps hôte et les ruptures du flux physique se mesurent séparément.

Sur le Pi 5, le V15 a pris 2,385 s à 240 MHz et 1,994 s à 120 MHz pour deux secondes d’accord, avec le même PCM et zéro demi-tampon manqué. À 100 MHz, il a pris 1,937 s avec un demi-tampon manqué et un PCM différent. Felucca à 60 MHz a pris 0,480 s avec zéro demi-tampon manqué pendant l’accord et un PCM différent de celui à 240 MHz. À horloge identique, les 84 points mesurés sur PC et Pi concordent pour les cycles, le LCD, les trames, les crêtes, le PCM et les demi-tampons.
