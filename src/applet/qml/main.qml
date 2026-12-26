// SPDX-License-Identifier: GPL-2.0-or-later
pragma ComponentBehavior: Bound

import QtQuick
import org.kde.kcmutils as KCM
import org.kde.kirigami as Kirigami
import org.kde.plasma.core as PlasmaCore
import org.kde.plasma.plasmoid

PlasmoidItem {
    id: root

    property bool showReport: false
    property bool showUpgrade: false

    switchWidth: Kirigami.Units.gridUnit * 10
    switchHeight: Kirigami.Units.gridUnit * 10

    toolTipMainText: updateClient.available ? updateClient.title : Plasmoid.title
    toolTipSubText: updateClient.details

    // Never passive: that would hide the icon behind the arrow.
    Plasmoid.status: PlasmaCore.Types.ActiveStatus

    compactRepresentation: MouseArea {
        property bool wasExpanded: false

        hoverEnabled: true
        onPressed: wasExpanded = root.expanded
        onClicked: root.expanded = !wasExpanded

        // Drawn in the panel's text color, like the icons around it.
        Kirigami.Icon {
            anchors.fill: parent
            active: parent.containsMouse
            source: updateClient.icon(updateClient.state, Kirigami.Theme.textColor)
        }
    }

    fullRepresentation: UpdatesView {
        client: updateClient
        showReport: root.showReport && updateClient.failureReport.length > 0
        onSettingsRequested: configureAction.trigger()
        onReportRequested: show => root.showReport = show
        showUpgrade: root.showUpgrade && !root.showReport && updateClient.newVersion.length > 0
        onUpgradeRequested: show => root.showUpgrade = show
    }

    UpdateClient {
        id: updateClient

        onShowRequested: {
            root.showReport = false;
            root.showUpgrade = false;
            root.expanded = true;
        }
    }

    PlasmaCore.Action {
        id: configureAction

        icon.name: "configure"
        text: i18nc("@action:inmenu %1 is the name of this widget", "Configure %1…", Plasmoid.title)
        onTriggered: KCM.KCMLauncher.openSystemSettings("kcm_upsy")
    }

    Plasmoid.contextualActions: [
        PlasmaCore.Action {
            icon.name: "view-refresh"
            text: i18nc("@action:inmenu", "Check for Updates")
            enabled: updateClient.available && !updateClient.busy && updateClient.state !== "Disabled"
            onTriggered: updateClient.check()
        },
        PlasmaCore.Action {
            icon.name: "media-playback-pause"
            text: i18nc("@action:inmenu", "Pause Updates for a Week")
            // What is scheduled is installed anyway.
            visible: updateClient.state !== "Paused" && updateClient.state !== "Disabled" && !updateClient.scheduled
            enabled: updateClient.available
            onTriggered: updateClient.pause(7)
        },
        PlasmaCore.Action {
            icon.name: "media-playback-start"
            text: i18nc("@action:inmenu", "Resume Updates")
            visible: updateClient.state === "Paused"
            onTriggered: updateClient.resume()
        },
        PlasmaCore.Action {
            icon.name: "view-list-text"
            text: i18nc("@action:inmenu", "Show the Last Problem")
            visible: updateClient.failureReport.length > 0
            onTriggered: {
                root.showReport = true;
                root.expanded = true;
            }
        }
    ]

    // One entry for everything the demo can pretend.
    Instantiator {
        model: updateClient.demoActions
        delegate: PlasmaCore.Action {
            required property int index
            required property string modelData

            text: modelData
            enabled: !updateClient.busy
            onTriggered: updateClient.runDemo(index)
        }
        onObjectAdded: (index, object) => Plasmoid.contextualActions.push(object)
        onObjectRemoved: (index, object) => {
            Plasmoid.contextualActions = Array.from(Plasmoid.contextualActions).filter(action => action !== object);
        }
    }

    Component.onCompleted: Plasmoid.setInternalAction("configure", configureAction)
}
