# Modulox Sine

Prototype ESP-IDF pour le Modulox Brain (ESP32-S3 et WM8960). La sortie casque
joue à 44,1 kHz avec 1 à 8 voix. Les anciens patches s’ouvrent à une voix.
L’oscillateur interpole ses tables d’ondes en SRAM interne. La vélocité
détermine le niveau de chaque note.

La tâche audio et le pilote I²S tournent sur le cœur 1. La pile et la lecture
MIDI USB et MIDI physique, les commandes et l’affichage tournent sur le cœur 0.
Le MIDI transmet les notes par une file bornée. L'audio lit les paramètres modifiés à chaque bloc actif.

## Compiler dans VS Code

Ouvrir le dossier `firmware` comme dossier de travail, puis appuyer sur
`Ctrl+Maj+B` pour compiler. Les mises à jour normales passent ensuite par
l’éditeur USB ; la tâche ne flashe plus automatiquement le bootloader, les
presets d’usine ou les métadonnées de démarrage.
La tâche utilise ESP-IDF 5.4.1 et son environnement Python 3.11.
Le script prend aussi en charge les variables `IDF_PATH` et
`IDF_PYTHON_ENV_PATH` si elles sont déjà définies. Le premier build télécharge
les dépendances TinyUSB.

En PowerShell, depuis ce dossier, les mêmes commandes sont disponibles.

```powershell
powershell -ExecutionPolicy Bypass -File .\idf.ps1 build
python .\tools\release.py
```

Le fonctionnement A/B, la migration initiale, la fabrication et la procédure
de récupération sont décrits dans [UPDATES.md](UPDATES.md). La commande brute
`idf.py flash` reste réservée à la fabrication initiale : elle écrit aussi
le firmware factory, les exemples d’usine et les métadonnées OTA.

## Essayer sur la carte

L'écran affiche le module actif, la valeur sélectionnée et les noms de ses
paramètres en bas. **Osc** affiche la forme d’onde sur la page **Wave / PWM**.
Le PWM règle le rapport cyclique de Square de 1 à 99 %. En allant à droite
après PWM, la deuxième page présente **Pitch / Fine / Level**. Pitch
transpose de −24 à +24 demi-tons et Fine ajuste de −100 à +100 cents.
Les patches avec un réglage Octave sont convertis en demi-tons au chargement.
Un patch peut proposer 125 formes utilisateur en plus des trois formes
internes. La page Wave affiche leur nom et leur courbe. Le contenu PCM
est chargé en SRAM au changement de Wave, à raison d’un seul cycle actif
par oscillateur. Le moteur n’accède pas à la flash pendant son rendu.
**ADSR** propose Attack, Decay, Sustain et Release. Les modules déclarent les
libellés, les unités, les valeurs initiales, les limites et les pas de réglage.

**Filter** suit l'ADSR dans le menu et se place entre l'oscillateur et
l'enveloppe dans la chaîne audio. Il propose **Bypass**, **Low-pass**,
**High-pass** et **Band-pass**, avec **2 poles** ou **4 poles**, une fréquence
de 20 Hz à 18 kHz et un réglage de résonance. En passe-bande, Cutoff règle la
fréquence centrale et Reso resserre la bande. En passe-bas et passe-haut, Reso
accentue la réponse autour de la coupure.

En 1.2, une courbe montre cutoff, résonance et pente, avec le mode et l'ordre
indiqués en petit. Les captures de coefficients suivent les modulations à
10 Hz sur une voix active. La courbe revient aux réglages de base sans voix
active ou à partir de 80 % de charge audio. Les calculs graphiques restent sur
le cœur d'affichage ; [RELEASE-1.2.md](RELEASE-1.2.md) détaille le budget et les tests.

Le filtre utilise les biquads ESP-DSP optimisés pour le S3, sur un seul bloc
mono dans le graphe (utiliser Mono pour convertir une branche stéréo). Le cœur 0 calcule les coefficients des réglages
manuels. Avec un LFO relié à Cutoff, le cœur audio calcule les coefficients
par voix tous les quatre blocs et les interpole. Chaque voix garde son
propre état de filtrage. Le bypass évite le traitement du filtre.

Le pourcentage en haut à droite indique la part moyenne du budget d'un bloc
utilisée par le traitement des notes et le rendu audio sur le cœur 1.
L'attente I²S est exclue. La valeur est affichée au dixième et vérifiée une
fois par seconde. Pour comparer deux réglages, maintenir une note le temps
que la mesure se stabilise.

- Les boutons extérieurs sous l'écran parcourent les paramètres, puis passent
  au module suivant.
- L'encodeur modifie le paramètre en surbrillance.
- Sur un paramètre, le bouton du milieu arme **MIDI Learn**. Bouger un
  contrôleur CC USB ou DIN pour l’affecter au paramètre. Un second appui
  annule l’écoute. Les CC suivent le canal MIDI sélectionné et utilisent
  la plage du paramètre. **Save patch** mémorise les affectations.
- Le bouton Menu à gauche ouvre ou ferme la liste des modules. L'encodeur
  ou les boutons extérieurs parcourent la liste. Le bouton du milieu valide.
  Les modules de même type sont regroupés (Osc, Osc 2, Osc 3, puis les autres
  familles). Les menus affichent cinq lignes ; les pages de paramètres restent
  inchangées.
- Dans **Menu → Settings**, **Voices** règle la polyphonie, **Volume** pilote
  la sortie casque du WM8960 et **MIDI Ch** sélectionne Omni ou un canal 1 à
  16 pour les deux entrées MIDI. À 0 %, la sortie casque est coupée. À 77 %,
  le gain est celui de l’ancien firmware.

## Patches

Appuyer sur l'encodeur pour ouvrir **Categories**, tourner pour choisir une
catégorie, puis valider avec le bouton central sous l'écran. Tourner pour
choisir le patch dans cette catégorie et valider avec le bouton central pour
le charger. Depuis les patches, un appui sur l'encodeur revient aux catégories ;
depuis les catégories, il referme le menu. Le chargement coupe les notes en cours.

