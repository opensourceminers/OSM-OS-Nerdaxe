#include "nerdaxegaiapro.h"

// OSM-Variante: KEINE eigene Hardware, sondern der normale (einphasige) Gaia
// mit groesserem Kuehler und hoeherem Auslieferungstakt. Deshalb bleibt die
// Konfiguration des Spannungsreglers unveraendert die des Gaia:
// 400 kHz Schaltfrequenz und 28/33 A Ueberstromgrenze fuer den einen
// TPS546D24A (40 A Typ). Die 2-Phasen-Werte der gleichnamigen Bitmaker-
// Entwicklung (650 kHz, 40/52 A) wuerden hier die Schutzschwelle ueber die
// Belastbarkeit des Bauteils heben und den Regelkreis verstimmen.
NerdaxeGaiaPro::NerdaxeGaiaPro() : NerdaxeGaia()
{
    m_deviceModel = "NerdAxeGaiaPro";
    m_displayName = "Gaia Copper Pro"; // OSM display theme: name on the display (deviceModel stays for flasher and updates)

    // Auslieferung 440 MHz / 1020 mV (Messreihe bitaxe.de 02.12.2026): gemessen
    // 2,97 und 3,02 TH/s an zwei Geraeten, Reglerstrom 28,9 und 30,1 A. Grenze ist
    // der einphasige Regler (Schutzabschaltung 33 A), nicht die Kuehlung; die
    // Geraete streuen um mehrere Ampere, einzelne loesten laut Betreiber schon bei
    // 440/1020 aus. 450/1030 (3,06 bis 3,12 TH/s, 29,8 bis 31,3 A) und 460 MHz
    // stehen als Uebertakt-Option in der Auswahl; 500/1060 loeste aus.
    m_asicFrequencies = {300, 320, 340, 350, 360, 380, 400, 420, 440, 450, 460};
    m_asicVoltages = {900, 920, 940, 960, 980, 1000, 1020, 1030, 1040};
    m_defaultAsicFrequency = m_asicFrequency = 440;
    m_defaultAsicVoltageMillis = m_asicVoltageMillis = 1020;

    // Display-Theme: setzt der Gaia-Konstruktor (NERDAXEGAIA und NERDAXEGAIAPRO).
}
