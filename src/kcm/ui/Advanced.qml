// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kcmutils as KCM
import org.kde.kirigami as Kirigami
import org.upsy.kcm

KCM.SimpleKCM {
    id: root

    readonly property bool whenAway: kcm.settings.insistence === UpdaterSettings.WhenAway
    readonly property bool deadline: kcm.settings.insistence === UpdaterSettings.Deadline

    title: i18nc("@title:window", "Advanced")

    component HourBox: SettingSpinBox {
        applies: root.whenAway
        from: 0
        to: 23
        wrap: true
        textFromValue: value => new Date(2000, 0, 1, value).toLocaleTimeString(Qt.locale(), Locale.ShortFormat)
        editable: false
    }

    Kirigami.FormLayout {
        QQC2.TextField {
            Kirigami.FormData.label: i18nc("@label:textbox", "Smart mode also waits for a restart with:")
            Layout.preferredWidth: Kirigami.Units.gridUnit * 18
            visible: kcm.canBeSmart
            placeholderText: i18nc("@info:placeholder", "For example: libreoffice*, docker-ce")
            text: kcm.settings.restartPackages.join(", ")
            onTextEdited: kcm.settings.restartPackages = text.split(/[\s,]+/).filter(name => name.length > 0)

            KCM.SettingStateBinding {
                configObject: kcm.settings
                settingName: "restartPackages"
                extraEnabledConditions: kcm.settings.installMode === UpdaterSettings.Smart
            }
        }
        QQC2.Label {
            visible: kcm.canBeSmart
            enabled: kcm.settings.installMode === UpdaterSettings.Smart
            Layout.maximumWidth: Kirigami.Units.gridUnit * 22
            text: i18nc("@info", "The kernel, graphics drivers, Plasma and other system packages always wait.")
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            font: Kirigami.Theme.smallFont
        }

        Item {
            visible: kcm.canBeSmart
            Kirigami.FormData.isSection: true
        }

        SettingCheckBox {
            Kirigami.FormData.label: i18nc("@label", "Security updates:")
            text: i18nc("@option:check", "Check for them every day")
            setting: "dailySecurityChecks"
            applies: kcm.settings.checkIntervalHours > 24
        }
        SettingCheckBox {
            Kirigami.FormData.label: i18nc("@label", "New versions of the system:")
            text: i18nc("@option:check", "Tell me when one is out")
            setting: "announceReleases"
        }

        Item {
            Kirigami.FormData.isSection: true
        }

        SettingSpinBox {
            Kirigami.FormData.label: i18nc("@label:spinbox", "I am away after:")
            setting: "awayMinutes"
            applies: root.whenAway
            from: 5
            to: 480
            stepSize: 5
            textFromValue: value => i18ncp("@item:valuesuffix", "%1 minute", "%1 minutes", value)
            valueFromText: text => parseInt(text)
        }
        RowLayout {
            Kirigami.FormData.label: i18nc("@label:spinbox", "Never restart by itself between:")
            enabled: root.whenAway
            spacing: Kirigami.Units.smallSpacing

            HourBox {
                setting: "activeFromHour"
            }
            QQC2.Label {
                text: i18nc("@label between … and …", "and")
            }
            HourBox {
                setting: "activeToHour"
            }
        }
        SettingSpinBox {
            Kirigami.FormData.label: i18nc("@label:spinbox", "Put off a deadline up to:")
            setting: "snoozes"
            applies: root.deadline
            from: 0
            to: 20
            textFromValue: value => i18ncp("@item:valuesuffix", "%1 time", "%1 times", value)
            valueFromText: text => parseInt(text)
        }

        Item {
            Kirigami.FormData.isSection: true
        }

        SettingCheckBox {
            Kirigami.FormData.label: i18nc("@label", "Experimental:")
            text: i18nc("@option:check", "Install with one restart instead of two")
            setting: "singleRestart"
            visible: kcm.canRestartOnce
            applies: kcm.settings.installMode !== UpdaterSettings.RightAway
        }
    }
}
