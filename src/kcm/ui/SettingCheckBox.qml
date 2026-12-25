// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick
import QtQuick.Controls as QQC2
import org.kde.kcmutils as KCM

QQC2.CheckBox {
    id: box

    required property string setting
    property bool applies: true

    checked: kcm.settings[setting]
    onToggled: kcm.settings[setting] = checked

    KCM.SettingStateBinding {
        configObject: kcm.settings
        settingName: box.setting
        extraEnabledConditions: box.applies
    }
}
