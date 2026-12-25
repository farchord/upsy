<!-- SPDX-License-Identifier: GPL-2.0-or-later -->

# Translations

There are none yet, and yours is welcome. You need gettext, and an editor for `.po` files such as Lokalize or Poedit.
To start one, for example for French:

    po/update.sh fr

This creates three files in `po/fr/`. Each becomes a `.mo` file of the same name, and building Upsy does the rest:

| File | Texts of |
| --- | --- |
| `upsy.po` | the background program: states, notifications and errors |
| `plasma_applet_org.upsy.po` | the popup and the tray icon's menu |
| `kcm_upsy.po` | the page in System Settings |

Keep `%1` and the like: they stand for a name, a number or a time. An `msgctxt` line says where a text is used.

`templates/` holds the texts in English. After changing texts in the source, run `po/update.sh`. It updates the
templates and all translations. Entries marked `fuzzy` then need another look, because their English text changed.