**User** apparaît toujours en premier. Les autres catégories n'apparaissent que
si elles contiennent des patches : Bass, Lead, Pads, Keys, Pluck, Arp, FX, Drums.
Les anciens patches sans champ `category` vont dans User. L'éditeur permet de
choisir la catégorie dans **Réglages du patch**, puis de sauvegarder ou renvoyer
le patch. Le champ JSON optionnel accepte `user`, `bass`, `lead`, `pad`, `keys`,
`pluck`, `arp`, `fx`, `drums`. La sauvegarde depuis l'appareil conserve ce champ.

Dans **Menu → Settings**, aller à gauche depuis **Voices** (ou à droite
après **MIDI Ch**) pour afficher **Save patch**. Valider avec le bouton central
pour enregistrer les paramètres et réglages du patch actif. L’astérisque
indique une modification effectuée depuis le dernier chargement ou la
dernière sauvegarde. Si le même patch a été remplacé par USB entre-temps,
**Reload patch** invite à le recharger avant de sauvegarder. Une sauvegarde
d’un patch d’usine écrit sa version personnalisée dans la partition utilisateur.
Sans sauvegarde, recharger un patch rétablit les valeurs enregistrées.

- **Basic** reprend la chaîne Osc → Filter → ADSR.
- **Triple Osc** somme trois oscillateurs dans Mix, puis traverse le même
  filtre et la même enveloppe. Mix règle le niveau de chaque entrée et
  normalise la somme par trois pour conserver de la marge.

Le moteur prépare le plan audio au chargement, puis exécute les modules
dans l'ordre des dépendances sur le cœur 1. Il garde les chemins optimisés
pour les deux chaînes ci-dessus. Les graphes personnalisés acceptent trois
Osc, un Filter, un ADSR d’amplitude, un Mix, trois LFO, deux enveloppes Env,
un MIDI, une Disto et un Delay au maximum, avec une seule Sortie
et sans boucle audio. Chaque module doit contribuer à la Sortie. Les entrées inutilisées
du Mix sont silencieuses et ses gains restent normalisés par trois.

**Disto** peut être placée dans la chaîne audio. Elle propose Soft, Hard,
Drive et Mix. **Delay** traite la somme des voix, avec jusqu’à deux secondes
par canal. Il peut être suivi d’autres traitements stéréo. Ses tampons
sont réservés en RAM avant le chargement d’un patch qui l’utilise.

Les fichiers JSON d'usine dans `patches/` sont installés en SPIFFS lors
d'un flash standard. Les patches envoyés par USB sont enregistrés dans la
partition NVS `userpatches`, que le flash standard conserve. Un effacement
complet de la flash efface aussi les patches utilisateur. Le moteur applique
les réglages et le plan en RAM au chargement. Les tables d'ondes sont
partagées entre les oscillateurs.

Le port série USB de l'application utilise DTR actif. Envoyer une commande
ASCII terminée par LF et lire la réponse avant d'envoyer la suivante.

- `LIST` renvoie `OK <nombre>\n`, puis une ligne `<index> <fichier>\n`
  par patch, avec des index commençant à zéro.
- `GET <index>` et `CATALOG` renvoient `OK <octets>\n` suivi d'un JSON.
  Le catalogue fournit les ports, les limites d'instances et les paramètres.
- `PUT <clé> <octets>` attend une clé utilisateur formée de `u` suivi de
  13 chiffres hexadécimaux minuscules. Après `READY\n`, envoyer exactement
  le nombre d'octets UTF-8 annoncé (4096 maximum). La réponse `OK <index>\n`
  confirme l'écriture en flash. Une même clé remplace le patch utilisateur.
  La banque contient jusqu'à 64 patches, exemples d'usine compris, dans la
  limite des 128 Kio de NVS utilisateur. Le catalogue annonce `maxPatches: 64`
  et `patchCategories: true`. Les samples et tables d'onde occupent leurs propres
  partitions. La RAM contient seulement l'index de la banque et le patch actif.
- Un échec renvoie `ERR\n` ou `ERR <cause>\n`.

Les cycles utilisateur sont stockés dans la partition NVS `waves` de
640 Kio. Chaque identifiant est le préfixe de 14 caractères hexadécimaux
du SHA-256 des 2 048 octets PCM little-endian. Le tableau JSON `waves`
fixe l’ordre des cycles, avec `Wave` égal à 3 pour le premier cycle
utilisateur. L’USB expose `WHAS <id>`, `WGET <id>` et `WPUT <id>`.
Le transfert binaire utilise 32 octets pour le nom terminé par NUL, puis
2 048 octets PCM. Si la partition est pleine, l’éditeur demande `WGC`
pour récupérer la place des cycles sans référence dans les patches
enregistrés et dans le patch en cours.

Les formats JSON versions 2 et 3 décrivent chaque câble par `[source, cible, entrée]`.
L'entrée est numérotée à partir de zéro, et `out` désigne la sortie matérielle.
Les réglages absents utilisent la valeur initiale du module. Les fichiers
d'usine au format version 1 restent lisibles. La version 3 impose les
formats mono/stéréo des ports et une sortie stéréo explicite.

L’éditeur relie le **LFO** aux entrées de modulation bleues. Le LFO est
partagé entre les voix et repart de la phase zéro à chaque Note On accepté.
Il propose Sine, Square, Triangle, une fréquence de
0,05 à 20 Hz et une profondeur bipolaire de −100 à +100 %. **Level** décale
la modulation de −100 à +100 % autour de la valeur de base. Le moteur borne
les extrémités du balayage avant d’appliquer la forme d’onde. La page LFO
affiche la courbe sur une à huit périodes et la valeur du paramètre
sélectionné. Le format
`modulations` utilise `[source, cible, nom de l’entrée]` et `settings`
contient les réglages du patch. Le LFO peut cibler Pitch et Level sur la
Sortie, Pitch, Level et PWM par Osc, ainsi que Cutoff et Reso sur Filter.
Avec un LFO relié à Cutoff, la fréquence de base correspond au do central
(MIDI 60), puis suit la note de chaque voix à raison d’une octave par octave
jouée. À 25 % de Depth, le LFO balaie une octave de chaque côté du centre
tant qu’il reste entre 20 Hz et 18 kHz. Level décale le centre d’une octave
par 25 points. Les patches existants qui modulent Cutoff adoptent ce balayage.
Le Level de Sortie agit sur le signal audio. Le réglage Volume agit sur
le codec. Le Pitch global et individuel ajoutent chacun jusqu’à ±200 cents.

