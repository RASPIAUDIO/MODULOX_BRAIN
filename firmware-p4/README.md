# ModuloX sur Waveshare ESP32-P4-NANO

Projet ESP-IDF 5.4.1 pour la carte à 16 Mio de flash et 32 Mio de PSRAM, avec
ESP32-P4 révision 1.x à 360 MHz et PSRAM à 200 MHz. Le projet réutilise le moteur, les patches et
l’écran virtuel de ModuloX. Il a sa propre table de partitions et se flashe par
USB-C sur le pont CH343. Sur la carte testée, ce port est `COM12`.

Le moteur rend en stéréo à 44,1 kHz par blocs de 32 échantillons. Le codec
ES8311 et l’ampli de la carte jouent un mix mono sur le connecteur haut-parleur
`SPK`. Le portage couvre la lecture, les synthés et les effets. L’entrée micro,
le MIDI DIN et les commandes physiques du Modulox Brain restent hors du banc.
[Documentation Waveshare](https://docs.waveshare.com/ESP32-P4-NANO) · [Schéma](https://files.waveshare.com/wiki/ESP32-P4-NANO/ESP32-P4-NANO-schematic.pdf)

## Compiler et flasher

Depuis la racine du dépôt sous PowerShell, avec le même environnement ESP-IDF
que le projet S3. `flash` remplace le firmware présent sur la P4-NANO.

```powershell
powershell -ExecutionPolicy Bypass -File .\firmware-p4\idf.ps1 build
powershell -ExecutionPolicy Bypass -File .\firmware-p4\idf.ps1 -p COM12 flash
```

Dans un terminal ESP-IDF déjà activé, utiliser `idf.py -C firmware-p4 build`
ou `idf.py -C firmware-p4 -p COM12 flash`. Le binaire de l’application est
`firmware-p4/build/modulox_p4_nano.bin`. Le flash complet installe aussi le
bootloader, les partitions et les patches `Basic` et `Triple Osc`.

Après une première installation sur le firmware de démo Waveshare, des données
d’usine peuvent occuper la nouvelle partition `samples`. Si le catalogue
indique `sampleStatus: storage-not-empty`, sauvegarder la flash d’origine puis
initialiser cette partition une fois. La commande installe un système de
fichiers vide et efface les samples qui se trouvent dans cette partition.

```powershell
powershell -ExecutionPolicy Bypass -File .\firmware-p4\idf.ps1 -p COM12 samples-flash
```

Pour charger un patch ou régler la polyphonie, ouvrir l’éditeur local dans
Chrome ou Edge avec `?p4` après son adresse, puis choisir le port CH343 via
**Connecter en USB**.
Le menu de l’écran virtuel permet de choisir un patch et le clavier de
l’éditeur envoie les notes par le même port. Fermer la connexion de
l’éditeur avant d’utiliser le script de mesure sur le même port.

## Mesurer

Avec le Python d’ESP-IDF, qui inclut `pyserial`, lancer le test sur le patch
actif. La note par défaut est La 440 Hz, jouée avec une vélocité de 96. Le
script relâche les notes à la fin et imprime ses résultats en JSON.

```powershell
python .\firmware-p4\bench.py COM12
python .\firmware-p4\bench.py COM12 --reference COM9 --notes 60 64 67 72 --windows 5
```

Pour la comparaison, compiler aussi le S3 depuis ce checkout, puis utiliser
son port série USB d’application à la place de `COM9`. Charger le même patch,
avec les mêmes réglages de polyphonie, de canal MIDI et de cadence MIDI.
Le test à quatre notes demande au moins quatre voix et le mode Poly. Le patch
`Basic` permet de vérifier rapidement la sortie. `Triple Osc` et un filtre
actif donnent une charge de rendu plus représentative.

Le script relève la charge moyenne, le pic et les blocs au-delà du budget
d’environ 726 µs. L’attente I²S et le mix mono du P4 sont hors de cette mesure.
La durée estimée en µs par bloc permet de comparer directement les deux
fréquences CPU. Le protocole série propose aussi `AUDIOBENCH` pour mesurer les
accès SRAM et PSRAM séparément.
