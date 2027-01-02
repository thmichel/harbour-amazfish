import QtQuick 2.0
import uk.co.piggz.amazfish 1.0
import "../components"
import "../components/platform"


PagePL {
    id: garminsettings
    property bool _ready: false
    property int screenId: 0
    property string screenTitle: qsTr("Realtime Settings")
    property var settings: []

    title: screenTitle
    Column {
        id: column
        width: parent.width
        anchors.top: parent.top
        anchors.margins: styler.themePaddingMedium
        spacing: styler.themePaddingLarge

        SectionHeaderPL {
            id: sectionHeader
            text: qsTr("Loading...")
        }
    }

    onPageStatusActive: {
        _ready = false;
        getItems()
        _ready = true;
      }

    function saveSettings() {
        var newSettings = {}
    }

    function getItems() {
        settings = DaemonInterfaceInstance.requestScreenWithState(screenId);
        if (settings.length === 0)
        {
            sectionHeader.text = qsTr("Nothing to display")
            return
        }
        for (var c in column.children)
            column.children[c].destroy();
        for (var i in settings)
        {
            var target
            var comp
            var propertyString = "property int settingsId: " + settings[i]["Id"] + ";"
            var idString
            var onClickedString
            var indexString
            if (settings[i]["Type"] === "Menu")
            {
                target = 'app.pages.push(Qt.resolvedUrl("garmin-realtimesettings.qml"), { screenId: ' + settings[i]["Sub"] + ', screenTitle: "' + settings[i]["Label"] + '" })'
                comp = Qt.createQmlObject('import QtQuick 2.0; import "../components"; import "../components/platform"; ButtonPL { onClicked:' + target +' }',column)
                comp.text = settings[i]["Label"]
                comp.width = column.width - 2 * styler.themePaddingLarge;
                comp.anchors.horizontalCenter = column.horizontalCenter
            }
            if (settings[i]["Type"] === "MenuWithState")
            {
                target = 'app.pages.push(Qt.resolvedUrl("garmin-realtimesettings.qml"), { screenId: ' + settings[i]["Sub"] + ', screenTitle: "' + settings[i]["Label"] + '" })'
                comp = Qt.createQmlObject('import QtQuick 2.0; import "../components"; import "../components/platform"; ButtonPL { onClicked:' + target +' }',column)
                comp.text = settings[i]["Label"] + " ("  + settings[i]["SubLabel"] + ")"
                comp.width = column.width - 2 * styler.themePaddingLarge;
                comp.anchors.horizontalCenter = column.horizontalCenter
            }
            else if (settings[i]["Type"] === "Switch")
            {
                idString = "id: switch" + settings[i]["Id"] +";"
                onClickedString = "onClicked: setValue(switch" + settings[i]["Id"] + ");"
                comp = Qt.createQmlObject('import QtQuick 2.0; import "../components"; import "../components/platform"; TextSwitchPL {' + idString + propertyString + onClickedString + '}',column)
                comp.text = settings[i]["Label"]
                comp.checked = settings[i]["Value"]
                comp.width = column.width - 2 * styler.themePaddingLarge
            }
            else if (settings[i]["Type"] === "Listbox")
            {
                idString = "id: listbox" + settings[i]["Id"] +";"
                onClickedString = "onCurrentIndexChanged: setValue(listbox" + settings[i]["Id"] + ");"

                var labelString = "model: ListModel {"
                for (var item in settings[i]["Options"])
                {
                    labelString = labelString + 'ListElement { itemText: "' + settings[i]["Options"][item]  + '" }'

                }
                labelString = labelString + "}"
                indexString = "currentIndex: " + settings[i]["Value"] + ";"
                comp = Qt.createQmlObject('import QtQuick 2.0; import "../components"; import "../components/platform"; ComboBoxPL {' + idString + propertyString + labelString + indexString + onClickedString + ' }',column)
                comp.label = settings[i]["Label"]
                comp.width = column.width - 2 * styler.themePaddingLarge;
            }
            else if (settings[i]["Type"] === "Date")
            {
                idString = "id: date" + settings[i]["Id"] +";"
                var lbl = Qt.createQmlObject('import QtQuick 2.0; import "../components"; import "../components/platform"; LabelPL {}',column)
                lbl.text = settings[i]["Label"]
                lbl.anchors.horizontalCenter = column.horizontalCenter
                var year = settings[i]["ValueYear"];
                var month = settings[i]["ValueMonth"] < 10 ? "0" + settings[i]["ValueMonth"] : settings[i]["ValueMonth"]
                var day = settings[i]["ValueDay"] < 10 ? "0" + settings[i]["ValueDay"] : settings[i]["ValueDay"]
                var date = new Date(settings[i]["ValueYear"], settings[i]["ValueMonth"] - 1, settings[i]["ValueDay"]);
                var datePropertyString = 'property date d: "' + year + '-' + month + '-' + day + '";'
                var pickerString = 'Component {id: pickerComponent' + settings[i]["Id"] + '; DatePickerDialogPL {}}'
                var actionString = 'dialog.accepted.connect(function() { d = dialog.date; setValue(date' + settings[i]["Id"] + ')})'
                var dialogString = 'var dialog = app.pages.push(pickerComponent' + settings[i]["Id"] +', {date: d});'
                onClickedString = 'onClicked: {' + dialogString + actionString + '} ' + pickerString
                comp = Qt.createQmlObject('import QtQuick 2.0; import "../components"; import "../components/platform"; ButtonPL {' + idString + propertyString + datePropertyString + onClickedString + '}',column)
                comp.text =  date.toLocaleDateString();
                comp.width = column.width - 2 * styler.themePaddingLarge;
                comp.anchors.horizontalCenter = column.horizontalCenter
            }
        }
    }

    function setValue(id)
    {
        if (!_ready) return;
        var values
        for (var i in settings)
        {
            if ( settings[i]["Id"] === id.settingsId)
            {
                if (settings[i]["Type"] === "Switch")
                {
                    values = settings[i]
                    values["Value"] = id.checked;
                    DaemonInterfaceInstance.setRealtimeValue(values);
                }
                else if (settings[i]["Type"] === "Listbox")
                {
                    values = settings[i]
                    values["Value"] = id.currentIndex;
                    DaemonInterfaceInstance.setRealtimeValue(values);
                }
                else if (settings[i]["Type"] === "Date")
                {
                    values = settings[i]
                    id.text = id.d.toLocaleDateString();
                    values["ValueDay"] = id.d.getDate();
                    values["ValueMonth"] = id.d.getMonth()+1;
                    values["ValueYear"] = id.d.getFullYear();
                    DaemonInterfaceInstance.setRealtimeValue(values);
                }
            }
        }
    }
}
