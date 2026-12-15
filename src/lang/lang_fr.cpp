// Traductions francaises.
//
// L'ordre du tableau doit suivre l'enum i18n::T de i18n.h.
// Pas d'accents : la police par defaut d'Arduino_GFX ne contient que l'ASCII.
// Les indications du bas sont courtes : sur l'ecran rond, les lignes proches
// du bord ont peu de largeur (ex. ~180 px a y=440, soit 15 caracteres).

#include "../i18n.h"

extern const i18n::LangTable LANG_FR = {
  "FR",
  "Francais",
  {
    /* MENU_BATTERY         */ "Batterie",
    /* MENU_VOLUME          */ "Volume",
    /* MENU_COLOR           */ "Couleur",
    /* MENU_SETTINGS        */ "Reglages",
    /* MENU_TIME            */ "Heure",
    /* MENU_LANGUAGE        */ "Langue",
    /* MENU_ORIENTATION     */ "Orientation",
    /* TITLE_SETTINGS       */ "Reglages",
    /* TITLE_BATTERY        */ "Batterie",
    /* TITLE_VOLUME         */ "Volume",
    /* TITLE_TIME           */ "Heure & date",
    /* TITLE_LANGUAGE       */ "Langue",
    /* TITLE_ORIENTATION    */ "Orientation",
    /* HINT_SWIPE_BACK      */ "glisser -> retour",
    /* HINT_SWIPE_SAVE      */ "glisser -> OK",
    /* HINT_DRAG_RING       */ "glisser l'anneau",
    /* HINT_TAP_CENTER_BACK */ "centre: retour",
    /* STATUS_NO_DATA       */ "pas de donnees",
    /* STATUS_CHARGING      */ "en charge",
    /* STATUS_USB           */ "USB",
    /* SLEEP_ZZZ            */ "Zzz...",
    /* TIME_HOUR            */ "heure",
    /* TIME_MINUTE          */ "minute",
    /* TIME_DAY             */ "jour",
    /* TIME_MONTH           */ "mois",
    /* TIME_YEAR            */ "annee",
    /* DAY_SUN              */ "dimanche",
    /* DAY_MON              */ "lundi",
    /* DAY_TUE              */ "mardi",
    /* DAY_WED              */ "mercredi",
    /* DAY_THU              */ "jeudi",
    /* DAY_FRI              */ "vendredi",
    /* DAY_SAT              */ "samedi",
    /* MONTH_JAN            */ "janvier",
    /* MONTH_FEB            */ "fevrier",
    /* MONTH_MAR            */ "mars",
    /* MONTH_APR            */ "avril",
    /* MONTH_MAY            */ "mai",
    /* MONTH_JUN            */ "juin",
    /* MONTH_JUL            */ "juillet",
    /* MONTH_AUG            */ "aout",
    /* MONTH_SEP            */ "septembre",
    /* MONTH_OCT            */ "octobre",
    /* MONTH_NOV            */ "novembre",
    /* MONTH_DEC            */ "decembre",
  }
};
