#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-or-later
#
# Collects the texts from the source into po/templates/, and brings the
# translations in po/<language>/ up to date with them.
#
#   po/update.sh        after changing texts
#   po/update.sh fr     also starts a French translation
set -eu
cd "$(dirname "$0")/.."

# Usage: extract <domain> <file with names of settings and descriptions> <source files...>
extract() {
    pot="po/templates/$1.pot"
    metadata="$2"
    shift 2
    common="--from-code=UTF-8 --add-comments=i18n --package-name=Upsy --copyright-holder=Upsy-contributors --force-po"
    keywords="-ki18n:1 -ki18nc:1c,2 -ki18np:1,2 -ki18ncp:1c,2,3 -kki18n:1 -kki18nc:1c,2 -ktr:1"
    rm -f "$pot"
    # shellcheck disable=SC2086
    {
        printf '%s\n' "$@" | grep -v '\.qml$' | xgettext $common --language=C++ --kde -k $keywords --files-from=- --output="$pot"
        if printf '%s\n' "$@" | grep -q '\.qml$'; then
            printf '%s\n' "$@" | grep '\.qml$' | xgettext $common --language=JavaScript -k $keywords --files-from=- --join-existing --output="$pot"
        fi
        case "$metadata" in
        *.json.in) # the same entries as in cmake/TranslateMetadata.cmake
            sed -nE 's/^ *"(Description|X-KDE-Keywords)": (".*"),?$/i18n(\2);/p' "$metadata" \
                | xgettext $common --language=C++ --kde -k $keywords --join-existing --output="$pot" - ;;
        *)
            xgettext $common --language=Desktop -k -kName --join-existing --output="$pot" "$metadata" ;;
        esac
    }
    sed -i -e 's/charset=CHARSET/charset=UTF-8/' -e 's/^#: .*standard input.*/#: '"$(echo "$metadata" | sed 's,/,\\/,g')"'/' "$pot"
}

extract upsy src/daemon/upsy.notifyrc.in $(find src/core src/daemon -name '*.cpp' | LC_ALL=C sort)
extract plasma_applet_org.upsy src/applet/metadata.json.in $(find src/applet -name '*.cpp' -o -name '*.qml' | LC_ALL=C sort)
extract kcm_upsy src/kcm/kcm_upsy.json.in $(find src/kcm -name '*.cpp' -o -name '*.qml' | LC_ALL=C sort)

for language in "$@"; do
    mkdir -p "po/$language"
    for pot in po/templates/*.pot; do
        po="po/$language/$(basename "$pot" .pot).po"
        [ -e "$po" ] || msginit --no-translator --locale="$language.UTF-8" --input="$pot" --output-file="$po"
    done
done
for po in po/*/*.po; do
    [ -e "$po" ] || continue # no translations yet
    msgmerge --quiet --update --backup=none "$po" "po/templates/$(basename "$po" .po).pot"
done
