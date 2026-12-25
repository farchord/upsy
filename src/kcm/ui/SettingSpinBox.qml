// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick
import QtQuick.Controls as QQC2
import org.kde.kcmutils as KCM

QQC2.SpinBox {
    id: box

    required property string setting
    property bool applies: true

    value: kcm.settings[setting]
    onValueModified: {
        kcm.settings[setting] = value;
        value = Qt.binding(() => kcm.settings[setting]);
    }

    KCM.SettingStateBinding {
        configObject: kcm.settings
        settingName: box.setting
        extraEnabledConditions: box.applies
    }
}
