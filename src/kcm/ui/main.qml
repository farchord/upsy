// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kcmutils as KCM
import org.kde.kirigami as Kirigami
import org.upsy.kcm

KCM.SimpleKCM {
    id: root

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

    /// A choice with an explanation below it.
    component ExplainedRadio: ColumnLayout {
        id: choice

        required property string setting
        required property var value
        required property QQC2.ButtonGroup group
        required property string text
        required property string explanation
        property bool applies: true
        property alias checked: radio.checked

        Layout.fillWidth: true
        spacing: 0

        SettingRadio {
            id: radio

            Layout.fillWidth: true
            QQC2.ButtonGroup.group: choice.group
            setting: choice.setting
            value: choice.value
            applies: choice.applies
            text: choice.text
            Accessible.description: choice.explanation
        }
        Explanation {
            Layout.leftMargin: radio.indicator.width + radio.spacing
            enabled: radio.enabled
            text: choice.explanation
        }
    }
    component Explanation: QQC2.Label {
        Layout.fillWidth: true
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
        font: Kirigami.Theme.smallFont
        opacity: 0.8
    }

    // What the program does here if it can do no more than tell about updates.
    readonly property int mode: kcm.canInstallDuringRestart ? kcm.settings.mode : UpdaterSettings.Passive

    // In the middle of the page like other settings, and lines that stay readable.
    ColumnLayout {
        ColumnLayout {
            Layout.alignment: Qt.AlignHCenter
            Layout.fillWidth: true
            Layout.maximumWidth: Kirigami.Units.gridUnit * 32
            spacing: Kirigami.Units.largeSpacing

            ColumnLayout {
                spacing: 0

                SettingCheckBox {
                    id: enabledBox

                    text: i18nc("@option:check", "Enabled")
                    setting: "enabled"
                }
                Explanation {
                    Layout.leftMargin: enabledBox.indicator.width + enabledBox.spacing
                    text: i18nc("@info %1 is the name of the program", "Let %1 look after system updates.", kcm.programName)
                }
            }

            Kirigami.Separator {
                Layout.fillWidth: true
            }

            ColumnLayout {
                enabled: kcm.settings.enabled
                spacing: Kirigami.Units.largeSpacing

                QQC2.ButtonGroup {
                    id: modeGroup
                }
                QQC2.ButtonGroup {
                    id: installGroup
                }

                Kirigami.Heading {
                    level: 3
                    text: i18nc("@title:group %1 is the name of the program", "How should %1 behave?", kcm.programName)
                }
                Explanation {
                    visible: !kcm.canInstallDuringRestart
                    text: i18nc("@info %1 is the name of the program", "This system cannot install updates during a restart, so %1 can only tell you about them.", kcm.programName)
                }
                ExplainedRadio {
                    text: i18nc("@option:radio How should the program behave?", "Passive")
                    explanation: i18nc("@info", "Only notifies you. You choose when to download, and when to restart and install.")
                    group: modeGroup
                    setting: "mode"
                    value: UpdaterSettings.Passive
                    checked: root.mode === value
                }
                ExplainedRadio {
                    text: i18nc("@option:radio How should the program behave?", "Automatic (default)")
                    explanation: i18nc("@info", "Downloads updates by itself and tells you when they are ready. They install the next time you restart.")
                    group: modeGroup
                    setting: "mode"
                    value: UpdaterSettings.Automatic
                    applies: kcm.canInstallDuringRestart
                    checked: root.mode === value
                }
                ExplainedRadio {
                    text: i18nc("@option:radio How should the program behave?", "Forceful")
                    explanation: i18nc("@info", "Like Automatic, but also restarts the computer by itself, after a 5-minute countdown. Unsaved work can be lost.")
                    group: modeGroup
                    setting: "mode"
                    value: UpdaterSettings.Forceful
                    applies: kcm.canInstallDuringRestart
                    checked: root.mode === value
                }

                QQC2.Button {
                    id: more

                    checkable: true
                    icon.name: "settings-configure"
                    text: i18nc("@action:button", "Additional Settings…")
                }
                QQC2.Frame {
                    Layout.fillWidth: true
                    visible: more.checked

                    contentItem: ColumnLayout {
                        spacing: Kirigami.Units.largeSpacing

                        Kirigami.Heading {
                            level: 4
                            text: {
                                switch (root.mode) {
                                case UpdaterSettings.Passive:
                                    return i18nc("@title:group", "Passive mode");
                                case UpdaterSettings.Forceful:
                                    return i18nc("@title:group", "Forceful mode");
                                default:
                                    return i18nc("@title:group", "Automatic mode");
                                }
                            }
                        }
                        RowLayout {
                            spacing: Kirigami.Units.smallSpacing

                            QQC2.Label {
                                text: i18nc("@label:listbox", "Check for updates:")
                            }
                            SettingComboBox {
                                setting: "checkFrequency"
                                choices: [
                                    {value: UpdaterSettings.EachRestart, text: i18nc("@item:inlistbox Check for updates:", "Upon each reboot")},
                                    {value: UpdaterSettings.Daily, text: i18nc("@item:inlistbox Check for updates:", "Daily")},
                                    {value: UpdaterSettings.Weekly, text: i18nc("@item:inlistbox Check for updates:", "Weekly")},
                                    {value: UpdaterSettings.Monthly, text: i18nc("@item:inlistbox Check for updates:", "Monthly")}
                                ]
                            }
                        }
                        ColumnLayout {
                            visible: root.mode === UpdaterSettings.Forceful
                            spacing: Kirigami.Units.smallSpacing

                            QQC2.ButtonGroup {
                                id: conditionGroup
                            }
                            QQC2.Label {
                                text: i18nc("@label", "When an update is ready, restart automatically:")
                            }
                            RowLayout {
                                spacing: Kirigami.Units.smallSpacing

                                SettingRadio {
                                    QQC2.ButtonGroup.group: conditionGroup
                                    text: i18nc("@option:radio … N minutes", "When the session has been locked for")
                                    setting: "restartCondition"
                                    value: UpdaterSettings.WhenLocked
                                }
                                SettingSpinBox {
                                    setting: "lockedMinutes"
                                    applies: kcm.settings.restartCondition === UpdaterSettings.WhenLocked
                                    from: 1
                                    to: 1440
                                    textFromValue: value => i18ncp("@item:valuesuffix", "%1 minute", "%1 minutes", value)
                                    valueFromText: text => parseInt(text)
                                }
                            }
                            RowLayout {
                                spacing: Kirigami.Units.smallSpacing

                                SettingRadio {
                                    QQC2.ButtonGroup.group: conditionGroup
                                    text: i18nc("@option:radio … N minutes or hours", "After the update has been ready for")
                                    setting: "restartCondition"
                                    value: UpdaterSettings.WhenReady
                                }
                                SettingSpinBox {
                                    setting: "readyAmount"
                                    applies: kcm.settings.restartCondition === UpdaterSettings.WhenReady
                                    from: 1
                                    to: 999
                                }
                                SettingComboBox {
                                    setting: "readyUnit"
                                    applies: kcm.settings.restartCondition === UpdaterSettings.WhenReady
                                    choices: [
                                        {value: UpdaterSettings.Minutes, text: i18nc("@item:inlistbox ready for N …", "minutes")},
                                        {value: UpdaterSettings.Hours, text: i18nc("@item:inlistbox ready for N …", "hours")}
                                    ]
                                }
                            }
                            Explanation {
                                text: i18nc("@info", "You can postpone the countdown by an hour, up to three times. It starts over if you unlock the screen meanwhile.")
                            }
                        }
                        SettingCheckBox {
                            text: i18nc("@option:check", "Tell me when a new version of the system is out")
                            setting: "announceReleases"
                        }
                    }
                }

                Kirigami.Separator {
                    Layout.fillWidth: true
                    visible: installHeading.visible
                }
                Kirigami.Heading {
                    id: installHeading

                    visible: kcm.canRestartOnce
                    level: 3
                    text: i18nc("@title:group", "How should updates be installed?")
                }
                ExplainedRadio {
                    visible: installHeading.visible
                    text: i18nc("@option:radio How should updates be installed?", "Two reboots")
                    explanation: i18nc("@info", "The standard way. Restarts, installs the updates, then restarts into the updated system.")
                    group: installGroup
                    setting: "singleRestart"
                    value: false
                }
                ExplainedRadio {
                    visible: installHeading.visible
                    text: i18nc("@option:radio How should updates be installed?", "One reboot (experimental)")
                    explanation: i18nc("@info %1 is the name of the program", "Saves one restart when you use %1's own button. Other restarts still take two. On some computers the screen looks frozen while the updates install, which can take several minutes. Do not switch the computer off; it restarts by itself.", kcm.programName)
                    group: installGroup
                    setting: "singleRestart"
                    value: true
                }
            }
        }
    }
}
