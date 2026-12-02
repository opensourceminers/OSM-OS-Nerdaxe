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

    // Auslieferung 450 MHz / 1030 mV (Messreihe bitaxe.de 02.12.2026, Gaia mit
    // AXP60, je 15 min): 3,06 TH/s, 11,6 J/TH, Reglerstrom 29,8 A gemessen, also
    // 3,2 A unter der 33-A-Abschaltung. 460/1040 brachte 3,15 TH/s bei 31,0 A,
    // 480/1040 32,5 A, 500/1060 loeste die Schutzabschaltung aus. Grenze ist der
    // Regler, nicht die Kuehlung. Die Listen bekommen 450/460 MHz und 1030 mV
    // dazu, damit die Werkseinstellung in der Auswahl steht; alles darueber nur
    // ueber die Danger Zone.
    m_asicFrequencies = {300, 320, 340, 350, 360, 380, 400, 420, 440, 450, 460};
    m_asicVoltages = {900, 920, 940, 960, 980, 1000, 1020, 1030, 1040};
    m_defaultAsicFrequency = m_asicFrequency = 450;
    m_defaultAsicVoltageMillis = m_asicVoltageMillis = 1030;

    // Der Gaia-Konstruktor setzt das Display-Theme nur unter NERDAXEGAIA.
    m_theme = new ThemeNerdaxegaia();
}