Dans l’éditeur, les ports MIDI violets relient des sorties et des entrées
de même nom. En présence du module **MIDI**, connecter Pitch à chaque
oscillateur qui doit suivre le clavier et Velocity à chaque oscillateur
dont le volume doit suivre la vélocité. Sans connexion Pitch, l’oscillateur
part du do central (MIDI 60). L’entrée Trigger force la remise à zéro de
sa phase. Sur un LFO, Pitch règle la vitesse autour du do central,
Velocity multiplie Depth et Trigger relance le cycle. Une enveloppe **Env**
produit un signal de modulation par voix. Elle se déclenche sur les notes
en câblage implicite, ou par Gate/Trigger si le module MIDI est présent.
Les patches sans module MIDI conservent leur comportement de clavier et
de redéclenchement des LFO.

Les câbles MIDI sont stockés dans `modulations` avec un quatrième champ
qui donne la sortie MIDI. Les affectations apprises prennent la forme
`midiLearn: [[id, paramètre, numéroCC]]`. L’identifiant `$settings`
désigne les réglages du patch.

Le port série de l'application est distinct du port de programmation
affiché par le bootloader. L'interface USB MIDI reste disponible en parallèle.

1. Brancher le Modulox et choisir son port de programmation à la place de
   `COMx`. Si nécessaire, mettre la carte en mode bootloader pour faire
   apparaître le port. Le flash remplace le firmware en cours.
2. Après le redémarrage, brancher un casque sur le Modulox. Dans un logiciel
   MIDI sur l'ordinateur, envoyer des notes à la sortie **Modulox Sine**.
3. Envoyer A4 (note MIDI 69) et la maintenir. On doit entendre un sinus de
   440 Hz avec les réglages initiaux, puis son extinction au Note Off.
   Un Note On de vélocité zéro déclenche aussi le relâchement.

Le port USB natif présente les interfaces MIDI et série après démarrage. Si le port COM de
programmation disparaît, repasser par le bootloader pour flasher à nouveau.
## Sampler et partition de samples

Le Sampler utilise la partition SPIFFS `samples` de 10 Mio. Son premier
déploiement demande un flash du bootloader et de la table de partitions
avec la commande `flash` habituelle. Les adresses de `userpatches`
et `waves` restent identiques. Au premier démarrage, le firmware initialise
la partition samples si son espace est vierge.

Le stockage utilise du PCM mono 16 bits à 44,1 kHz. Chaque fichier fait au
plus 1 Mio. Le transfert USB vérifie le hash avant de rendre le fichier
visible. Seuls les fichiers référencés dans le patch choisi sont chargés
en PSRAM et le moteur audio lit ces buffers. Le catalogue USB expose le
Sampler quand la partition et la PSRAM sont accessibles.

## Horloge et Sync In

Le jack Sync In reprend GPIO48 et le pull-down de `libraries/groovuino/mb.h`.
L’interruption capture les fronts montants et leur horodatage, puis transmet
les événements à la tâche audio par une file fixe. Les réceptions de notes
et d’horloge utilisent des files distinctes. La tâche audio applique les
événements au début d’un bloc de 32 échantillons (environ 0,73 ms à 44,1 kHz).
Le filtrage des fronts accepte un intervalle minimum de 1 ms.

Le champ JSON `routings` contient des tuples
`[source, destination, entrée, sortie]`. Value utilise une sortie CV.
Trigger et Reset acceptent Trigger ou Reset d’un Clock, ou Trigger d’un
MIDI/Arpeggiator. Run accepte uniquement Run d’un Clock.
Les paramètres ordinaires restent dans `modulations` et l’audio dans
`connections`. Le compilateur prépare l’ordre des utilitaires et détecte
les boucles de CV avant d’installer le patch.

L’horloge générale, les modes Sync et les nouveaux modules sont facultatifs.
Les anciens patches conservent les valeurs initiales Free pour LFO et Delay.
Les deux buffers du Delay sont alloués à la préparation du patch. La ligne
gauche préfère la RAM interne avec une réserve de 48 Kio ; la seconde
préfère la PSRAM. Chorus et Rotary gardent aussi une réserve de 48 Kio
lors de leurs allocations. Aucun de ces buffers n’est alloué pendant le rendu.

## Extension VA

Unisson et glide n’utilisent aucune allocation pendant le rendu. Les
oscillations d’un Osc partagent sa table en SRAM. Detune utilise les tables
de rapports pré-calculées ; à Unison=1 le mélange des copies est sauté.
Mix=100 lit uniquement la couche d’unisson, Mix=0 uniquement le son simple
(les phases des copies continuent d’avancer). Les états d’oscillation sont
propres à chaque voix ; les copies partagent filtre et enveloppes.

Le glide interpole la hauteur en demi-tons, puis les rapports de fréquence
pré-calculés. Les incréments de phase sont interpolés à chaque échantillon
entre les bornes du bloc, sans exponentielle dans la boucle des oscillateurs.
Il suit aussi la transposition du Sampler (hors Drum) et du Granulizer à la
cadence de bloc. Le mode mono conserve jusqu’à 64 identités source/canal/note
dans une pile fixe. Les nouvelles options sont facultatives : Poly, Glide
Off et Unison=1 préservent le comportement des anciens patches.

