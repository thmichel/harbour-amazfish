import QtQuick 2.0
import uk.co.piggz.amazfish 1.0
import "../components"
import "../components/platform"


PagePL {
    id: garminsettings
    title: qsTr("Garmin Realtime Settings")
    property bool _ready: false
    property int screenId: 0
    property var settings: []

    Column {
        id: column
        width: parent.width
        anchors.top: parent.top
        anchors.margins: styler.themePaddingMedium
        spacing: styler.themePaddingLarge

        SectionHeaderPL {
            text: qsTr("Settings")
                       }
    }


    Component.onCompleted: {
        getItems()
        _ready = true;
      }

    function saveSettings() {
        var newSettings = {}
    }

    function getItems() {
        settings = DaemonInterfaceInstance.requestScreenWithState(screenId);
        for (var i in settings)
        {
            var target
            var comp
            var propertyString
            var idString
            var onClickedString
            if (settings[i]["Type"] === "Menu")
            {
                target = 'app.pages.push(Qt.resolvedUrl("garmin-realtimesettings.qml"), { screenId: ' + settings[i]["Sub"] + ' })'
                comp = Qt.createQmlObject('import QtQuick 2.0; import "../components"; import "../components/platform"; ButtonPL { onClicked:' + target +' }',column)
                comp.text = settings[i]["Label"]
                comp.width = column.width;
            }
            else if (settings[i]["Type"] === "Switch")
            {
                propertyString = "property int settingsId: " + settings[i]["Id"] + ";"
                idString = "id: switch" + settings[i]["Id"] +";"
                onClickedString = "onClicked: setValue(switch" + settings[i]["Id"] + ");"
                comp = Qt.createQmlObject('import QtQuick 2.0; import "../components"; import "../components/platform"; TextSwitchPL {' + idString + propertyString + onClickedString +'}',column)
                comp.text = settings[i]["Label"]
                comp.checked = settings[i]["Value"]
                comp.width = column.width
            }
            else if (settings[i]["Type"] === "Listbox")
            {
                idString = "id: listbox" + settings[i]["Id"] +";"
                //onClickedString = "onClicked: setValue(switch" + settings[i]["Id"] + ");"

                var labelString = "model: ListModel {"
                for (var item in settings[i]["Options"])
                {
                    //labelString = labelString + 'ListElement { itemText: "' + item + " " + settings[i][item] + '" }'
                    labelString = labelString + 'ListElement { itemText: "' + settings[i]["Options"][item]  + '" }'

                }
                labelString = labelString + "}"
                comp = Qt.createQmlObject('import QtQuick 2.0; import "../components"; import "../components/platform"; ComboBoxPL {' + idString + labelString +' }',column)
                comp.label = settings[i]["Label"]
                comp.width = column.width;
                comp.currentIndex = settings[i]["Value"]
            }
        }
    }

    function setValue(id)
    {
        for (var i in settings)
        {
            if ( settings[i]["Id"] === id.settingsId)
            {
                if (settings[i]["Type"] === "Switch")
                {
                    var values = settings[i]
                    values["Value"] = id.checked;
                    DaemonInterfaceInstance.setRealtimeValue(values);
                }
            }
        }
    }
}
