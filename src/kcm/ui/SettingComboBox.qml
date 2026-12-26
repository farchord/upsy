// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick
import QtQuick.Controls as QQC2
import org.kde.kcmutils as KCM

/// A list for a setting with a fixed set of choices.
QQC2.ComboBox {
    id: box

    required property string setting
    /// Objects with "value" and "text".
    required property var choices
    property bool applies: true

    model: choices
    textRole: "text"
    valueRole: "value"
    currentIndex: choices.findIndex(choice => choice.value === kcm.settings[setting])
    onActivated: index => {
        kcm.settings[setting] = choices[index].value;
        currentIndex = Qt.binding(() => choices.findIndex(choice => choice.value === kcm.settings[setting]));
    }

    KCM.SettingStateBinding {
        configObject: kcm.settings
        settingName: box.setting
        extraEnabledConditions: box.applies
    }
}
