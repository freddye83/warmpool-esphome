# Installer la PAC avec ESPHome Builder

ESPHome Builder (l'add-on « ESPHome Device Builder » de Home Assistant) compile et flashe l'ESP8266 sans rien installer sur le PC. Ce dossier contient :

- `pac-piscine.yaml` : la configuration de l'appareil, à coller dans Builder ;
- `secrets.yaml.example` : les secrets à ajouter dans Builder.

Différence avec `warmpool.yaml` (à la racine) : le composant n'est pas lu depuis un dossier local mais téléchargé depuis ce dépôt GitHub public (branche `main`). Aucun jeton n'est nécessaire.

## 1. Installer l'add-on

1. Home Assistant > **Paramètres** > **Modules complémentaires** (« Applications » sur les versions récentes) > **Boutique**.
2. Chercher **ESPHome Device Builder**, **Installer**, puis **Démarrer** et cocher **Afficher dans la barre latérale**.
3. Ouvrir **ESPHome Builder** dans la barre latérale.

## 2. Renseigner les secrets

Dans Builder, bouton **SECRETS** en haut à droite. Garder ce qui y est déjà et ajouter les lignes de `secrets.yaml.example` avec les vraies valeurs (Wi-Fi, mots de passe, `api_key`). Pour `api_key`, il faut 32 octets **encodés en base64**, donc une chaîne de **44 caractères** qui finit par `=` (par exemple `openssl rand -base64 32`, ou la clé que Builder affiche quand on crée un appareil avec l'assistant). Une chaîne de 32 caractères tapée à la main donne l'erreur « Encryption key must be base64 and 32 bytes long ».

## 3. Créer l'appareil

1. **+ NEW DEVICE** > **Continue** > nom `warmpool` > type **ESP8266** (ou passer l'assistant avec **Skip**).
2. Sur la carte de l'appareil, **EDIT** : remplacer tout le contenu par `pac-piscine.yaml`, puis **SAVE**.
3. **VALIDATE** doit répondre « Configuration valid ». Une erreur au téléchargement du composant veut dire que Home Assistant n'accède pas à github.com.

Le YAML suppose un NodeMCU v2 (`board: nodemcuv2`) et le câblage du README principal (GPIO1/GPIO3 vers le MAX485, GPIO2 sur DE/RE). Pour une autre carte, changer `board:` et les broches.

## 4. Premier flash (par USB)

L'ESP doit être **débranché du MAX485** pendant le flash par USB : GPIO1/GPIO3 sont aussi les broches du port série.

Le plus simple :

1. **INSTALL** > **Manual download** > **Factory format** : Builder compile (plusieurs minutes la première fois) et télécharge un fichier `.bin`.
2. Sur un PC avec Chrome ou Edge, ouvrir https://web.esphome.io, brancher l'ESP en USB, **Connect**, choisir le port, **Install** et sélectionner le `.bin`.

(Si Home Assistant est servi en HTTPS, **INSTALL** > **Plug into this computer** fait la même chose directement depuis Builder.)

## 5. Mise en service

1. Rebrancher le MAX485 et alimenter l'ESP. La carte passe **ONLINE** dans Builder ; **LOGS** affiche les journaux par le Wi-Fi.
2. Home Assistant propose l'appareil dans **Paramètres** > **Appareils et services** (découverte ESPHome) : **Configurer**, saisir la clé `api_key` si elle est demandée.
3. Suivre la « mise en service prudente » du README principal : `send_writes: false` d'abord, vérifier les températures et l'état du bus, puis passer à `true` dans Builder et refaire **INSTALL** > **Wirelessly**.

Les mises à jour suivantes passent par le Wi-Fi (**INSTALL** > **Wirelessly**). Builder retélécharge le composant au plus une fois par jour (`refresh: 1d`) ; pour forcer, **Clean Build Files** dans le menu ⋮ de l'appareil.

Si l'ESP ne trouve pas le Wi-Fi, il ouvre un point d'accès `warmpool-secours` (mot de passe `ap_password`) avec une page pour choisir le réseau.