Noise, Sub, VCA, Ring Mod et Wavefolder gardent leurs slots historiques
27 à 31. Les masques de modules et de modulations utilisent
64 bits ; les anciens indices sont conservés. Le catalogue annonce
`vaExpansion: true`. Les indices des anciens paramètres et affectations CC
restent stables, et la limite des paramètres/settings passe à 12.

Le VCA lisse le gain sur un bloc et laisse terminer les enveloppes CV après
Note Off. Les deux entrées du Ring Mod sont validées au chargement. Le
Wavefolder opère à la fréquence audio nominale, avec un filtre de suppression
du continu à 20 Hz ; il ne comporte pas de suréchantillonnage.

## Graphe stéréo

Le catalogue expose `stereoGraph: true`, `inputChannels`, `outputChannels`
et `sharedEffect`. Les slots 32–39 ajoutent trois Pan, Chorus, Rotary,
Stereo, Mono et Stereo Mix. Les masques de sélection des menus sont aussi
sur 64 bits ; les convertisseurs sans paramètres sont omis de ces menus.
Les paramètres des modules et le format des câbles MIDI/CV sont conservés.

Le compilateur distingue les nœuds par voix des effets communs et de leurs
successeurs. Il prépare jusqu’à douze bus de sommation, utilisés uniquement
aux frontières entre ces parties. Les buffers mono ne sont pas doublés :
huit buffers droits sont réservés aux seuls slots pouvant produire L/R.
Les chemins Basic/Triple mono conservent leur rendu direct. Les tables de
sinus existantes servent au Pan et aux modulations des effets.

Chorus, Delay et Rotary sont traités une seule fois par bloc, après la somme
des voix. Une branche sèche peut rejoindre un effet commun via Stereo Mix.
Mono permet aussi de retourner à Filter, VCA, Disto ou Wavefolder communs.
Le compilateur refuse un ADSR audio ou une commande par voix dans cette
partie commune. La validation des modules contrôle leurs formats de ports.

Les patches versions 1/2 gardent leur rendu mono historique. Le nouveau
Mode du Delay reste utilisable depuis ces patches sur le synthé, car leur
Delay était terminal. À l’ouverture, l’éditeur migre vers la version 3 en
insérant des convertisseurs visibles. Le limiteur final applique un gain
commun aux deux canaux, déterminé par la plus grande crête, pour préserver
la position stéréo. L’aperçu des samples est ajouté aux deux canaux en sortie.

## Reverb (1.4.0)

Le module **Reverb** est un effet stéréo commun, limité à une instance par
patch version 3. Placer Pan ou Stereo avant lui pour une source mono ;
il peut être suivi de Delay, Chorus, Rotary, Stereo Mix ou Mono. Ses cinq
paramètres acceptent un LFO/utilitaire global et MIDI Learn : **Decay**
(200–10 000 ms, décroissance nominale sans damping), **Damping** (0–100 %, amortissement des aigus),
**Pre-delay** (0–100 ms), **Width** (0–100 %, largeur de la réverbération)
et **Mix** (0–100 %, 0 conserve exactement le signal sec).

Le réseau de huit délais à matrice orthogonale, ses diffuseurs d'entrée et
le prédélai stéréo utilisent 99 792 octets de buffers float en PSRAM,
alloués uniquement à la préparation d'un patch qui utilise Reverb. Les états
et paramètres restent en SRAM interne. Les buffers sont conservés pour les
chargements suivants ; un échec d'allocation refuse le nouveau patch.
Le rendu ne fait ni allocation ni effacement de buffer. Le reset masque
les données précédentes par des compteurs. Les réglages sont lissés sur un
bloc ; les gains de feedback sont recalculés seulement si Decay change.
La queue continue après Note Off et se réinitialise au changement de patch.

Les profils 8/16 Mio de PSRAM partagent cet algorithme et les partitions
restent identiques. Le catalogue annonce `reverb: true` ; l'éditeur permet
la préparation hors ligne et bloque l'envoi vers un firmware sans Reverb.
`tests/run-reverb-test.cmd` vérifie les réponses impulsionnelles, la décroissance,
le damping, le prédélai, la largeur, le signal sec, le reset, les bornes CV,
la stabilité et les queues dans un graphe à huit voix. La charge temps réel
et la qualité sonore doivent encore être vérifiées sur les cartes physiques.

## FM4

Le slot 40 ajoute une source mono FM4, à quatre opérateurs sinusoïdaux et
huit architectures avec feedback sur le premier opérateur. Le catalogue
annonce `fm4: true`. Les ports MIDI sont Pitch, Velocity et Trigger ; les
entrées CV sont Pitch, Depth, Feedback et Level. Les ADSR sont propres aux
opérateurs et leurs relâchements maintiennent la voix active sans ADSR audio
supplémentaire. Le moteur ne calcule pas les voix éteintes.

Les phases utilisent des accumulateurs 32 bits et les tables sinus en SRAM
déjà présentes. La modulation de phase est calculée à chaque échantillon,
avec multiplication entière et débordement non signé ; les fréquences et
coefficients sont préparés à la cadence de bloc. Aucun buffer n’est alloué
pendant le rendu. Les réglages de niveau et de profondeur sont lissés.
Ce moteur n’est pas une émulation exacte des registres, enveloppes ou
convertisseurs du YM2612, et ne comporte pas d’import DX7.

FM4 expose trente paramètres. Les lignes des autres modules restent à
douze éléments : seuls FM4 et sa ligne MIDI Learn disposent du stockage
étendu. Les pages de paramètres sont décrites par le module, et les
masques de présence des paramètres passent sur 64 bits. Le buffer de
réponse du catalogue USB passe à 20 Kio (24 Kio depuis 1.6.0), avec la même limite dans l’éditeur.

FM est ajouté en fin de liste des paramètres du premier Osc uniquement.
Osc 2 est une dépendance audio implicite d’Osc 1 lorsqu’ils sont tous deux
présents, même sans câble audio en sortie d’Osc 2. Le modulateur est lu
avant son gain de sortie et calculé une seule fois par voix ; FM=0 conserve
le chemin sans modulation. L’ordre de rendu inclut cette dépendance dans
les chemins génériques et optimisés. Les anciens indices de paramètres
et les patches sans FM restent compatibles.

