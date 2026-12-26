// SPDX-License-Identifier: GPL-2.0-or-later
pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import org.kde.plasma.components as PlasmaComponents
import org.kde.plasma.extras as PlasmaExtras
import org.kde.plasma.plasmoid

PlasmaExtras.Representation {
    id: view

    required property UpdateClient client
    /// Shows all about the last failure instead of the updates.
    required property bool showReport

    /// Shows what to know before upgrading the system.
    required property bool showUpgrade

    signal reportRequested(show: bool)
    signal upgradeRequested(show: bool)

    readonly property bool canInstallOffline: client.state === "RestartToInstall"
    // Nothing to do and nothing to list: say so in the middle instead.
    readonly property bool resting: !showReport && !showUpgrade && (!client.available
        || (!client.busy && list.count === 0 && (client.state === "UpToDate" || client.state === "Paused")))

    // The updates whose description is open. Kept here because the list forgets rows that scroll away.
    property var openRows: ({})

    function toggleRow(key: string) {
        openRows = Object.assign({}, openRows, {[key]: !openRows[key]});
    }

    Layout.minimumWidth: Kirigami.Units.gridUnit * 18
    Layout.minimumHeight: Kirigami.Units.gridUnit * 16
    Layout.preferredWidth: Kirigami.Units.gridUnit * 24
    Layout.preferredHeight: Kirigami.Units.gridUnit * 24
    collapseMarginsHint: true

    header: PlasmaExtras.PlasmoidHeading {
        visible: !view.resting

        contentItem: ColumnLayout {
            spacing: Kirigami.Units.smallSpacing

            RowLayout {
                Layout.margins: Kirigami.Units.smallSpacing
                spacing: Kirigami.Units.largeSpacing

                Kirigami.Icon {
                    Layout.preferredWidth: Kirigami.Units.iconSizes.large
                    Layout.preferredHeight: Kirigami.Units.iconSizes.large
                    Layout.alignment: Qt.AlignTop
                    source: view.client.icon(view.client.state, Kirigami.Theme.textColor)
                }
                ColumnLayout {
                    spacing: 0

                    Kirigami.Heading {
                        Layout.fillWidth: true
                        level: 3
                        text: view.showUpgrade ? i18nc("@title %1 is a system and its version", "Upgrade to %1", view.client.newVersionName) : view.client.title
                        textFormat: Text.PlainText
                        wrapMode: Text.Wrap
                    }
                    PlasmaComponents.Label {
                        Layout.fillWidth: true
                        visible: text.length > 0 && !view.showUpgrade
                        text: view.client.details
                        textFormat: Text.PlainText
                        wrapMode: Text.Wrap
                    }
                }
            }
            PlasmaComponents.ProgressBar {
                Layout.fillWidth: true
                Layout.margins: Kirigami.Units.smallSpacing
                visible: view.client.busy
                indeterminate: view.client.checking || view.client.progress === 0
                to: 100
                value: view.client.progress
            }
            RowLayout {
                id: countdown

                property real now: 0
                readonly property int seconds: Math.max(0, Math.round((view.client.restartAt - now) / 1000))

                Layout.margins: Kirigami.Units.smallSpacing
                spacing: Kirigami.Units.smallSpacing
                visible: view.client.restartAt > 0

                Timer {
                    interval: 1000
                    repeat: true
                    running: countdown.visible
                    triggeredOnStart: true
                    onTriggered: countdown.now = Date.now()
                }
                Kirigami.Icon {
                    Layout.preferredWidth: Kirigami.Units.iconSizes.small
                    Layout.preferredHeight: Kirigami.Units.iconSizes.small
                    source: "data-warning"
                }
                PlasmaComponents.Label {
                    Layout.fillWidth: true
                    text: {
                        const time = Math.floor(countdown.seconds / 60) + ":" + String(countdown.seconds % 60).padStart(2, "0");
                        return view.client.state === "UpdatesAvailable"
                            ? i18nc("@info %1 is minutes and seconds", "Installing by itself in %1.", time)
                            : i18nc("@info %1 is minutes and seconds", "Restarting by itself in %1. Please save your work.", time);
                    }
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                }
                PlasmaComponents.Button {
                    visible: view.client.snoozesLeft > 0
                    text: i18ncp("@action:button", "Later (once more)", "Later (%1 times left)", view.client.snoozesLeft)
                    onClicked: view.client.snooze()
                }
            }
            Flow {
                Layout.fillWidth: true
                Layout.margins: Kirigami.Units.smallSpacing
                spacing: Kirigami.Units.smallSpacing
                visible: view.showReport

                PlasmaComponents.Button {
                    icon.name: "go-previous"
                    text: i18nc("@action:button", "Back")
                    onClicked: view.reportRequested(false)
                }
                PlasmaComponents.Button {
                    icon.name: "edit-copy"
                    text: i18nc("@action:button", "Copy Everything")
                    onClicked: {
                        report.selectAll();
                        report.copy();
                        report.deselect();
                    }
                }
            }
            Flow {
                Layout.fillWidth: true
                Layout.margins: Kirigami.Units.smallSpacing
                spacing: Kirigami.Units.smallSpacing
                visible: view.showUpgrade

                PlasmaComponents.Button {
                    icon.name: "go-previous"
                    text: i18nc("@action:button", "Back")
                    onClicked: view.upgradeRequested(false)
                }
                PlasmaComponents.Button {
                    enabled: view.client.readyToUpgradeSystem
                    icon.name: "download"
                    text: i18nc("@action:button %1 is a system and its version", "Download %1", view.client.newVersionName)
                    onClicked: {
                        view.client.downloadUpgrade();
                        view.upgradeRequested(false);
                    }
                }
            }
            Flow {
                Layout.fillWidth: true
                Layout.margins: Kirigami.Units.smallSpacing
                spacing: Kirigami.Units.smallSpacing
                visible: !view.client.busy && !view.showReport && !view.showUpgrade

                PlasmaComponents.Button {
                    visible: view.client.state === "RestartToUpgrade"
                    icon.name: "system-reboot-update"
                    text: i18nc("@action:button", "Restart and Upgrade…")
                    onClicked: view.client.upgradeAndRestart()
                }
                PlasmaComponents.Button {
                    visible: view.client.state === "RestartToUpgrade"
                    icon.name: "dialog-cancel"
                    text: i18nc("@action:button", "Cancel Upgrade")
                    onClicked: view.client.cancelUpgrade()
                }
                PlasmaComponents.Button {
                    visible: view.canInstallOffline
                    icon.name: "system-reboot-update"
                    text: i18nc("@action:button", "Update and Restart…")
                    onClicked: view.client.updateAndRestart()
                }
                PlasmaComponents.Button {
                    visible: view.canInstallOffline
                    icon.name: "system-shutdown-update"
                    text: i18nc("@action:button", "Update and Shut Down…")
                    onClicked: view.client.updateAndPowerOff()
                }
                PlasmaComponents.Button {
                    visible: view.client.scheduled
                    text: i18nc("@action:button", "Not This Time")
                    onClicked: view.client.cancelInstallAtNextRestart()
                }
                PlasmaComponents.Button {
                    visible: view.client.state === "RestartToFinish"
                    icon.name: "system-reboot"
                    text: i18nc("@action:button", "Restart…")
                    onClicked: view.client.restart()
                }
                PlasmaComponents.Button {
                    visible: view.client.state === "UpdatesAvailable" && view.client.canInstallDuringRestart
                    icon.name: "download"
                    text: i18nc("@action:button", "Download, Install on Restart")
                    onClicked: view.client.download()
                }
                PlasmaComponents.Button {
                    visible: view.client.state === "UpdatesAvailable"
                    icon.name: "run-install"
                    text: i18nc("@action:button", "Install Now")
                    onClicked: view.client.installNow()
                }
                PlasmaComponents.Button {
                    visible: view.client.logOutNeeded
                    icon.name: "system-log-out"
                    text: i18nc("@action:button", "Log Out…")
                    onClicked: view.client.logOut()
                }
                PlasmaComponents.Button {
                    visible: view.client.state === "AppsNeedRestart"
                    text: i18nc("@action:button", "Dismiss")
                    onClicked: view.client.dismiss()
                }
                PlasmaComponents.Button {
                    visible: view.client.state === "Error" && view.client.failureReport.length > 0
                    icon.name: "view-list-text"
                    text: i18nc("@action:button", "Show Details")
                    onClicked: view.reportRequested(true)
                }
                PlasmaComponents.Button {
                    visible: view.client.state === "Error"
                    icon.name: "view-refresh"
                    text: i18nc("@action:button", "Check Again")
                    onClicked: view.client.check()
                }
            }
        }
    }

    PlasmaComponents.ScrollView {
        anchors.fill: parent
        visible: view.showReport

        PlasmaComponents.TextArea {
            id: report

            readOnly: true
            text: view.client.failureReport
            textFormat: TextEdit.PlainText
            wrapMode: TextEdit.Wrap
            font: Kirigami.Theme.smallFont
        }
    }

    PlasmaComponents.ScrollView {
        id: upgradePage

        anchors.fill: parent
        visible: view.showUpgrade
        PlasmaComponents.ScrollBar.horizontal.policy: PlasmaComponents.ScrollBar.AlwaysOff

        contentItem: Flickable {
            clip: true
            contentHeight: upgradeText.implicitHeight + Kirigami.Units.largeSpacing * 2

            ColumnLayout {
                id: upgradeText

                component Paragraph: PlasmaComponents.Label {
                    Layout.fillWidth: true
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                }

                x: Kirigami.Units.largeSpacing
                y: Kirigami.Units.largeSpacing
                width: parent.width - Kirigami.Units.largeSpacing * 3
                spacing: Kirigami.Units.largeSpacing

                Paragraph {
                    text: i18nc("@info", "This replaces the whole system with its new version. Your files and settings stay, but make a backup first.")
                }
                Paragraph {
                    text: i18nc("@info", "It is downloaded while you keep working, which is often several gigabytes. An administrator's password is needed. Then you choose when to restart. The computer cannot be used while it installs, which can take an hour or more.")
                }
                Paragraph {
                    visible: view.client.repositories.length > 0
                    text: i18nc("@info", "Software from additional sources can stop the upgrade if it is not ready for the new version. Look through your sources:")
                }
                Paragraph {
                    visible: view.client.repositories.length > 0
                    text: view.client.repositories.map(name => "• " + name).join("\n")
                    font: Kirigami.Theme.smallFont
                }
            }
        }
    }

    footer: PlasmaExtras.PlasmoidHeading {
        position: PlasmaComponents.ToolBar.Footer
        visible: view.client.newVersion.length > 0 && !view.showReport && !view.showUpgrade

        contentItem: RowLayout {
            spacing: Kirigami.Units.smallSpacing

            ColumnLayout {
                Layout.fillWidth: true
                Layout.margins: Kirigami.Units.smallSpacing
                spacing: 0

                PlasmaComponents.Label {
                    Layout.fillWidth: true
                    text: i18nc("@info %1 is a system and its version", "%1 is available", view.client.newVersionName)
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                }
                PlasmaComponents.Label {
                    Layout.fillWidth: true
                    visible: text.length > 0
                    text: {
                        if (!view.client.canUpgradeSystem) {
                            return i18nc("@info", "Its website says how to upgrade.");
                        }
                        return view.client.readyToUpgradeSystem || view.client.busy ? "" : i18nc("@info", "Finish the ordinary updates first.");
                    }
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                    font: Kirigami.Theme.smallFont
                    opacity: 0.75
                }
            }
            PlasmaComponents.Button {
                visible: view.client.newVersionDetails.length > 0
                icon.name: "internet-services"
                text: i18nc("@action:button", "Website")
                onClicked: Qt.openUrlExternally(view.client.newVersionDetails)
            }
            PlasmaComponents.Button {
                visible: view.client.canUpgradeSystem
                enabled: view.client.readyToUpgradeSystem
                icon.name: "system-upgrade"
                text: i18nc("@action:button", "Upgrade…")
                onClicked: view.upgradeRequested(true)
            }
        }
    }

    PlasmaComponents.ScrollView {
        anchors.fill: parent
        visible: !view.showReport && !view.showUpgrade

        // Only vertical scrolling: names and versions are cut short instead.
        PlasmaComponents.ScrollBar.horizontal.policy: PlasmaComponents.ScrollBar.AlwaysOff

        contentItem: ListView {
            id: list

            clip: true
            model: view.client.updates
            topMargin: Kirigami.Units.smallSpacing
            bottomMargin: Kirigami.Units.smallSpacing

            delegate: ColumnLayout {
                id: row

                required property var modelData
                readonly property string key: modelData.name + "." + modelData.arch
                readonly property string description: modelData.description ?? ""
                readonly property bool open: view.openRows[key] ?? false

                width: ListView.view.width
                height: implicitHeight + Kirigami.Units.largeSpacing
                spacing: Kirigami.Units.smallSpacing

                RowLayout {
                    Layout.fillWidth: true
                    Layout.leftMargin: Kirigami.Units.largeSpacing
                    Layout.rightMargin: Kirigami.Units.largeSpacing * 2
                    spacing: Kirigami.Units.largeSpacing

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 0

                        PlasmaComponents.Label {
                            Layout.fillWidth: true
                            text: row.modelData.name
                            textFormat: Text.PlainText
                            elide: Text.ElideRight
                        }
                        PlasmaComponents.Label {
                            Layout.fillWidth: true
                            text: row.modelData.action === "Remove"
                                ? i18nc("@info", "Will be removed")
                                : row.modelData.version.replace(/^0:/, "")
                            textFormat: Text.PlainText
                            elide: Text.ElideRight
                            font: Kirigami.Theme.smallFont
                            opacity: 0.75
                        }
                    }
                    PlasmaComponents.ToolButton {
                        visible: row.description.length > 0
                        display: PlasmaComponents.AbstractButton.IconOnly
                        icon.name: row.open ? "arrow-up" : "arrow-down"
                        text: row.open ? i18nc("@action:button", "Hide Description") : i18nc("@action:button", "Show Description")
                        onClicked: view.toggleRow(row.key)

                        PlasmaComponents.ToolTip.text: text
                        PlasmaComponents.ToolTip.visible: hovered
                        PlasmaComponents.ToolTip.delay: Kirigami.Units.toolTipDelay
                    }
                }
                PlasmaComponents.Label {
                    Layout.fillWidth: true
                    Layout.leftMargin: Kirigami.Units.largeSpacing
                    Layout.rightMargin: Kirigami.Units.largeSpacing * 2
                    visible: row.open && row.description.length > 0
                    text: row.description
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                }
            }
        }
    }

    ColumnLayout {
        anchors.centerIn: parent
        width: parent.width - Kirigami.Units.gridUnit * 4
        spacing: Kirigami.Units.largeSpacing
        visible: view.resting

        Kirigami.Icon {
            Layout.alignment: Qt.AlignHCenter
            Layout.preferredWidth: Kirigami.Units.iconSizes.huge
            Layout.preferredHeight: Kirigami.Units.iconSizes.huge
            source: view.client.icon(view.client.state, Kirigami.Theme.textColor)
        }
        Kirigami.Heading {
            Layout.fillWidth: true
            horizontalAlignment: Text.AlignHCenter
            level: 2
            text: view.client.available ? view.client.title : i18nc("@info:status %1 is the name of the program", "%1 is not running", Plasmoid.title)
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
        }
        PlasmaComponents.Label {
            Layout.fillWidth: true
            horizontalAlignment: Text.AlignHCenter
            text: view.client.details
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
        }
        PlasmaComponents.Button {
            Layout.alignment: Qt.AlignHCenter
            icon.name: view.client.available && view.client.state !== "Paused" ? "view-refresh" : "media-playback-start"
            text: {
                if (!view.client.available) {
                    return i18nc("@action:button", "Start");
                }
                return view.client.state === "Paused" ? i18nc("@action:button", "Resume Updates") : i18nc("@action:button", "Check for Updates");
            }
            onClicked: {
                if (!view.client.available) {
                    view.client.start();
                } else if (view.client.state === "Paused") {
                    view.client.resume();
                } else {
                    view.client.check();
                }
            }
        }
    }
}
