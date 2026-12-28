// La langue de l'interface : anglais (au départ) ou français, dans Settings → Language (« language » : "en" ou "fr").
//
// Les textes sont écrits en anglais dans le code, dans tr("…") ; lib/french.c les donne en français. Un texte sans
// traduction reste en anglais, et une ligne sur stderr le dit. tools/check-french vérifie la table.
//   tr("Settings")                            →  « Settings » ou « Réglages »
//   snprintf(…, tr("%d min left"), minutes)   →  les mêmes %… dans le même ordre
//   tr("weather|Clear")                       →  un mot qui a deux sens : ce qui est avant | dit lequel, sans s'afficher
// Un tableau de textes reste en anglais, et passe par tr en l'affichant : tr(names[i]).
#pragma once

const char *tr(const char *english) __attribute__((format_arg(1)));
// n == 1 : le singulier, sinon le pluriel (en français, 0 est un singulier).
const char *tr_count(int n, const char *one, const char *many) __attribute__((format_arg(2), format_arg(3)));

int lang_french(void); // 1 si l'interface est en français (le clavier est alors en AZERTY)
void lang_set_french(int on); // garde le choix ; les apps ouvertes ensuite le lisent
