import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

ApplicationWindow {
    id: win
    width: 980
    height: 720
    minimumWidth: 780
    minimumHeight: 560
    visible: true
    title: "M999"
    color: theme.background

    Material.theme: theme.light ? Material.Light : Material.Dark
    Material.accent: theme.accent
    Material.background: theme.background
    Material.foreground: theme.foreground

    readonly property bool rightToLeft: Qt.application.layoutDirection === Qt.RightToLeft
    readonly property color muted: theme.light ? Qt.darker(theme.colors.muted, 1.4) : Qt.lighter(theme.colors.muted, 1.6)
    readonly property color panel: theme.colors.lighter_background || Qt.lighter(theme.background, 1.15)
    readonly property bool ready: backend.state === "ready"
    // Which page the content shows: 0 DPI, 1 buttons, 2 sensor, 3 power.
    property int page: 0
    // A message about the last thing done, shown at the bottom for a while.
    property string toast: ""

    // Single-key shortcuts are off while a field or a popup has the keyboard.
    readonly property bool typing: (activeFocusItem && activeFocusItem.hasOwnProperty("cursorPosition"))
                                   || keyCapture.opened || picker.opened || colorPopup.opened || quitDialog.opened

    Shortcut { sequence: "1"; enabled: !win.typing; onActivated: win.page = 0 }
    Shortcut { sequence: "2"; enabled: !win.typing; onActivated: win.page = 1 }
    Shortcut { sequence: "3"; enabled: !win.typing; onActivated: win.page = 2 }
    Shortcut { sequence: "4"; enabled: !win.typing; onActivated: win.page = 3 }
    Shortcut { sequence: "Space"; enabled: !win.typing; onActivated: backend.apply() }
    Shortcut { sequence: "Ctrl+S"; onActivated: backend.apply() }
    Shortcut { sequences: [StandardKey.Undo]; enabled: !win.typing; onActivated: backend.revert() }
    Shortcut { sequence: "R"; enabled: !win.typing; onActivated: backend.reload() }
    Shortcut { sequence: "?"; enabled: !win.typing || help.opened; onActivated: help.opened ? help.close() : help.open() }
    Shortcut { sequence: "Q"; enabled: !win.typing; onActivated: win.quit() }

    function quit() {
        if (backend.dirty)
            quitDialog.open()
        else
            Qt.quit()
    }

    onClosing: close => {
        if (backend.dirty) {
            close.accepted = false
            quitDialog.open()
        }
    }

    Connections {
        target: backend
        function onRejected(reason) { win.toast = reason; toastTimer.restart() }
        function onSaved() { win.toast = qsTr("Saved to the mouse"); toastTimer.restart() }
    }
    Timer { id: toastTimer; interval: 3000; onTriggered: win.toast = "" }

    // What each function and button is called. The ids are the command
    // line's, so they stay in English there.
    function functionLabel(id) {
        switch (id) {
        case "left": return qsTr("Left click")
        case "right": return qsTr("Right click")
        case "middle": return qsTr("Middle click")
        case "back": return qsTr("Back")
        case "forward": return qsTr("Forward")
        case "dpi-up": return qsTr("DPI up")
        case "dpi-down": return qsTr("DPI down")
        case "dpi-cycle": return qsTr("DPI cycle")
        case "play-pause": return qsTr("Play or pause")
        case "stop": return qsTr("Stop")
        case "previous": return qsTr("Previous track")
        case "next": return qsTr("Next track")
        case "volume-down": return qsTr("Volume down")
        case "volume-up": return qsTr("Volume up")
        case "mute": return qsTr("Mute")
        case "media-player": return qsTr("Media player")
        case "browser-home": return qsTr("Browser home")
        case "browser-back": return qsTr("Browser back")
        case "browser-forward": return qsTr("Browser forward")
        case "browser-refresh": return qsTr("Browser refresh")
        case "browser-stop": return qsTr("Browser stop")
        case "browser-search": return qsTr("Browser search")
        case "browser-favorites": return qsTr("Browser favorites")
        case "file-manager": return qsTr("File manager")
        case "calculator": return qsTr("Calculator")
        case "mail": return qsTr("Mail")
        case "power": return qsTr("Power off")
        case "sleep": return qsTr("Sleep")
        case "wake": return qsTr("Wake up")
        case "disabled": return qsTr("Disabled")
        }
        if (id.startsWith("key:"))
            return id.slice(4).split("+").map(part => part.length === 1 ? part.toUpperCase()
                                                                       : part.charAt(0).toUpperCase() + part.slice(1)).join("+")
        return qsTr("Other (%1)").arg(id)
    }

    function groupLabel(group) {
        switch (group) {
        case "mouse": return qsTr("Mouse")
        case "dpi": return qsTr("DPI")
        case "media": return qsTr("Media and apps")
        case "system": return qsTr("System")
        case "off": return qsTr("Off")
        }
        return group
    }

    function buttonLabel(id) {
        switch (id) {
        case "left": return qsTr("Left button")
        case "right": return qsTr("Right button")
        case "middle": return qsTr("Wheel click")
        case "back": return qsTr("Side button, rear")
        case "forward": return qsTr("Side button, front")
        case "dpi": return qsTr("DPI button")
        }
        return id
    }

    // A row of buttons, one per value, the current one highlighted.
    component Choice: RowLayout {
        id: choice
        property var values: []
        property int current: 0
        property string unit: ""
        signal picked(int value)
        spacing: 6
        Repeater {
            model: choice.values
            delegate: Button {
                id: option
                required property int modelData
                text: modelData.toLocaleString(Qt.locale(translator.language), "f", 0) + " " + choice.unit
                highlighted: modelData === choice.current
                flat: modelData !== choice.current
                focusPolicy: Qt.NoFocus
                Material.roundedScale: theme.radius
                onClicked: choice.picked(modelData)
                contentItem: Label {
                    text: option.text
                    font: option.font
                    color: option.highlighted ? theme.accentForeground : theme.foreground
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                }
            }
        }
    }

    // A setting: its name and what it does on the left, its control on the right.
    component Setting: RowLayout {
        id: setting
        property string title
        property string detail
        default property alias control: holder.data
        spacing: 24
        Layout.fillWidth: true
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 2
            Label { text: setting.title; font.pixelSize: 15; font.bold: true; Layout.fillWidth: true; wrapMode: Text.Wrap }
            Label {
                text: setting.detail
                visible: text.length > 0
                color: win.muted
                wrapMode: Text.Wrap
                Layout.fillWidth: true
            }
        }
        Item {
            id: holder
            implicitWidth: childrenRect.width
            implicitHeight: childrenRect.height
        }
    }

    component PageTitle: ColumnLayout {
        property string title
        property string detail
        spacing: 6
        Layout.fillWidth: true
        Layout.bottomMargin: 8
        Label { text: parent.title; font.pixelSize: 26; font.bold: true }
        Label { text: parent.detail; color: win.muted; wrapMode: Text.Wrap; Layout.fillWidth: true }
    }

    Item {
        anchors.fill: parent
        LayoutMirroring.enabled: win.rightToLeft
        LayoutMirroring.childrenInherit: true

        RowLayout {
            anchors.fill: parent
            spacing: 0

            // The sidebar: the mouse's state, the pages, and the write button.
            Rectangle {
                Layout.preferredWidth: 240
                Layout.fillHeight: true
                color: win.panel

                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 20
                    spacing: 6

                    Label { text: "M999"; font.pixelSize: 24; font.bold: true }
                    RowLayout {
                        spacing: 8
                        Layout.bottomMargin: 18
                        Rectangle {
                            implicitWidth: 8
                            implicitHeight: 8
                            radius: 4
                            color: win.ready ? theme.colors.green
                                 : backend.state === "searching" ? theme.colors.yellow : theme.colors.red
                        }
                        Label {
                            objectName: "status"
                            Layout.fillWidth: true
                            elide: Text.ElideRight
                            color: win.muted
                            text: backend.busy && win.ready ? qsTr("Talking to the mouse…")
                                : win.ready ? (backend.connection === "wireless" ? qsTr("Connected by 2.4G") : qsTr("Connected by cable"))
                                : backend.state === "searching" ? qsTr("Looking for the mouse…")
                                : backend.state === "permission" ? qsTr("No permission")
                                : backend.state === "missing" ? qsTr("Not connected") : qsTr("Not answering")
                        }
                    }

                    Repeater {
                        model: [qsTr("DPI"), qsTr("Buttons"), qsTr("Sensor"), qsTr("Power")]
                        delegate: Rectangle {
                            id: navItem
                            required property int index
                            required property string modelData
                            objectName: "nav" + index
                            Layout.fillWidth: true
                            implicitHeight: 42
                            radius: Math.min(4, theme.radius)
                            color: win.page === index && win.ready ? theme.colors.selection : "transparent"
                            opacity: win.ready ? 1 : 0.5
                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 12
                                anchors.rightMargin: 12
                                Label { text: navItem.modelData; Layout.fillWidth: true; font.pixelSize: 15 }
                                Label { text: navItem.index + 1; color: win.muted }
                            }
                            MouseArea {
                                anchors.fill: parent
                                enabled: win.ready
                                onClicked: win.page = navItem.index
                            }
                        }
                    }

                    Item { Layout.fillHeight: true }

                    Label {
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        visible: win.ready
                        color: backend.outcome === "failed" ? theme.colors.red : win.muted
                        text: backend.outcome === "failed" ? qsTr("Not saved: %1").arg(backend.problem)
                            : backend.dirty ? qsTr("Changes not yet on the mouse") : qsTr("The mouse has these settings")
                    }
                    Button {
                        id: applyButton
                        objectName: "apply"
                        Layout.fillWidth: true
                        text: qsTr("Save to mouse")
                        highlighted: true
                        enabled: backend.dirty && !backend.busy
                        focusPolicy: Qt.NoFocus
                        Material.roundedScale: theme.radius
                        onClicked: backend.apply()
                        contentItem: Label {
                            text: applyButton.text
                            font: applyButton.font
                            color: applyButton.enabled ? theme.accentForeground : win.muted
                            horizontalAlignment: Text.AlignHCenter
                            verticalAlignment: Text.AlignVCenter
                        }
                    }
                    Button {
                        Layout.fillWidth: true
                        text: qsTr("Undo changes")
                        flat: true
                        enabled: backend.dirty && !backend.busy
                        focusPolicy: Qt.NoFocus
                        Material.roundedScale: theme.radius
                        onClicked: backend.revert()
                    }
                }
            }

            StackLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                currentIndex: win.ready ? win.page : 4

                // DPI
                Item {
                    ScrollView {
                        anchors.fill: parent
                        contentWidth: availableWidth
                        ColumnLayout {
                            width: parent.width
                            spacing: 6
                            PageTitle {
                                Layout.margins: 32
                                Layout.bottomMargin: 8
                                title: qsTr("DPI stages")
                                detail: qsTr("The DPI button steps through the stages that are on, and the mouse lights up in the stage's color. The marked stage is the one in use.")
                            }
                            Repeater {
                                model: 7
                                delegate: RowLayout {
                                    id: stageRow
                                    required property int index
                                    readonly property var stage: backend.stages[index] || { enabled: false, dpi: 800, color: "black" }
                                    readonly property bool active: backend.activeStage === index
                                    objectName: "stage" + index
                                    Layout.fillWidth: true
                                    Layout.leftMargin: 24
                                    Layout.rightMargin: 32
                                    spacing: 10

                                    RadioButton {
                                        checked: stageRow.active
                                        enabled: stageRow.stage.enabled
                                        focusPolicy: Qt.NoFocus
                                        onClicked: backend.setActiveStage(stageRow.index)
                                        ToolTip.visible: hovered
                                        ToolTip.text: qsTr("Use this stage now")
                                    }
                                    Label {
                                        text: qsTr("Stage %1").arg(stageRow.index + 1)
                                        Layout.preferredWidth: 70
                                        opacity: stageRow.stage.enabled ? 1 : 0.5
                                    }
                                    Switch {
                                        checked: stageRow.stage.enabled
                                        focusPolicy: Qt.NoFocus
                                        // The last stage that is on stays on.
                                        enabled: !(stageRow.stage.enabled && backend.stages.filter(s => s.enabled).length === 1)
                                        onToggled: backend.setStageEnabled(stageRow.index, checked)
                                        ToolTip.visible: hovered
                                        ToolTip.text: qsTr("In the DPI button's cycle")
                                    }
                                    Slider {
                                        Layout.fillWidth: true
                                        from: 50
                                        to: backend.maxDpi
                                        stepSize: backend.dpiStep
                                        snapMode: Slider.SnapAlways
                                        value: stageRow.stage.dpi
                                        enabled: stageRow.stage.enabled
                                        focusPolicy: Qt.NoFocus
                                        onMoved: backend.setStageDpi(stageRow.index, Math.round(value / backend.dpiStep) * backend.dpiStep)
                                    }
                                    TextField {
                                        id: dpiField
                                        objectName: "dpi" + stageRow.index
                                        Layout.preferredWidth: 96
                                        horizontalAlignment: Text.AlignRight
                                        enabled: stageRow.stage.enabled
                                        text: stageRow.stage.enabled ? stageRow.stage.dpi : ""
                                        inputMethodHints: Qt.ImhDigitsOnly
                                        validator: IntValidator { bottom: 1; top: backend.maxDpi }
                                        Material.roundedScale: theme.radius
                                        // A value off the step is rounded to it, so typing 825 gives 800.
                                        onEditingFinished: {
                                            const dpi = Math.max(50, Math.round(parseInt(text) / backend.dpiStep) * backend.dpiStep)
                                            backend.setStageDpi(stageRow.index, dpi)
                                            text = Qt.binding(() => stageRow.stage.enabled ? stageRow.stage.dpi : "")
                                        }
                                    }
                                    Label {
                                        text: "DPI"
                                        color: win.muted
                                        opacity: stageRow.stage.enabled ? 1 : 0.5
                                    }
                                    Rectangle {
                                        implicitWidth: 30
                                        implicitHeight: 30
                                        radius: Math.min(4, theme.radius)
                                        color: stageRow.stage.color
                                        border.color: theme.colors.selection
                                        border.width: 2
                                        opacity: stageRow.stage.enabled ? 1 : 0.4
                                        MouseArea {
                                            anchors.fill: parent
                                            enabled: stageRow.stage.enabled
                                            cursorShape: Qt.PointingHandCursor
                                            onClicked: colorPopup.edit(stageRow.index, parent)
                                        }
                                        ToolTip.visible: swatchHover.hovered
                                        ToolTip.text: qsTr("Light color")
                                        HoverHandler { id: swatchHover }
                                    }
                                }
                            }
                            Setting {
                                Layout.margins: 32
                                Layout.topMargin: 24
                                title: qsTr("Polling rate")
                                detail: qsTr("How often the mouse reports its movement. Higher is smoother and uses more battery.")
                                Choice {
                                    values: backend.pollingRates
                                    current: backend.polling
                                    unit: "Hz"
                                    onPicked: value => backend.setPolling(value)
                                }
                            }
                        }
                    }
                }

                // Buttons
                Item {
                    ColumnLayout {
                        anchors.fill: parent
                        anchors.margins: 32
                        spacing: 10
                        PageTitle {
                            title: qsTr("Buttons")
                            detail: qsTr("Choose what each button does. The wheel keeps scrolling.")
                        }
                        Repeater {
                            model: 6
                            delegate: RowLayout {
                                id: buttonRow
                                required property int index
                                readonly property var button: backend.buttons[index] || { id: "", function: "" }
                                Layout.fillWidth: true
                                spacing: 16
                                Label {
                                    text: win.buttonLabel(buttonRow.button.id)
                                    font.pixelSize: 15
                                    Layout.preferredWidth: 200
                                }
                                Button {
                                    id: functionButton
                                    objectName: "button" + buttonRow.index
                                    Layout.fillWidth: true
                                    text: win.functionLabel(buttonRow.button.function)
                                    flat: false
                                    focusPolicy: Qt.NoFocus
                                    Material.roundedScale: theme.radius
                                    onClicked: picker.choose(buttonRow.index)
                                    contentItem: RowLayout {
                                        Label {
                                            text: functionButton.text
                                            Layout.fillWidth: true
                                            elide: Text.ElideRight
                                        }
                                        Label { text: "▾"; color: win.muted }
                                    }
                                }
                            }
                        }
                        Item { Layout.fillHeight: true }
                    }
                }

                // Sensor
                Item {
                    ColumnLayout {
                        anchors.fill: parent
                        anchors.margins: 32
                        spacing: 28
                        PageTitle {
                            title: qsTr("Sensor")
                            detail: qsTr("How the mouse reads clicks and movement.")
                        }
                        Setting {
                            title: qsTr("Debounce")
                            detail: qsTr("How long a click must settle before it counts. Shorter is faster; longer stops a worn switch from double-clicking.")
                            Choice {
                                values: backend.debounceTimes
                                current: backend.debounce
                                unit: "ms"
                                onPicked: value => backend.setDebounce(value)
                            }
                        }
                        Setting {
                            title: qsTr("Lift-off distance")
                            detail: qsTr("How high the mouse can be lifted before it stops tracking.")
                            Choice {
                                values: backend.liftOffDistances
                                current: backend.liftOff
                                unit: "mm"
                                onPicked: value => backend.setLiftOff(value)
                            }
                        }
                        Setting {
                            title: qsTr("Ripple control")
                            detail: qsTr("Smooths the sensor's jitter at high DPI, at the cost of a little delay.")
                            Switch {
                                objectName: "ripple"
                                checked: backend.ripple
                                focusPolicy: Qt.NoFocus
                                onToggled: backend.setRipple(checked)
                            }
                        }
                        Setting {
                            title: qsTr("Angle snapping")
                            detail: qsTr("Straightens lines drawn by hand. Best left off for games.")
                            Switch {
                                checked: backend.angleSnap
                                focusPolicy: Qt.NoFocus
                                onToggled: backend.setAngleSnap(checked)
                            }
                        }
                        Item { Layout.fillHeight: true }
                    }
                }

                // Power
                Item {
                    ColumnLayout {
                        anchors.fill: parent
                        anchors.margins: 32
                        spacing: 28
                        PageTitle {
                            title: qsTr("Power")
                            detail: qsTr("When the mouse sleeps to save its battery. On the cable it never sleeps.")
                        }
                        Repeater {
                            model: [
                                { title: qsTr("2.4G receiver"), first: 0 },
                                { title: qsTr("Bluetooth"), first: 2 }
                            ]
                            delegate: ColumnLayout {
                                id: radio
                                required property var modelData
                                spacing: 14
                                Layout.fillWidth: true
                                Label { text: radio.modelData.title; font.pixelSize: 17; font.bold: true }
                                Setting {
                                    title: qsTr("Sleep after")
                                    detail: qsTr("Idle minutes before the first, lighter sleep.")
                                    ComboBox {
                                        model: backend.lightSleepMinutes
                                        displayText: qsTr("%1 min").arg(currentValue)
                                        currentIndex: backend.lightSleepMinutes.indexOf(backend.sleep[radio.modelData.first])
                                        implicitWidth: 140
                                        focusPolicy: Qt.NoFocus
                                        Material.roundedScale: theme.radius
                                        delegate: ItemDelegate {
                                            required property int modelData
                                            width: ListView.view.width
                                            text: qsTr("%1 min").arg(modelData)
                                        }
                                        onActivated: index => backend.setSleep(radio.modelData.first, backend.lightSleepMinutes[index])
                                    }
                                }
                                Setting {
                                    title: qsTr("Deep sleep after")
                                    detail: qsTr("Idle minutes before the second, deeper sleep.")
                                    ComboBox {
                                        model: backend.deepSleepMinutes
                                        displayText: qsTr("%1 min").arg(currentValue)
                                        currentIndex: backend.deepSleepMinutes.indexOf(backend.sleep[radio.modelData.first + 1])
                                        implicitWidth: 140
                                        focusPolicy: Qt.NoFocus
                                        Material.roundedScale: theme.radius
                                        delegate: ItemDelegate {
                                            required property int modelData
                                            width: ListView.view.width
                                            text: qsTr("%1 min").arg(modelData)
                                        }
                                        onActivated: index => backend.setSleep(radio.modelData.first + 1, backend.deepSleepMinutes[index])
                                    }
                                }
                            }
                        }
                        Item { Layout.fillHeight: true }
                    }
                }

                // Why there is nothing to configure.
                Item {
                    ColumnLayout {
                        anchors.centerIn: parent
                        width: Math.min(parent.width - 64, 560)
                        spacing: 14

                        BusyIndicator {
                            Layout.alignment: Qt.AlignHCenter
                            visible: backend.state === "searching" || backend.busy
                            running: visible
                        }
                        Label {
                            objectName: "problemTitle"
                            Layout.fillWidth: true
                            horizontalAlignment: Text.AlignHCenter
                            wrapMode: Text.Wrap
                            font.pixelSize: 22
                            font.bold: true
                            text: backend.state === "searching" ? qsTr("Looking for the mouse…")
                                : backend.state === "missing" ? qsTr("No M999 found")
                                : backend.state === "permission" ? qsTr("The mouse can't be opened yet")
                                : qsTr("The mouse didn't answer")
                        }
                        Label {
                            Layout.fillWidth: true
                            horizontalAlignment: Text.AlignHCenter
                            wrapMode: Text.Wrap
                            color: win.muted
                            visible: backend.state !== "searching"
                            text: backend.state === "missing" ? qsTr("Plug in the mouse with its cable, or plug in its 2.4G receiver and turn the mouse on. It shows up here by itself.")
                                : backend.state === "permission" ? qsTr("Linux lets only root open the mouse until a udev rule allows you. Run this once in a terminal, then plug the mouse in again:")
                                : backend.problem
                        }
                        Rectangle {
                            Layout.fillWidth: true
                            visible: backend.state === "permission"
                            implicitHeight: commands.implicitHeight + 24
                            radius: Math.min(4, theme.radius)
                            color: win.panel
                            TextEdit {
                                id: commands
                                anchors.fill: parent
                                anchors.margins: 12
                                readOnly: true
                                selectByMouse: true
                                wrapMode: TextEdit.WrapAnywhere
                                color: theme.foreground
                                selectionColor: theme.accent
                                selectedTextColor: theme.accentForeground
                                font.family: "monospace"
                                text: "m999 udev | sudo tee /etc/udev/rules.d/70-m999.rules\nsudo udevadm control --reload && sudo udevadm trigger"
                            }
                        }
                        RowLayout {
                            Layout.alignment: Qt.AlignHCenter
                            spacing: 8
                            visible: backend.state !== "searching"
                            Button {
                                text: qsTr("Copy the commands")
                                visible: backend.state === "permission"
                                flat: true
                                focusPolicy: Qt.NoFocus
                                Material.roundedScale: theme.radius
                                onClicked: { commands.selectAll(); commands.copy(); commands.deselect() }
                            }
                            Button {
                                text: qsTr("Try again")
                                enabled: !backend.busy
                                focusPolicy: Qt.NoFocus
                                Material.roundedScale: theme.radius
                                onClicked: backend.reload()
                            }
                        }
                        Label {
                            Layout.fillWidth: true
                            horizontalAlignment: Text.AlignHCenter
                            wrapMode: Text.Wrap
                            color: win.muted
                            visible: backend.state === "missing" || backend.state === "permission"
                            text: qsTr("Without the window: run m999 --help in a terminal.")
                        }
                    }
                }
            }
        }

        // The toast: what just happened, for a few seconds.
        Rectangle {
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.bottom: parent.bottom
            anchors.bottomMargin: 24
            visible: win.toast.length > 0
            implicitWidth: toastLabel.implicitWidth + 32
            implicitHeight: toastLabel.implicitHeight + 20
            radius: Math.min(6, theme.radius)
            color: theme.colors.selection
            Label { id: toastLabel; anchors.centerIn: parent; text: win.toast }
        }
    }

    // Picks the function of one button.
    Popup {
        id: picker
        objectName: "picker"
        property int button: 0
        function choose(index) {
            button = index
            open()
        }
        anchors.centerIn: Overlay.overlay
        width: 420
        height: Math.min(win.height - 80, 560)
        modal: true
        focus: true
        padding: 0
        background: Rectangle {
            color: theme.background
            border.color: theme.colors.selection
            radius: theme.radius
        }
        onOpened: functionList.forceActiveFocus()

        ColumnLayout {
            anchors.fill: parent
            spacing: 0
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true

            Label {
                Layout.fillWidth: true
                Layout.margins: 16
                text: win.buttonLabel((backend.buttons[picker.button] || {}).id || "")
                font.pixelSize: 17
                font.bold: true
            }
            ItemDelegate {
                Layout.fillWidth: true
                text: qsTr("Keyboard shortcut…")
                onClicked: { picker.close(); keyCapture.open() }
            }
            ListView {
                id: functionList
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                keyNavigationEnabled: true
                model: ListModel {
                    id: functionModel
                    Component.onCompleted: {
                        for (const f of backend.functions)
                            append({ fid: f.id, group: f.group })
                    }
                }
                section.property: "group"
                section.delegate: Label {
                    required property string section
                    text: win.groupLabel(section)
                    color: theme.accent
                    font.bold: true
                    leftPadding: 16
                    topPadding: 12
                    bottomPadding: 4
                }
                delegate: ItemDelegate {
                    required property string fid
                    width: ListView.view.width
                    text: win.functionLabel(fid)
                    highlighted: ListView.isCurrentItem
                    onClicked: { backend.setButton(picker.button, fid); picker.close() }
                }
                Keys.onReturnPressed: {
                    backend.setButton(picker.button, functionModel.get(currentIndex).fid)
                    picker.close()
                }
                ScrollBar.vertical: ScrollBar {}
            }
        }
    }

    // Records a key combination for a button to send.
    Popup {
        id: keyCapture
        objectName: "keyCapture"
        property string captured: ""
        anchors.centerIn: Overlay.overlay
        modal: true
        focus: true
        padding: 24
        closePolicy: Popup.CloseOnPressOutside
        background: Rectangle {
            color: theme.background
            border.color: theme.colors.selection
            radius: theme.radius
        }
        onOpened: { captured = ""; catcher.forceActiveFocus() }

        ColumnLayout {
            implicitWidth: 380
            spacing: 14
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true

            Label { text: qsTr("Press the keys"); font.pixelSize: 17; font.bold: true }
            Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                color: win.muted
                text: qsTr("Hold the modifiers and press the key, as Ctrl+C. Escape cancels.")
            }
            Rectangle {
                Layout.fillWidth: true
                implicitHeight: 56
                radius: Math.min(4, theme.radius)
                color: win.panel
                Label {
                    anchors.centerIn: parent
                    font.pixelSize: 20
                    text: keyCapture.captured ? win.functionLabel(keyCapture.captured) : "…"
                }
                Item {
                    id: catcher
                    anchors.fill: parent
                    focus: true
                    Keys.onPressed: event => {
                        event.accepted = true
                        if (event.key === Qt.Key_Escape && event.modifiers === Qt.NoModifier) {
                            keyCapture.close()
                            return
                        }
                        const id = backend.keyFunction(event.key, event.modifiers)
                        if (id)
                            keyCapture.captured = id
                    }
                }
            }
            RowLayout {
                Layout.alignment: Qt.AlignRight
                Button {
                    text: qsTr("Cancel")
                    flat: true
                    focusPolicy: Qt.NoFocus
                    Material.roundedScale: theme.radius
                    onClicked: keyCapture.close()
                }
                Button {
                    id: useKeys
                    text: qsTr("Use these keys")
                    highlighted: true
                    enabled: keyCapture.captured.length > 0
                    focusPolicy: Qt.NoFocus
                    Material.roundedScale: theme.radius
                    onClicked: { backend.setButton(picker.button, keyCapture.captured); keyCapture.close() }
                    contentItem: Label {
                        text: useKeys.text
                        font: useKeys.font
                        color: useKeys.enabled ? theme.accentForeground : win.muted
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                    }
                }
            }
        }
    }

    // Picks a stage's light color.
    Popup {
        id: colorPopup
        objectName: "colorPopup"
        property int stage: 0
        function edit(index, anchor) {
            stage = index
            const p = anchor.mapToItem(Overlay.overlay, 0, anchor.height + 6)
            x = Math.max(8, Math.min(p.x - 240, win.width - 300))
            y = Math.min(p.y, win.height - 220)
            hex.text = (backend.stages[index] || { color: "#000000" }).color.toString().slice(1)
            open()
        }
        modal: true
        focus: true
        padding: 16
        background: Rectangle {
            color: theme.background
            border.color: theme.colors.selection
            radius: theme.radius
        }

        ColumnLayout {
            spacing: 12
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true
            GridLayout {
                columns: 6
                rowSpacing: 8
                columnSpacing: 8
                Repeater {
                    model: ["#ff0000", "#ff6a00", "#ffd000", "#7cff00", "#00ff00", "#00ffa0",
                            "#00ffff", "#0080ff", "#0000ff", "#8000ff", "#ff00ff", "#ffffff"]
                    delegate: Rectangle {
                        required property string modelData
                        implicitWidth: 36
                        implicitHeight: 36
                        radius: Math.min(4, theme.radius)
                        color: modelData
                        border.color: theme.colors.selection
                        border.width: 1
                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: { backend.setStageColor(colorPopup.stage, parent.color); colorPopup.close() }
                        }
                    }
                }
            }
            TextField {
                id: hex
                Layout.fillWidth: true
                placeholderText: qsTr("Hex color, as ff8800")
                maximumLength: 7
                validator: RegularExpressionValidator { regularExpression: /#?[0-9a-fA-F]{6}/ }
                onAccepted: {
                    backend.setStageColor(colorPopup.stage, "#" + text.replace("#", ""))
                    colorPopup.close()
                }
            }
        }
    }

    // Asks before quitting with changes that aren't on the mouse.
    Dialog {
        id: quitDialog
        objectName: "quitDialog"
        anchors.centerIn: Overlay.overlay
        modal: true
        title: qsTr("Save your changes to the mouse?")
        background: Rectangle {
            color: theme.background
            border.color: theme.colors.selection
            radius: theme.radius
        }
        // Escape and clicking outside keep the changes and the window.
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside

        ColumnLayout {
            implicitWidth: 380
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true
            Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                color: win.muted
                text: qsTr("Quitting now leaves the mouse as it was.")
            }
        }
        footer: DialogButtonBox {
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true
            background: Item {}
            Button {
                text: qsTr("Cancel")
                flat: true
                DialogButtonBox.buttonRole: DialogButtonBox.RejectRole
                Material.roundedScale: theme.radius
            }
            Button {
                text: qsTr("Quit without saving")
                flat: true
                DialogButtonBox.buttonRole: DialogButtonBox.DestructiveRole
                Material.roundedScale: theme.radius
                onClicked: Qt.quit()
            }
            Button {
                text: qsTr("Save and quit")
                flat: true
                DialogButtonBox.buttonRole: DialogButtonBox.AcceptRole
                Material.roundedScale: theme.radius
            }
        }
        onAccepted: {
            backend.apply()
            quitAfterSave.enabled = true
        }
    }
    Connections {
        id: quitAfterSave
        target: backend
        enabled: false
        function onSaved() { Qt.quit() }
        function onFailed() { quitAfterSave.enabled = false }
    }

    Popup {
        id: help
        objectName: "help"
        anchors.centerIn: Overlay.overlay
        modal: true
        focus: true
        padding: 24
        background: Rectangle {
            color: theme.background
            border.color: theme.colors.selection
            radius: theme.radius
        }

        ColumnLayout {
            spacing: 8
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true

            Repeater {
                model: [
                    { keys: "1 – 4", action: qsTr("Show DPI, buttons, sensor or power") },
                    { keys: "Space", action: qsTr("Save the changes to the mouse") },
                    { keys: "Ctrl+Z", action: qsTr("Undo the changes not yet saved") },
                    { keys: "R", action: qsTr("Read the mouse again") },
                    { keys: "?", action: qsTr("Show or hide the shortcuts") },
                    { keys: "Q", action: qsTr("Quit") }
                ]
                delegate: RowLayout {
                    required property var modelData
                    spacing: 24

                    Label {
                        Layout.preferredWidth: 72
                        text: modelData.keys
                        color: theme.accent
                        font.bold: true
                    }
                    Label { text: modelData.action }
                }
            }
        }
    }
}