## Entrée audio et enregistrement

I2S0 fonctionne maintenant en duplex : TX conserve ses réglages, RX reçoit
sur GPIO4, avec les mêmes horloges, format MSB/left-justified, 16 bits et
44,1 kHz. RX possède quatre buffers DMA de 32 frames stéréo. Son canal
reste désactivé hors enregistrement et hors patch utilisant INPUT, sans lecture
ni copie d’entrée dans la boucle normale d’un patch sans INPUT. Le callback de débordement RX est en IRAM ;
une perte de données ou une erreur de lecture interrompt la prise et
affiche Input error.

Le WM8960 reprend les connexions INPUT1 → PGA → boost → ADC du Granulizer
Arduino : PGA à 0 dB, boost à +29 dB, ADC numérique à 0 dB. Aucun retour
direct de l’entrée vers le casque n’est activé. La capture garde le canal
gauche, comme l’ancien projet ; les fichiers restent compatibles avec les
sources mono existantes. Le niveau analogique et l’entrée effective restent
à vérifier sur le matériel.

Le buffer de prise fait au maximum 220 500 échantillons, soit 441 000 octets
en PSRAM. La tâche audio copie les blocs RX en mono et publie la prise
complète après désactivation de RX. Le graphe et les notes MIDI sont
suspendus pendant la capture et la sauvegarde. Une tâche dédiée sur le
cœur de contrôle calcule le hash puis écrit la prise via un tampon SRAM
de 4 Kio. Aucun accès flash ni allocation n’a lieu dans la capture audio.
En cas d’échec de sauvegarde, le buffer reste disponible pour Retry.

Avant le hash et l’écriture, `Recording::prepare` traite le PCM en place :
coupe de 30 ms en tête et 170 ms en queue, fondu de 2 ms aux deux bords,
puis normalisation de crête à 32767. Le budget de coupe est limité à la
moitié d’une prise courte. Le calcul traite correctement -32768 et le
silence, sans allocation. `recording_prepared` empêche un nouveau traitement
lors d’un Retry ; le hash et la durée portent sur le PCM traité. La tâche
de stockage reste sur le cœur de contrôle, sous la priorité de l’affichage.
L’état Processing/Saving affiche un message global sans charger de sample
ni lire ses métadonnées en flash.

SampleStore sérialise ses accès et réserve l’écriture à la prise ; une
transaction USB existante n’est pas interrompue pour commencer une prise.
Le nom est séparé du PCM et peut être remplacé sans changer le hash. Les
fichiers de noms utilisent un remplacement avec copie de secours `.old`,
lisible après une interruption. Le commit PCM vérifie le hash et utilise
le fichier temporaire existant. Deux prises identiques partagent le même
fichier. Le sample sélectionné dans la bibliothèque est chargé en PSRAM et
peut être écouté indépendamment du patch.

L’affichage Samples garde le nom et les métadonnées en cache. Un changement
de sample fournit déjà son nom ; une nouvelle lecture n’a lieu que si la
révision du stockage change, notamment après un renommage USB. Le suivi
périodique du temps d’enregistrement ne relit pas ces fichiers, et aucune
actualisation de métadonnées n’est effectuée pendant une prise/sauvegarde.

Le premier écran du Sampler montre Sample/Play/Start/End et les deux
repères de tranche. Le module fournit `menu_order` et ses pages dans
`ModuleParameters` : seuls les indices de présentation sont réordonnés.
Les paramètres JSON et MIDI Learn gardent leurs indices historiques.
Les CC utilisent `parameter_position` pour retrouver la position visible.
La courbe est mise en cache sur cet écran ; déplacer les bornes redessine
les repères sans accès aux fichiers. Le Granulizer garde ses pages actuelles.

Le catalogue annonce `sampleLibrary`, `audioRecording` et
`maxRecordingSeconds: 5`. **SLIST offset** renvoie un objet JSON contenant
au plus 32 `items` (`id`, `name`, `bytes`) et `next` (offset suivant ou null).
SGET récupère le PCM et SNAME renomme un sample existant. Les nouvelles
commandes reçues pendant une prise renvoient `ERR recording-busy`.
Les partitions ne changent pas : `app-flash` suffit pour cette mise à jour.

`samplePreview` et `sampleDeletion` annoncent deux commandes supplémentaires.
**SPREVIEW hash** renvoie 1028 octets : le nombre de frames en uint32 LE,
puis 256 couples min/max int16 LE. Une seule ouverture du fichier et un
tampon temporaire de 4 Kio suffisent, sans charger un autre sample en PSRAM.
L’éditeur met cette courbe en cache et sérialise les requêtes lors d’une
sélection rapide. L’aperçu ne modifie pas la bibliothèque locale.

**SDELETE hash** passe par le même coordinateur que le Delete matériel.
Il vérifie les références du patch chargé, y compris non sauvegardées, puis
de tous les patches sauvegardés. Un échec de lecture ou d’analyse d’un patch
bloque la suppression. Les transactions et prises en cours la bloquent aussi.
L’audio est suspendu pendant l’effacement ; une audition de bibliothèque
est détachée avant de libérer son buffer. Le PCM, son nom et le secours
`.old` sont retirés ensemble. Les autres samples ne sont pas touchés.
La confirmation matérielle mémorise la révision de la sélection et refuse
d’effacer un autre sample si celle-ci a changé entre les deux appuis.

Le test portable `tests/recording_test.cpp` vérifie la durée exacte, le
canal gauche, la borne du dernier bloc, l’arrêt anticipé et les états de
sauvegarde. Il ne simule pas le codec ni les interruptions I2S. La compilation
Windows du composant demande au ramasse-miettes de GCC de travailler plus
souvent pour réduire sa mémoire de pointe, sans changer l’optimisation du
code produit ; sur un PC chargé, construire avec un seul job (`ninja -j1`).


