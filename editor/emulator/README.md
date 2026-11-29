# Noyau de l’émulateur

Le configurateur exécute le firmware ESP32-S3 dans le navigateur avec [esp32sim](https://github.com/mikroverk/esp32sim), à la révision `4b7c61b5d300002189cbc4fe73ff98dddc7e586c`. Le fichier `esp32sim.patch` enregistre la carte et expose les deux canaux I²S. `modulox.rs` décrit le LCD ST7789, les GPIO et le bus de contrôle du WM8960. Le MIDI du navigateur alimente l’UART MIDI du firmware. L’entrée audio du codec reste silencieuse dans cette bêta.

Pour reconstruire les fichiers servis dans `editor/dist`, exécuter `bash editor/emulator/build.sh` sous Linux ou WSL, avec Git, curl et rustup. Le script fixe la révision, le compilateur et le SHA-256 du ROM. Il accepte aussi en argument le chemin vers `esp32s3_rev0_rom.elf` d’une installation ESP-IDF. Le noyau et la ROM sont livrés avec leurs licences dans `editor/dist/modulox-emulator-licenses.txt`.

Le navigateur vérifie le format, le modèle et les sommes de contrôle de l’application. Il la place telle quelle dans le slot A d’une image usine vérifiée. Le démarrage est déclaré prêt quand le build attendu a produit un écran, initialisé le MIDI et confirmé son slot OTA. Les secteurs modifiés des partitions de données sont conservés dans IndexedDB par modèle, image usine et binaire.
