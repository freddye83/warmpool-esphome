#pragma once

// Carte des registres du bus RS485 des PAC Warmpool / Poolstar (carte mère PC1004,
// protocole commun à la famille PC1002/PC1004).
//
// La carte mère est maître Modbus RTU (9600 8N1). À chaque cycle elle :
//  - diffuse le bloc 2001..2090 (mesures) en FC16 vers l'esclave 0 ;
//  - lit les blocs 3001, 1001 et 1091 (90 registres) des esclaves 1 (afficheur)
//    et 2 (emplacement du module WiFi, émulé par ce composant).
// Dans l'ancien firmware warmpool, Rxx = registre 2001 + xx.

#include <array>
#include <cstdint>

namespace esphome::warmpool::protocol {

static constexpr uint8_t ADDR_BROADCAST = 0x00;
static constexpr uint8_t ADDR_DISPLAY = 0x01;
static constexpr uint8_t ADDR_WIFI = 0x02;

static constexpr uint8_t FC_READ_HOLDING = 0x03;
static constexpr uint8_t FC_WRITE_MULTIPLE = 0x10;

static constexpr uint16_t BLOCK_SIZE = 90;
static constexpr uint16_t SETTINGS_START = 1001;  // réglages utilisateur et installateur
static constexpr uint16_t EXTRA_START = 1091;     // réglages étendus (consignes par mode, horaires)
static constexpr uint16_t LIVE_START = 2001;      // mesures diffusées par la carte mère
static constexpr uint16_t STATUS_START = 3001;    // état du module (horloge, drapeaux)

// Commande (blocs 1001 / 1091)
static constexpr uint16_t REG_POWER = 1011;          // 0 = arrêt, 1 = marche
static constexpr uint16_t REG_MODE = 1012;           // 0 = froid, 1 = chaud, 2 = auto
static constexpr uint16_t REG_TARGET_MIRROR = 1013;  // consigne active (x10), miroir de 1135/1136/1137
static constexpr uint16_t REG_POWER_2 = 1014;        // recopie de la marche observée sur l'afficheur
static constexpr uint16_t REG_SILENT = 1076;         // mode silence 0/1
static constexpr uint16_t REG_TARGET_COOL = 1135;    // consigne froid (x10)
static constexpr uint16_t REG_TARGET_HEAT = 1136;    // consigne chaud (x10)
static constexpr uint16_t REG_TARGET_AUTO = 1137;    // consigne auto (x10)

// Mesures (bloc 2001 diffusé)
static constexpr uint16_t REG_POWER_STATUS = 2011;   // R10
static constexpr uint16_t REG_MODE_STATUS = 2012;    // R11
static constexpr uint16_t REG_OUTPUTS = 2019;        // R18, bit 0 = compresseur
static constexpr uint16_t REG_SWITCHES = 2034;       // R33
static constexpr uint16_t REG_SUCTION = 2045;        // T1
static constexpr uint16_t REG_WATER_IN = 2046;       // Tin (T02)
static constexpr uint16_t REG_WATER_OUT = 2047;      // Tout
static constexpr uint16_t REG_COIL = 2048;           // T4
static constexpr uint16_t REG_AMBIENT = 2049;        // T5 (air)
static constexpr uint16_t REG_EXHAUST = 2050;        // T6 (refoulement)
static constexpr uint16_t REG_FAULTS_FIRST = 2074;
static constexpr uint16_t REG_FAULTS_LAST = 2077;

// État du module (bloc 3001)
static constexpr uint16_t REG_STATUS_FLAGS = 3011;   // demande de relecture des réglages
static constexpr uint16_t REG_CLOCK_HOUR = 3015;     // BCD
static constexpr uint16_t REG_CLOCK_MINUTE = 3016;   // BCD
static constexpr uint16_t REG_CLOCK_SECOND = 3017;   // BCD

// En-tête observé dans la réponse 3001 de l'afficheur (identifiant "WF1908030315",
// 3009 = 0x0101, 3010 = 2001). Utilisé tant que l'afficheur n'a pas été entendu.
static constexpr std::array<uint16_t, 10> DEFAULT_STATUS_HEADER{
    {0x5746, 0x3139, 0x3038, 0x3033, 0x3033, 0x3135, 0x0000, 0x0000, 0x0101, 0x07D1}};

struct FaultDescriptor {
  uint16_t address;
  uint16_t mask;
  const char *code;
};

// Table reprise de la documentation PC1002 (projet grandalos/hayward).
// À confirmer sur la PAC Warmpool : les codes affichés peuvent différer.
static constexpr std::array<FaultDescriptor, 53> FAULTS{{
    {2074, 0x0001, "P01 sonde entrée eau"},
    {2074, 0x0002, "P02 sonde sortie eau"},
    {2074, 0x0004, "P04 sonde air"},
    {2074, 0x0008, "P05 sonde évaporateur"},
    {2074, 0x0010, "P07 sonde aspiration"},
    {2074, 0x0020, "P081 sonde refoulement"},
    {2074, 0x0040, "E051 surintensité compresseur"},
    {2074, 0x0080, "E01 haute pression"},
    {2074, 0x0100, "E02 basse pression"},
    {2074, 0x0200, "E03 débit d'eau"},
    {2074, 0x0400, "E19 antigel hiver 1"},
    {2074, 0x0800, "E29 antigel hiver 2"},
    {2074, 0x1000, "E07 antigel"},
    {2074, 0x2000, "2074.13 refoulement trop chaud"},
    {2074, 0x4000, "E06 écart entrée/sortie trop grand"},
    {2075, 0x0001, "2075.0 surcharge compresseur x3"},
    {2075, 0x0002, "2075.1 haute pression x3"},
    {2075, 0x0004, "2075.2 basse pression x3"},
    {2075, 0x0008, "2075.3 débit d'eau x3"},
    {2075, 0x0010, "2075.4 antigel x3"},
    {2075, 0x0020, "2075.5 refoulement x3"},
    {2075, 0x0040, "F01 alerte MOP"},
    {2075, 0x0080, "F02 carte variateur hors ligne"},
    {2075, 0x0100, "F03 protection IPM"},
    {2075, 0x0200, "F04 démarrage compresseur"},
    {2075, 0x0400, "F17 perte de phase"},
    {2075, 0x0800, "F18 mesure courant IPM"},
    {2075, 0x1000, "F20 surchauffe variateur"},
    {2075, 0x2000, "F07 surtension bus DC"},
    {2075, 0x4000, "F08 sous-tension bus DC"},
    {2075, 0x8000, "2075.15 sous-tension entrée"},
    {2076, 0x0001, "2076.0 surtension entrée"},
    {2076, 0x0002, "2076.1 mesure tension"},
    {2076, 0x0004, "F12 liaison DSP/PFC"},
    {2076, 0x0008, "F19 sonde radiateur"},
    {2076, 0x0010, "F28 tension 15 V"},
    {2076, 0x0020, "F27 PFC"},
    {2076, 0x0040, "F15 surchauffe IPM"},
    {2076, 0x0080, "F16 défluxage"},
    {2076, 0x0100, "F24 surintensité entrée (alerte)"},
    {2076, 0x0200, "F22 surchauffe variateur (alerte)"},
    {2076, 0x0400, "2076.10 surintensité entrée"},
    {2076, 0x0800, "F25 EEPROM"},
    {2076, 0x1000, "2076.12 protection IPM"},
    {2076, 0x2000, "2076.13 carte ventilateur DC"},
    {2076, 0x4000, "PP capteur de pression"},
    {2076, 0x8000, "F26 surintensité entrée"},
    {2077, 0x0001, "2077.0 antigel"},
    {2077, 0x0002, "2077.1 antigel en chauffage"},
    {2077, 0x0004, "2077.2 retour ventilateur EC"},
    {2077, 0x0008, "2077.3 ventilateur 1"},
    {2077, 0x0010, "2077.4 ventilateur 2"},
    {2077, 0x0020, "2077.5 communication ventilateur DC"},
}};

}  // namespace esphome::warmpool::protocol
