// The question an archive is waiting on, as a dialog: a password when every remembered one failed (the pane's
// ArchiveBrowser while browsing, or an extract task), an existing file while extracting, or a safety limit. The
// password card has Arke's words (archive_password.rs: 输入密码, “name”受密码保护。, 密码不正确，请重试。).
//   ArchiveAskDialog { browser: Picker.archive; tasks: ArchiveTasks }
// Esc or a click outside gives up this password / skips this file / stops at the limit.
import QtQuick
import QtQuick.Layouts
import HxUi
import HxErabu

Dialog {
    id: root
    property var browser: null   // the pane's ArchiveBrowser (its prompt asks first)
    property var tasks: null     // ArchiveTasks
    readonly property bool browsingAsks: !!browser && browser.prompt.kind !== undefined
    readonly property var prompt: browsingAsks ? browser.prompt : (tasks ? tasks.prompt : ({}))
    property bool answering: false
    title: prompt.kind === "conflict" ? qsTr("文件已存在") : prompt.kind === "limit" ? qsTr("可能是压缩炸弹") : qsTr("输入密码")
    dialogWidth: 460

    // opens or closes with the question
    function sync() {
        if (prompt.kind !== undefined && !opened) open();
        else if (prompt.kind === undefined && opened) { answering = true; close(); answering = false; }
    }
    function answerPassword(pw) {
        if (browsingAsks) browser.answerPassword(pw); else if (tasks) tasks.answerPassword(pw);
    }
    // a change into the zip asks its pane (Esc changes nothing); an extraction asks its task (Esc skips the file)
    function answerConflict(choice, forAll) {
        if (browsingAsks) browser.answerConflict(choice, forAll); else if (tasks) tasks.answerConflict(choice, forAll);
    }
    onOpened: askPrompt.focusField()
    onClosed: {
        if (answering || prompt.kind === undefined) return;
        if (prompt.kind === "conflict") answerConflict(browsingAsks ? "cancel" : "skip", false);
        else if (prompt.kind === "limit") tasks.answerLimit(false);
        else answerPassword("");
    }
    Connections { target: root.browser; ignoreUnknownSignals: true; function onPromptChanged() { root.sync(); } }
    Connections { target: root.tasks; ignoreUnknownSignals: true; function onPromptChanged() { root.sync(); } }

    ArchivePrompt {
        id: askPrompt
        objectName: "askPrompt"
        Layout.fillWidth: true
        prompt: root.prompt
        onPasswordGiven: pw => root.answerPassword(pw)
        onConflictAnswered: (choice, forAll) => root.answerConflict(choice, forAll)
        onLimitAnswered: goOn => root.tasks.answerLimit(goOn)
    }
}