## Télémétrie de ressources (1.5.0)

`resourceTelemetry: true` annonce la commande USB **RESOURCES**. Sa réponse
JSON version 1 contient `psramTotal`, `psramFree`, `psramLargest`,
`internalFree`, `internalLargest` (octets), les buffers déjà alloués dans
`allocatedEffects` (Delay/Chorus/Rotary/Reverb), et `timestampMs`.
`cpuAverage` et `cpuPeak` sont des pourcentages du budget de rendu du cœur
audio, sur la dernière seconde ; `overBudgetBlocks` compte les blocs dont
le traitement a dépassé 32/44100 seconde. Il ne s'agit pas d'un compteur de
pertes I2S. `cpuValid` est faux au démarrage et pour une fenêtre contenant
une pause, un enregistrement ou une mise à jour. Les mesures heap et les
allocations JSON restent sur le cœur de contrôle. Le cœur audio publie
seulement des compteurs atomiques ; aucune lecture de heap n'y est ajoutée.

Depuis la 1.9.0-dev.4, `RESOURCES` inclut `audioCyclesPerBlock`.
Les compteurs sont des moyennes sur un bloc sur seize pendant la fenêtre
de mesure. `directSamplerAndOutput` regroupe lecture et conversion
stéréo sur le chemin direct. `mixAndSharedEffects` inclut le traitement
des effets partagés. La jauge globale couvre aussi les files d’événements
et les autres étapes du rendu.

La commande USB `AUDIOBENCH` compare le même PCM en SRAM et PSRAM.
Elle renvoie la médiane de cinq passages de 8192 échantillons par mémoire,
en cycles par bloc de 32, sur le cœur de contrôle. Pour évaluer l’écran
pendant le jeu, comparer `RESOURCES` sur le même patch, écran fixe puis
écran animé, en relevant également `cpuPeak` et `overBudgetBlocks`.

Depuis la 1.9.0-dev.5, **Ressources → Cadence MIDI et horloge externe**
permet de comparer 128 échantillons (2,90 ms, réglage initial) et 32
(0,73 ms). Le Modulox mémorise le choix. Le DSP, les séquenceurs internes
et l'application des commandes urgentes conservent leur cadence de bloc
de 32 échantillons. Le MIDI USB/DIN et les fronts d'horloge sont toujours
reçus sur le cœur de contrôle. Seule leur application au moteur audio est
regroupée. Les messages qui arrivent dans un même intervalle gardent
l'ordre de leur file, mais peuvent déclencher dans le même bloc audio.
Après le changement, attendre jusqu'à une fenêtre de mesure valide puis
actualiser la mesure avec le même patch et la même séquence.

La reverb 1.5.0 évite les additions de rampes à paramètres constants et
partage le calcul du prédélai entre L/R avec un bouclage borné. Une comparaison
PC temporaire à la version 1.4.0 a vérifié 320 000 frames stéréo identiques
bit à bit, avec balayage des paramètres. Le benchmark PC alterné (médiane de
cinq essais de 80 000 blocs) a donné environ 195 ms avant et 154 ms après.
Ces temps ne mesurent pas la charge ni le gain sur l'ESP32-S3/PSRAM ; l'écoute
et les nouvelles mesures CPU sur carte restent nécessaires.

## Decimator, Bitcrusher, Compressor et TB-303 (1.6.0)

Quatre modules sont ajoutés en fin de catalogue, sans déplacer les slots
historiques : Decimator (42), Bitcrusher (43), Compressor (44), TB-303 (45).
Le catalogue annonce `simpleEffects: true` et `tb303: true`. Les cinq nouvelles
entrées de modulation occupent les ports 59–63 : Rate, Bits, Threshold,
Cutoff et Reso. Les masques restent sur 64 bits, avec contrôle du bit 63.
Tous les paramètres acceptent MIDI Learn. Les patches sont en version 3.

- **Decimator** : entrée/sortie mono, Rate de 100 à 44 100 Hz et Mix. Maintien
  fractionnaire à la fréquence choisie, sans anti-repliement intentionnel.
  Rate=44 100 conserve le signal ; Mix=0 donne le signal sec. L'état est
  indépendant par voix et conserve la cadence entre les blocs.
- **Bitcrusher** : mono, Bits de 2 à 16 et Mix. Quantification signée à
  exactement 2^Bits niveaux pour Bits<16 ; Bits=16 est un bypass explicite.
  Le plein niveau positif est inférieur d'un pas au plein niveau négatif.
- **Compressor** : effet stéréo commun aux voix, gain lié L/R, Threshold
  (-60 à 0 dB), Ratio (1:1 à 20:1), Attack (1–100 ms), Release (10–1000 ms),
  Makeup (0–24 dB), Mix. Un détecteur de crête calcule la cible sur le bloc
  de 32 frames ; le gain est lissé par échantillon. Il n'y a aucun buffer
  de lookahead ni de latence de bloc supplémentaire, pas de logarithme ou
  de puissance par échantillon. Ce n'est pas un limiteur brickwall : les
  transitoires passent selon Attack. Le limiteur de sortie existant reste actif.
- **TB-303** : mono, Cutoff (200–20 000 Hz), Reso (0–95 %), Drive (0–24 dB),
  Mix. Noyau adapté du mode TB_303 d'Open303 TeeBee, en float à 176,4 kHz,
  avec quatre étages couplés et retour passe-haut de 150 Hz. L'entrée est
  interpolée quatre fois et un passe-bas Butterworth d'ordre 4 à 18 kHz
  précède la décimation. Les coefficients sont lissés sur le bloc ; ils ne
  sont recalculés que lorsque cutoff/résonance changent. Drive ajoute une
  saturation d'entrée indépendante du noyau d'origine. La résonance est
  bornée sous l'auto-oscillation ; des gardes d'état/sortie évitent les valeurs
  non finies et emballements. Ce port n'est pas une émulation exacte de toute
  la voix JC303 : oscillateur, accent, slide et réseau de sortie sont exclus.

