// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick
import QtQuick.Controls as QQC2
import org.kde.kcmutils as KCM

/// One choice of a setting with a fixed set of them.
QQC2.RadioButton {
    id: radio

    required property string setting
    required property var value
    property bool applies: true

    checked: kcm.settings[setting] === value
    onToggled: kcm.settings[setting] = value

    KCM.SettingStateBinding {
        configObject: kcm.settings
        settingName: radio.setting
        extraEnabledConditions: radio.applies
    }
}
