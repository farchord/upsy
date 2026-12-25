// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kcmutils as KCM
import org.kde.kirigami as Kirigami
import org.upsy.kcm

KCM.SimpleKCM {
    id: root

    readonly property var presets: [24, 24 * 7, 24 * 30]

    implicitWidth: Kirigami.Units.gridUnit * 38
    implicitHeight: Kirigami.Units.gridUnit * 28

    header: Kirigami.InlineMessage {
        position: Kirigami.InlineMessage.Header
        visible: kcm.discoverInstalls || kcm.discoverNotifies
        type: kcm.discoverInstalls ? Kirigami.MessageType.Warning : Kirigami.MessageType.Information
        text: kcm.discoverInstalls
            ? i18nc("@info", "Discover is also set to update automatically. It can then schedule updates for the next restart without asking you here. Set Discover to update manually to avoid that.")
            : i18nc("@info", "Discover will also notify you about updates. To avoid hearing about them twice, set its notification frequency to Never.")
        actions: Kirigami.Action {
            icon.name: "configure"
            text: i18nc("@action:button", "Open Discover's Settings")
            onTriggered: KCM.KCMLauncher.openSystemSettings("kcm_updates")
        }
    }

    Kirigami.FormLayout {
        QQC2.ButtonGroup {
            id: modeGroup
        }
        SettingRadio {
            Kirigami.FormData.label: i18nc("@label", "Install updates:")
            QQC2.ButtonGroup.group: modeGroup
            text: i18nc("@option:radio Install updates:", "During a restart")
            setting: "installMode"
            value: UpdaterSettings.OnRestart
            visible: kcm.canInstallDuringRestart
            // Also what the program does if the smart choice is not possible.
            checked: kcm.settings.installMode === value || (kcm.settings.installMode === UpdaterSettings.Smart && !kcm.canBeSmart)
        }
        SettingRadio {
            QQC2.ButtonGroup.group: modeGroup
            text: i18nc("@option:radio Install updates:", "Smart: during a restart only if system packages change")
            setting: "installMode"
            value: UpdaterSettings.Smart
            visible: kcm.canBeSmart
        }
        SettingRadio {
            // The first choice that is shown carries the label.
            Kirigami.FormData.label: kcm.canInstallDuringRestart ? "" : i18nc("@label", "Install updates:")
            QQC2.ButtonGroup.group: modeGroup
            text: i18nc("@option:radio Install updates:", "While the computer is running")
            setting: "installMode"
            value: UpdaterSettings.RightAway
            checked: kcm.settings.installMode === value || !kcm.canInstallDuringRestart
        }
        QQC2.Label {
            Layout.maximumWidth: Kirigami.Units.gridUnit * 22
            visible: !kcm.canBeSmart
            text: kcm.canInstallDuringRestart
                ? i18nc("@info", "The package manager of this system does not say which updates need a restart, so there is no choice that depends on it.")
                : i18nc("@info", "This system cannot install updates during a restart.")
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            font: Kirigami.Theme.smallFont
        }

        Item {
            Kirigami.FormData.isSection: true
        }

        QQC2.ButtonGroup {
            id: insistenceGroup
        }
        SettingRadio {
            Kirigami.FormData.label: i18nc("@label", "When updates wait for me:")
            QQC2.ButtonGroup.group: insistenceGroup
            text: i18nc("@option:radio When updates wait for me:", "Only show it in the system tray")
            setting: "insistence"
            value: UpdaterSettings.Quiet
        }
        SettingRadio {
            QQC2.ButtonGroup.group: insistenceGroup
            text: i18nc("@option:radio When updates wait for me:", "Remind me, more often as time passes")
            setting: "insistence"
            value: UpdaterSettings.Remind
        }
        SettingRadio {
            QQC2.ButtonGroup.group: insistenceGroup
            text: i18nc("@option:radio When updates wait for me:", "Also update and restart while I am away")
            setting: "insistence"
            value: UpdaterSettings.WhenAway
        }
        RowLayout {
            spacing: Kirigami.Units.smallSpacing

            SettingRadio {
                QQC2.ButtonGroup.group: insistenceGroup
                text: i18nc("@option:radio When updates wait for me: … N days", "Also update and restart after")
                setting: "insistence"
                value: UpdaterSettings.Deadline
            }
            SettingSpinBox {
                setting: "deadlineDays"
                applies: kcm.settings.insistence === UpdaterSettings.Deadline
                from: 1
                to: 60
                textFromValue: value => i18ncp("@item:valuesuffix", "%1 day", "%1 days", value)
                valueFromText: text => parseInt(text)
            }
        }
        Kirigami.InlineMessage {
            Layout.fillWidth: true
            Layout.maximumWidth: Kirigami.Units.gridUnit * 26
            visible: kcm.settings.insistence === UpdaterSettings.WhenAway || kcm.settings.insistence === UpdaterSettings.Deadline
            type: Kirigami.MessageType.Warning
            text: i18nc("@info", "Work that is not saved can be lost when the computer restarts by itself. There is always a countdown first.")
        }

        Item {
            Kirigami.FormData.isSection: true
        }

        QQC2.ComboBox {
            id: interval

            // Stays on Custom while the user passes a preset in the box below.
            property bool custom: false
            readonly property int preset: root.presets.indexOf(kcm.settings.checkIntervalHours)

            Kirigami.FormData.label: i18nc("@label", "Check for updates:")
            model: [
                i18nc("@item:inlistbox", "Daily"),
                i18nc("@item:inlistbox", "Weekly"),
                i18nc("@item:inlistbox", "Monthly"),
                i18nc("@item:inlistbox", "Custom")
            ]
            currentIndex: custom || preset < 0 ? 3 : preset
            onActivated: index => {
                custom = index === 3;
                if (!custom) {
                    kcm.settings.checkIntervalHours = root.presets[index];
                }
                currentIndex = Qt.binding(() => custom || preset < 0 ? 3 : preset);
            }

            KCM.SettingStateBinding {
                configObject: kcm.settings
                settingName: "checkIntervalHours"
            }
        }
        RowLayout {
            visible: interval.currentIndex === 3

            QQC2.Label {
                text: i18nc("@label:spinbox Every … hours", "Every")
            }
            QQC2.SpinBox {
                from: 1
                to: 24 * 90
                value: kcm.settings.checkIntervalHours
                onValueModified: kcm.settings.checkIntervalHours = value

                KCM.SettingStateBinding {
                    configObject: kcm.settings
                    settingName: "checkIntervalHours"
                }
            }
            QQC2.Label {
                text: i18nc("@label Every … hours", "hours")
            }
        }

        SettingCheckBox {
            text: i18nc("@option:check", "Download without asking")
            setting: "autoDownload"
            visible: kcm.canInstallDuringRestart
            // Installing right away downloads as part of the install.
            applies: kcm.settings.installMode !== UpdaterSettings.RightAway
        }

        Item {
            Kirigami.FormData.isSection: true
        }

        QQC2.Button {
            icon.name: "settings-configure"
            text: i18nc("@action:button", "Advanced…")
            onClicked: kcm.push("Advanced.qml")
        }
    }
}
