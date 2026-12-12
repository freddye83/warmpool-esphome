# warmpool-esphome

Composant [ESPHome](https://esphome.io) pour les pompes à chaleur de piscine **Warmpool / Poolstar** à carte mère **PC1004** (famille PC1002/PC1004), sur ESP8266 + MAX485.

Il reprend le principe de [warmpool](https://github.com/freddye83/warmpool) : le module se branche sur le bus RS485 de la PAC et se fait passer pour le **module WiFi d'origine (esclave Modbus 0x02)**. Il remplace le firmware PlatformIO/MQTT par un composant ESPHome intégré nativement à Home Assistant, et corrige les défauts de la version d'origine (voir plus bas).

Le fonctionnement s'inspire de [grandalos/hayward](https://github.com/grandalos/hayward) (composant ESPHome pour PC1002 avec la même émulation 0x02).

## Matériel

| ESP8266 (NodeMCU v2) | MAX485 |
|---|---|
| GPIO1 (TX) | DI |
| GPIO3 (RX) | RO |
| GPIO2 | DE et RE |
| 3,3 V / GND | VCC / GND |

Fils A (jaune) et B (vert) de la PAC vers A et B du MAX485 ; les inverser si rien n'est reçu. Liaison 9600 bauds, 8N1.

L'UART matériel (GPIO1/GPIO3) sert au bus : le journal série est coupé (`logger: baud_rate: 0`) et les journaux se lisent par le WiFi (`esphome logs`, Home Assistant ou la page web).

## Installation

**Avec ESPHome Builder (Home Assistant)** : suivre [esphome-builder/README.md](esphome-builder/README.md), rien à installer sur le PC.

**En ligne de commande :**


1. Cloner ce dépôt (il est privé, ESPHome ne peut pas le télécharger seul sans jeton).
2. Copier `secrets.example.yaml` en `secrets.yaml` et le remplir (`openssl rand -base64 32` pour `api_key`).
3. Premier flash par USB : `esphome run warmpool.yaml`. Les suivants passent par le WiFi.
4. Ajouter l'appareil dans Home Assistant (intégration ESPHome, découverte automatique).

Le fichier `warmpool.yaml` est un exemple complet. La compilation est vérifiée à chaque push par GitHub Actions (`.github/workflows/build.yml`).

### Mise en service prudente

`send_writes` vaut **false** par défaut : le module **écoute seulement** et n'émet rien sur le bus.

1. Flasher avec `send_writes: false`, vérifier que les températures arrivent et que l'entité « État du bus » passe de `en attente du bus` à `écoute seule`.
2. Vérifier dans les journaux le message `Bloc 1001 relu en entier` : le module connaît alors les réglages réels de la PAC.
3. Passer `send_writes: true`, puis faire un premier essai simple (changer la consigne d'un degré) en regardant l'afficheur.

## Ce qui change par rapport à warmpool

| Sujet | warmpool (avant) | warmpool-esphome |
|---|---|---|
| Marche / arrêt | valeurs type 0x84 écrites dans l'octet bas de 1011 et 1014 | 1011 = 0 ou 1 (1014 recopié comme le fait l'afficheur) |
| Mode | mélangé avec la marche dans 1011/1014 | 1012 = 0 froid, 1 chaud, 2 auto |
| Consigne | entier brut écrit dans 1013 (29 donnait 2,9 °C) | °C × 10 dans 1135/1136/1137 selon le mode, 1013 en miroir |
| Bloc de réglages renvoyé à la carte | copie figée des 90 registres d'une capture | reconstruit à partir des valeurs lues sur le bus (réponses de l'afficheur et diffusions), seules les valeurs modifiées sont remplacées |
| Réglages inconnus | bloc figé envoyé quand même | aucune réponse tant que le bloc n'a pas été relu en entier, ou s'il date de plus de `max_snapshot_age` |
| Bloc 1091 | jamais répondu | répondu de la même façon (consignes par mode) |
| Écritures FC16 vers 0x02 | non acquittées | acquittées (`ack_writes`) |
| Heure du bloc 3001 | figée (18:09:27) | recopiée de l'afficheur |
| Intégration | MQTT + RemoteDebug, OTA sans mot de passe | API ESPHome chiffrée, OTA et page web protégées |

## Fonctionnement sur le bus

La carte mère est maître Modbus RTU. À chaque cycle :

- elle diffuse le bloc **2001-2090** (mesures) en FC16 vers l'adresse 0 ;
- elle lit les blocs **3001**, **1001** et **1091** (90 registres) des esclaves **1** (afficheur) et **2** (module WiFi).

Le composant :

1. garde une copie de chaque bloc vu sur le bus (réponses de l'afficheur, diffusions, écritures) ;
2. répond aux lectures adressées à 0x02 : bloc 3001 (en-tête et heure de l'afficheur, drapeau 3011), blocs 1001 et 1091 (copie des réglages réels + modifications demandées) ;
3. quand Home Assistant demande un changement, il le met en attente et place un drapeau dans **3011** pour que la carte relise le bloc concerné ; le changement est retiré de la file une fois revu sur le bus (ou après 60 s).

Les mesures exposées dans l'exemple : 2046 entrée d'eau, 2047 sortie, 2049 air, 2048 évaporateur, 2045 aspiration, 2050 refoulement (°C × 10, signé), 2011 marche, 2012 mode, 2019 sorties, 2074-2077 défauts. Dans l'ancien code, Rxx correspond au registre 2001 + xx.

## Configuration

```yaml
warmpool:
  uart_id: bus_pac
  flow_control_pin: GPIO2     # DE/RE du MAX485 (facultatif si le module gère seul le sens)
  send_writes: false          # true pour répondre en 0x02 et piloter la PAC
  ack_writes: true            # acquitte les écritures FC16 adressées à 0x02
  response_delay: 5ms         # délai avant chaque réponse
  frame_timeout: 15ms         # silence au-delà duquel une trame incomplète est jetée
  max_snapshot_age: 60s       # âge maximal des réglages relus pour oser les renvoyer
  settings_flag: 0x0001       # valeur de 3011 pour demander la relecture de 1001
  extra_flag: 0x0010          # valeur de 3011 pour demander la relecture de 1091
  write_mode_setpoints: true  # écrit aussi 1135/1136/1137 en plus de 1013
```

Plateformes disponibles :

- `climate` : marche/arrêt, mode chaud/froid/auto, consigne, température de l'eau, compresseur en marche ;
- `sensor` : n'importe quel registre (`register`, `multiply`, `signed`) ;
- `binary_sensor` : un registre et un masque (`bitmask`) ;
- `text_sensor` : `type: faults` (défauts 2074-2077) ou `type: bus_state` ;
- `switch` : un registre de réglage 1011-1180 (`on_value`, `off_value`), par exemple 1076 pour le mode silence.

## À valider sur la vraie PAC

Ces points viennent des captures de warmpool et du projet hayward (PC1002), pas d'essais sur la PAC Warmpool avec ce code :

1. **Valeur du drapeau 3011.** warmpool mettait 1 pour obtenir la relecture de 1001 ; hayward utilise 0x0004 pour 1001 et 0x0010 pour 1091. Si la carte ne relit pas le bloc (message `la carte n'a pas relu le bloc` dans les journaux), essayer `settings_flag: 0x0004`.
2. **Relecture du bloc 1091.** Il faut vérifier que la carte lit bien 1091 sur l'esclave 2 et prend en compte 1135/1136/1137. Sinon mettre `write_mode_setpoints: false` (seul 1013 sera écrit).
3. **Échelle des consignes 1135-1137** : supposée en °C × 10 comme 1013. À vérifier avec le capteur « Consigne chaud ».
4. **Ordre des lectures.** Le composant ne répond pour 1001/1091 qu'avec des réglages relus il y a moins de 60 s. Si la carte ne lit pas l'afficheur assez souvent, augmenter `max_snapshot_age`.
5. **Acquittement des écritures FC16 vers 0x02** : l'ancien code ne répondait pas. Si la carte signale une erreur de communication, mettre `ack_writes: false`.
6. **Délai de réponse** : 5 ms par défaut (l'ancien code attendait jusqu'à 19 ms après le dernier octet).
7. **Registres de mode 2012 et 1012** : 0 froid, 1 chaud, 2 auto d'après hayward. Les captures montrent 2012 = 1 et 1012 = 2 : à confirmer à l'afficheur.
8. **Codes de défaut** : table PC1002, les libellés affichés par la Warmpool peuvent différer.
9. **Bit compresseur** : 2019 bit 0 d'après hayward.
10. **GPIO2 au démarrage** : c'est une broche de démarrage de l'ESP8266, tirée à l'état haut ; le MAX485 est donc en émission pendant le boot. C'était déjà le cas avec warmpool.

## Documentation

`docs/` contient le décodage des trames réalisé pour warmpool (`trames.docx`, `trames.odt`, `Trames warmpool.xls`).
