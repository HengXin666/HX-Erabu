// TagMarks: an item's tags after its name, as small bookmarks in the tags' colors, three at most, then "+2"
// (Arke crates/app/src/explorer/view/tag_marks.rs:26-69, 130-162). `tags` is the FolderModel's tags role:
// [{ name, color }]; a bookmark's tooltip names its tag.
import QtQuick
import QtQuick.Shapes
import HxUi
import HxErabu

Row {
    id: root
    property var tags: []
    property int markWidth: ListStyle.tagWidth
    readonly property int left: Math.max(0, tags.length - ListStyle.tagShown)
    spacing: ListStyle.tagGap

    Repeater {
        model: root.tags.slice(0, ListStyle.tagShown)
        delegate: Item {
            id: mark
            required property var modelData
            width: root.markWidth
            height: Math.round(root.markWidth * ListStyle.tagTall)
            anchors.verticalCenter: parent ? parent.verticalCenter : undefined
            // Arke's Icon::TagMark: a bookmark, its foot cut in a notch
            Shape {
                anchors.fill: parent
                preferredRendererType: Shape.CurveRenderer
                ShapePath {
                    strokeWidth: 0
                    strokeColor: "transparent"
                    fillColor: ListStyle.tagColor(mark.modelData.color)
                    startX: 0; startY: 1
                    PathArc { x: 1; y: 0; radiusX: 1; radiusY: 1 }
                    PathLine { x: mark.width - 1; y: 0 }
                    PathArc { x: mark.width; y: 1; radiusX: 1; radiusY: 1 }
                    PathLine { x: mark.width; y: mark.height }
                    PathLine { x: mark.width / 2; y: mark.height - mark.width * 0.45 }
                    PathLine { x: 0; y: mark.height }
                    PathLine { x: 0; y: 1 }
                }
            }
            HoverHandler { id: over }
            Tooltip { shown: over.hovered; text: mark.modelData.name }
        }
    }
    Text {
        visible: root.left > 0
        anchors.verticalCenter: parent.verticalCenter
        text: "+" + root.left
        color: ListStyle.textMuted
        font.pixelSize: ListStyle.captionFont
    }
}