Pour une chaîne : Osc → TB-303 → Decimator → Bitcrusher → ADSR → Stereo →
Compressor → Sortie. Les trois inserts mono peuvent aussi suivre une partie
commune via Mono ; revenir ensuite en stéréo via Pan ou Stereo. Une
modulation Env par voix est refusée après un effet commun ; utiliser un LFO
ou un utilitaire global dans cette partie.

Les nouveaux états sont statiques en SRAM interne (60 octets par état TB-303,
soit 540 octets pour huit voix et l'état commun), sans buffer PSRAM ni
allocation dans le rendu. Ils sont disponibles sur les deux cartes ; passer
à 16 Mio de PSRAM ne réduit pas leur coût CPU. La charge réelle, en particulier
TB-303 x4 à huit voix et sous modulation, reste à mesurer sur le Modulox.
L'éditeur affiche les coûts CPU nouveaux comme non calibrés. La référence
utilisateur 16 Mio/1.5.0 des anciens modules est conservée comme extrapolation
explicitement provisoire en 1.6.0, avec les marges existantes.

Les fichiers MIT de référence et leur attribution sont dans
`third_party/open303`. Révision amont :
`305ad279cf864e7954c6db47612645befb36956c`. Les fichiers dfl AGPL ne sont pas
utilisés. `tests/run-insert-effects-test.cmd` compare le noyau float aux
fichiers amont double inchangés avec une cale mathématique de test, vérifie
la réponse du filtre, ses extrêmes, les effets, la liaison stéréo et les
chemins par voix/communs. Cette validation sur PC ne remplace pas l'écoute
ni la mesure du budget temps réel de la carte.

Depuis 1.6.0, le catalogue USB est sérialisé un type à la fois et utilise
un buffer de réponse borné à 24 Kio ; la limite est également relevée dans
l’éditeur. Cette sérialisation réduit le pic de heap interne pendant CATALOG.

## INPUT (1.7.0-dev, local)

Le slot 46 ajoute la source mono partagée INPUT. Les slots historiques et
les 64 ports CV sont conservés ; Level (0–100 %) accepte MIDI Learn et se
lisse sur un bloc. Le catalogue annonce `audioInput: true` et `sharedSource`
pour distinguer une source commune des effets stéréo communs.

Le compilateur marque INPUT et ses descendants comme communs : la capture
reste audible sans MIDI et n’est jamais multipliée par la polyphonie. Les
branches de synthèse se somment à la frontière existante ; les effets mono
et stéréo réutilisent leurs états communs. Les ADSR audio et modulations par
voix en aval sont refusés. Le niveau du micro est en unités PCM dans cette
partie du graphe ; le limiteur final et le volume casque restent communs.

`AudioInputStream` est l’unique propriétaire de RX sur le cœur audio. Il
sépare les modes arrêté, live et enregistrement, avec désactivation avant
changement de propriétaire. En live, lecture I2S à timeout nul, drainage
borné à quatre blocs et conservation du plus récent. Une lecture vide,
incomplète ou erronée ne rejoue aucune donnée précédente. Les deux buffers
stéréo de 32 frames occupent 256 octets sur la pile audio, sans allocation
ni copie PSRAM. La taille des DMA et les horloges existantes sont conservées.

Le bloc fait 0,726 ms ; ce n’est pas une mesure de latence aller-retour. Les
DMA TX/RX, la conversion du codec et les effets s’ajoutent. La latence réelle,
les underruns en charge, l’écoute du micro et la reprise après enregistrement
restent à valider sur les deux cartes. Aucun firmware n’est flashé ni publié
par ces tests locaux.

## Haut-parleur : Settings → Speaker (1.7.0-dev.1, local)

Dans Settings, passer **Save patch** avec la flèche droite pour atteindre
**Speaker**, puis appuyer au centre. Les flèches choisissent **Output** ou
**Level** ; l’encodeur règle la sortie (Off, Left, Right, Stereo) ou le niveau
(-60 à 0 dB, initial -30 dB). Au centre : retour à Settings ; sur erreur I2C,
le bouton central demande explicitement Off et permet de réessayer l’arrêt.
Le menu physique et son miroir USB utilisent la même page.

Ces réglages sont globaux au matériel, conservés pendant les changements de
patch mais jamais sauvés dans un patch, ni affectables par MIDI Learn. Le
haut-parleur redémarre toujours sur Off. Les douze paramètres Settings et
l’indice historique de Save patch restent inchangés.

La tâche `codec_speaker` sur le cœur de contrôle reçoit une requête atomique
cohérente et effectue les écritures I2C avec un délai de 20 ms par tentative,
sans boucle de réessai infinie ni ESP_ERROR_CHECK à chaud. Le moteur audio,
les horloges I2S et la PLL ne sont pas redémarrés. Le DCLK existant, SYSCLK/16
(705,6 kHz à 44,1 kHz), convient déjà à la plage recommandée de 700–800 kHz.

La séquence coupe d’abord les volumes, les drivers Class D et leurs PGAs,
préserve les bits réservés de R49 (0x037), active les protections thermiques
et laisse ACGAIN/DCGAIN à 1x avec les bits réservés de R51 (0x080). Elle
alimente uniquement les PGAs voulus, active les drivers avec l’horloge déjà
stable, puis part de -73 dB et monte de 1 dB tous les 10 ms vers la consigne.
Le plafond du réglage est 0 dB. Les volumes HP et casque sont indépendants ;
les registres de volume casque, le routage DAC et l’entrée micro ne changent
pas pendant ces transitions. Left et Right diffusent leurs canaux respectifs.

En cas d’erreur, arrêt de l’ampli tenté avec un nombre borné d’écritures,
puis erreur verrouillée : aucun réessai d’allumage tant qu’une nouvelle
commande Off n’a pas été appliquée. Une erreur de bus ne permet pas de
confirmer l’état physique des sorties, ce que l’écran indique. Le diagnostic
USB DIAG conserve `speaker_write` en cas d’erreur de registre ; son champ
`reset` distingue notamment un brownout d’un watchdog. L’échec de création
de la tâche optionnelle laisse le HP Off sans empêcher le synthé de démarrer.

L’ancienne bibliothèque Arduino locale contient des boucles `while(!ret)`
non bornées lors des écritures de bits ; un NACK à chaud peut donc bloquer.
Son `disableSpeakers()` appelle aussi les fonctions d’arrêt du casque. Ces
constats ne prouvent pas la cause exacte des anciens resets : alimentation,
charge et connexions du HP restent à contrôler.

Référence : [fiche constructeur WM8960 rev 4.4](https://cdn-learn.adafruit.com/assets/assets/000/096/503/original/WM8960_v4.4.pdf?1603825540=),
pages 41–45 et 49, registres R26/R40/R41/R49/R51. Les sorties sont BTL : le
HP se branche entre les bornes + et - de son canal, jamais entre une borne
HP et GND, et les retours des deux canaux ne se réunissent pas. Le câblage,
l’impédance et SPKVDD du montage actuel ne sont pas connus. Le 25 novembre
2026, l’utilisateur a confirmé le fonctionnement du HP sur son montage, avec
des erreurs I2C intermittentes récupérables en répétant la commande. Ce retour
ne constitue pas une qualification électrique ni un essai exhaustif des deux
modèles. Les tests automatiques ne font pas de flash ; commencer à faible
niveau après vérification du montage. Une chute d’alimentation ne se corrige
pas par une séquence de registres.

## Phaser et Flanger (1.8.0-dev, local)

Slots ajoutés 47 et 48, sans déplacement des slots existants. Les deux effets
sont stéréo et partagés, traités une seule fois après la somme des voix, y
compris en continu avec INPUT sans note MIDI. Limite : une instance de chaque.
Le catalogue annonce `modulationEffects: true`. Réglages et plages : voir le
README de l'éditeur ; MIDI Learn est disponible, aucun nouveau port CV.

Phaser utilise six passe-tout du premier ordre par canal, fréquence balayée
logarithmiquement, coefficient interpolé sur chaque bloc, feedback bipolaire
borné. Flanger utilise deux lignes de 1 024 échantillons PCM16 avec interpolation
fractionnaire, retard balayé et réinjection bipolaire. Les deux LFO sont déphasés
L/R. La préparation alloue 4 096 octets pour Flanger ; aucune allocation ni
fonction transcendante par échantillon. Phaser utilise seulement des états
fixes. Les historiques sont invalidés au changement de patch. Le mélange et le
feedback sont lissés sur un bloc. Pas de lookahead ni de bloc audio ajouté.

La télémétrie `allocatedEffects` inclut Flanger ; l'éditeur tient compte de sa
mémoire retenue. Aucune mesure CPU ESP32 n'est prétendue pour ces effets.

Test hôte : `tests/run-modulation-effects-test.cmd` (bypass, séparation L/R,
signal traité, extrêmes des réglages, réinjection ±90 %, extinction, graphe
INPUT réel et remise à zéro). Test éditeur : `node --test
editor/tests/modulation-effects.test.mjs`. L'écoute matérielle reste à valider.

## Séquenceurs (1.9.0-dev, local)

Les slots 49–51 ajoutent MIDI File, Step Seq et Euclidean sans renumérotation.
Le catalogue annonce `sequencers` et `maxSequenceBytes`. Les générateurs MIDI
utilisent les sources internes 3/4 pour les notes, distinctes d'USB/DIN ; leur
arrêt libère uniquement leurs propres voix. Ils n'injectent pas de CC dans MIDI Learn.
Step Seq est une source audio mono commune, avec quatre Sampler/Voice one-shot
indépendants. Les quatre références de samples s'ajoutent aux ressources du patch
après les quatre références historiques ; les buffers identiques sont partagés.

`sequencers.h` contient les moteurs à traitement borné par bloc (32 frames).
Le lecteur MIDI conserve le reste de phase aux boucles pour éviter la dérive,
borne les événements par bloc et coupe ses notes lors d'un arrêt/fin/changement
de patch. Les deux séquenceurs rythmiques conservent une phase en temps musicaux.
Leurs transports internes sont indépendants de la synchronisation Clock existante.
Tous les Run sont remis à Stop à `select_plan`.

`sequence_store.h` stocke les fichiers convertis dans `/samples/sq_<sha14>`,
hors bibliothèque WAV. Format MSEQ v1 : en-tête de 16 octets (magic, version,
durée en ticks, nombre d'événements LE32), puis événements de 8 octets
(tick LE32, note, vélocité ou zéro pour Note Off, canal, réservé zéro).
Résolution 960 ticks/temps, taille maximale 64 Kio. L'import JavaScript et le
firmware contrôlent taille, ordre, durée et densité ; SHA vérifié à l'envoi
et au chargement. QHAS/QBEGIN/QCHUNK/QCOMMIT/QGET transportent les ressources
par blocs de 4 Kio avant PUT. Une erreur, un timeout ou la déconnexion annule
l'upload incomplet. Les lectures et allocations se font à la préparation,
jamais dans le callback audio. Les patches portables incluent les séquences.

`sequencer_panel.h` dessine la grille 8×4, les pages chaîne/transport et le
cercle euclidien. La grille est éditée via des masques atomiques de 8 bits,
sauvegardés avec les valeurs du patch par Settings → Save patch. Les commandes
USB du panneau utilisent exactement les mêmes actions que les boutons physiques.

Vérification : `tests/run-sequencers-test.cmd` et `node --test
editor/tests/sequencers.test.mjs` couvrent les horloges/boucles, stops, notes,
masques, 4 lecteurs simultanés, chaînes, géométrie LCD, moteur réel, SMF/sustain,
ressources portables, mémoire et transferts USB. Les mesures CPU et essais
auditifs/manipulations sur le matériel restent à faire.
