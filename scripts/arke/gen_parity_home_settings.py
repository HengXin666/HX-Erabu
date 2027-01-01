"""Writes docs/arke-parity/home-settings.md from scripts/arke/registry.json, the command list and hand-checked rows for
Home, the palette, the global key and the welcome page. HX-Erabu's file:line are looked up in the tree when it runs."""
import json, os, re
HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.abspath(os.path.join(HERE, "..", ".."))

def lines(path):
    with open(os.path.join(REPO, path), encoding="utf-8") as f:
        return f.read().split("\n")

def at(path, pattern, nth=0):
    """path:line of the nth line matching pattern (regex), or path alone"""
    hits = [i + 1 for i, l in enumerate(lines(path)) if re.search(pattern, l)]
    return f"{path}:{hits[nth]}" if len(hits) > nth else path

reg = json.load(open(os.path.join(HERE, "registry.json"), encoding="utf-8"))
kind_ctl = {"toggle": "toggle", "choice": "choice", "text": "textBox", "font": "textBox", "theme": "themeTiles",
            "accent": "accent", "background": "background", "shortcuts": "shortcuts"}
counts = {"已补": 0, "其它区域": 0, "不做": 0}
out = []
W = out.append
W("# Arke 对照表 — 主页 / 设置 / 命令面板 / 按键 (s16, Refs #48)")
W("")
W("Arke rev df73254。每行 = Arke 一个可见元素/交互/快捷键/状态。设置表由 `scripts/arke/gen_parity_home_settings.py` 从 "
  "`scripts/arke/registry.json` 生成 (registry.rs 行号、中文、状态), HX-Erabu 侧文件:行号在生成时查找。主题 (Look) 见 #62。")
W("")
W("状态: **已补** = 本 PR 做了; **其它区域** = 设置行与存储在本 PR, 读它的行为由该区域 PR 接 (行上注明); **不做** = 附原因 (Linux 上 Arke 也没有, 或 Windows 专属)。")
W("")
W("## 1. 设置行 (crates/app/src/workspace/settings_panel/registry.rs)")
W("")
W("| # | 行 key | 页 › 组 | Arke | 标题 | HX-Erabu | 本 PR |")
W("|---|---|---|---|---|---|---|")
# settings another area owns whose behaviour this PR wires onto that area's controller (window: PanesController)
wired = {
    "new_tab": at("qml/Main.qml", r"function newTabAsSet") + " (Ctrl+T / go_to_folder, palette_overlay.rs:57-77)",
    "new_tab_folder": at("qml/Main.qml", r"function newTabAsSet"),
    "preview_pane": at("qml/Main.qml", r"function onPreviewOnChanged") + " (与 PanesController.previewOn 互相跟随)",
}
for n, r in enumerate(reg, 1):
    arke = f"registry.rs:{r['line']}"
    if r.get("draw"):
        arke += f", settings_panel/{r['draw'][0]}:{r['draw'][1]}"
    data = at("src/core/SettingsRegistryData.cpp", r'"%s"' % re.escape(r["key"]))
    title = (r["title"] or "").replace("|", "\\|")
    if len(title) > 40:
        title = title[:40] + "…"
    if r.get("not_"):
        state, todo = "不做", r["not_"]
        counts["不做"] += 1
    elif r.get("setting") in wired:
        state = "已补"
        todo = f"行与设置 `{r['setting']}` 在 {data}; 行为 {wired[r['setting']]}" + (f" (在 **{r['owner']}** 区域的控制器上)" if r.get("owner") else "")
        counts["已补"] += 1
    elif r.get("owner"):
        state = "其它区域"
        todo = f"行与设置 `{r['setting'] or '-'}` 在 {data}; 行为归 **{r['owner']}** 区域"
        counts["其它区域"] += 1
    else:
        state = "已补"
        k = r["kind"]
        ctl = kind_ctl.get(k)
        if ctl:
            where = at("qml/components/settings/SettingRowItem.qml", r"id: %s$" % ctl)
        elif k.startswith("homePart:"):
            where = at("qml/components/settings/SettingRowItem.qml", r"id: homePart$")
        elif k.startswith("action:"):
            what = k.split(":", 1)[1]
            where = at("qml/Main.qml", r'what === "%s"' % what) if what in ("welcome", "settingsFile", "resetAll", "backup") \
                else at("qml/components/settings/SettingRowItem.qml", r"id: action$")
        elif k.startswith("folder:"):
            where = at("qml/components/settings/SettingRowItem.qml", r"id: textBox$")
        else:
            where = at("qml/components/settings/SettingsPanel.qml", r"SettingRowItem \{")
        todo = f"{data}; 控件 {where}"
        counts["已补"] += 1
    W(f"| {n} | `{r['key']}` | {r['page']} › {r['group']} | {arke} | {title} | {state} | {todo} |")
W("")
W(f"小计: {len(reg)} 行 — 已补 {counts['已补']}, 其它区域 {counts['其它区域']}, 不做 {counts['不做']}。")
W("")

# ---- commands ----
W("## 2. 命令与默认按键 (crates/app/src/commands.rs)")
W("")
main = lines("qml/Main.qml")
start = next(i for i, l in enumerate(main) if "CommandKeys {" in l)
end = next(i for i in range(start, len(main)) if main[i].strip() == "}" and main[i].startswith("    }"))
bound = {}
for i in range(start, end):
    m = re.match(r"\s*(\w+):", main[i])
    if m and m.group(1) not in ("id", "suspended", "handlers"):
        bound[m.group(1)] = f"qml/Main.qml:{i + 1}"
cmds = []
for i, l in enumerate(lines("src/core/CommandListData.cpp")):
    m = re.match(r'\s*\{"(\w+)", "([^"]*)", "([^"]*)", "(\w*)", \{([^}]*)\}.*, (\d+)\},?$', l)
    if m:
        cmds.append((m.group(1), m.group(2), m.group(5).replace('"', ""), m.group(4), int(m.group(6)), i + 1))
W("| # | 命令 | Arke | 默认键 | 上下文 | HX-Erabu | 本 PR |")
W("|---|---|---|---|---|---|---|")
cb = 0
for n, (cid, name, keys, ctx, line, dl) in enumerate(cmds, 1):
    if cid == "global_search":
        state, todo = "不做", "全局热键: Arke 在 Linux 也不支持 (见 §5); 留在列表, 不绑定"
    elif cid in bound:
        state, todo = "已补", f"绑定 {bound[cid]} (CommandKeys, 键可在设置改)"
        cb += 1
    else:
        state, todo = "列表已补", f"在命令列表/面板/快捷键设置 (src/core/CommandListData.cpp:{dl}); 执行由所属区域在 CommandKeys.handlers 接"
    W(f"| {n} | `{cid}` {name} | commands.rs:{line} | {keys or '—'} | {ctx} | {state} | {todo} |")
W("")
W(f"小计: {len(cmds)} 条 — 本 PR 绑定执行 {cb}, 其余列表/改键已补、执行归各区域。")
W("")

# ---- hand-checked rows ----
def table(title, rows):
    W(f"## {title}")
    W("")
    W("| # | Arke 元素/交互 | Arke | HX-Erabu | 本 PR |")
    W("|---|---|---|---|---|")
    for n, (what, arke, state, where) in enumerate(rows, 1):
        W(f"| {n} | {what} | {arke} | {state} | {where} |")
    W("")

H = "qml/components/home/"
table("3. 主页 (crates/app/src/home.rs)", [
    ("页标题, 内容列最宽 1000 居中", "home.rs:5, :297-300", "已补", at(H + "HomePage.qml", r"Math.min\(Look.px\(1000\)")),
    ("收藏夹大卡片 132×88, 图标 32", "home.rs:301-307, :316-318", "已补", at(H + "QuickCard.qml", r"widthForText\(132\)")),
    ("驱动器卡片 260×72 + 容量条 6px + 可用空间", "home.rs:308-314, :355-369", "已补", at(H + "PlaceCard.qml", r"usage_bar")),
    ("网络位置卡片", "home.rs:5-6, :374-385", "已补", at(H + "HomePage.qml", r'part: "network"')),
    ("最近文件 (最多 10, 名字/短文件夹/多久前)", "home.rs:295-296, :396-438, :615-680", "已补",
     at(H + "RecentRow.qml", r"recent_row_h") + ", src/app/HomeModel.cpp (agoText/shortFolder)"),
    ("点击标题折叠, 折叠后显示数量", "home.rs:13-14", "已补", at(H + "HomeSection.qml", r"HomeModel.fold")),
    ("各部分可在设置隐藏 (home_hidden / home_recent_files)", "home.rs:11-12", "已补", at(H + "HomePage.qml", r"function hidden")),
    ("全部隐藏时提示并给设置入口", "home.rs:11-12", "已补", at(H + "HomePage.qml", r"nothingShown")),
    ("单击打开设置下手型光标, 否则双击", "home.rs:330-345", "已补", at(H + "QuickCard.qml", r"singleClick \|\| tapCount")),
    ("选中卡片用列表选中色", "home.rs:346-353", "已补", at(H + "QuickCard.qml", r"listSelection")),
    ("键盘: Tab 进页, 焦点环, 方向键在卡片间移动 (Left 到标题, 标题上 Left 折叠/Right 展开), Home/End, Enter 打开, Shift+F10/Menu 菜单", "home.rs:16-23, :219-281, :1700-1718, :1928-2020; theme.rs:2158-2171", "已补", at("src/app/HomeModel.cpp", r"HomeModel::stepTo") + ", " + at("qml/components/home/HomePage.qml", r"Keys.onPressed") + " (标题的 PartMenu 菜单: HX-Erabu 无主页部分菜单, 不做; F2 重命名收藏: 见 #13)"),
    ("拖动收藏卡片重排 (含 Shift+Alt+方向键移动)", "home.rs:440-495, :1780-1830", "其它区域", "不做: Arke 发 MoveFavorite 给侧栏按侧栏磁贴同样保存; HX-Erabu 收藏来自本机 Dolphin user-places.xbel, 重排写入归 sidebar 区域, 它提供后再接"),
    ("驱动器/网络卡片重命名框 (F2 重命名收藏)", "home.rs:497-586, :2022-2040; place_names.rs:5-40", "其它区域", "不做: 框由 Explorer 的重命名流程驱动 (place_names / favorite_names 设置, 与侧栏共用); HX-Erabu 尚无 place_names, 归 sidebar 区域"),
    ("标题行搜索框搜此电脑 (Ctrl+F)", "home.rs:24-26, :587-613", "其它区域", "search 区域"),
])
P = "qml/components/palette/"
table("4. 命令面板 Ctrl+T / Ctrl+Shift+P (palette.rs, workspace/palette_overlay.rs)", [
    ("Ctrl+T 打开, 候选: 最近文件夹/已知位置/标签页, 路径式模糊匹配", "palette.rs:5-10", "已补",
     at("qml/Main.qml", r"go_to_folder:") + " → " + at("qml/Main.qml", r"function newTabAsSet") + ", 标签页候选 " + at("qml/Main.qml", r"function openPalette") + ", src/app/PaletteModel.cpp, src/core/FuzzyRank.cpp; #67 WindowFrame 的 Ctrl+T 让给 go_to_folder"),
    ("像路径的输入首行 \"前往此路径\"", "palette.rs:8-9, :516-530", "已补", "src/app/PaletteModel.cpp (looksLikePath)"),
    ("Enter 新标签 (或切到已开的), Shift+Enter 分屏, Esc 关", "palette.rs:12-13", "已补", at(P + "CommandPalette.qml", r"function choose") + "; " + at("qml/Main.qml", r"onChosen: \(source, target, split\)") + " (palette_overlay.rs:280-339 → PanesController.activateTab / openFolderTab / openBeside)"),
    ("Ctrl+Shift+P = 同一框输入 \">\", 搜命令, Enter 执行", "palette.rs:18-19", "已补", at("qml/Main.qml", r"command_palette:")),
    ("删掉 \">\" 回到文件夹", "palette.rs:19", "已补", "src/app/PaletteModel.cpp (commandMode)"),
    ("最多 8 行 / 命令 10 行", "palette.rs:39-42", "已补", "src/app/PaletteModel.cpp"),
    ("名字加粗 + 暗色父文件夹, 匹配字母高亮", "palette.rs:455-515", "已补", at(P + "CommandPalette.qml", r"function marked")),
    ("命令行右侧按键 Keycap", "palette.rs:77", "已补", P + "Keycap.qml"),
    ("面板宽 560, 遮罩", "workspace/palette_overlay.rs:5-6", "已补", at(P + "CommandPalette.qml", r"panelWidth")),
])
table("5. 全局热键 (global_hotkey.rs)", [
    ("\"将 Arke 调到前台并搜索此电脑\" 全局键", "global_hotkey.rs:5-12; platform/src/hotkey.rs:147-159, 实现只在 platform/src/windows/hotkey.rs:40", "不做",
     "Arke 在 Linux 也不支持 (平台层只有 Windows 实现); 命令保留在列表里标 global"),
])
table("6. 欢迎页 (onboarding.rs, workspace/welcome.rs, welcome/page.rs)", [
    ("\"你之前用的是哪个文件管理器\" 4 个预设磁贴", "onboarding.rs:21-52", "已补", at("qml/components/welcome/WelcomeDialog.qml", r"Prefs.presets\(\)")),
    ("预设 Explorer", "onboarding.rs:81-97", "已补", at("src/app/Prefs.cpp", r'"explorer"')),
    ("预设 Total/Double Commander", "onboarding.rs:100-116", "已补 (扩展名/类型/属性列归 listview)", at("src/app/Prefs.cpp", r'"commander"')),
    ("预设 Directory Opus/XYplorer", "onboarding.rs:118-126", "已补", at("src/app/Prefs.cpp", r'"opus"')),
    ("预设 macOS Finder", "onboarding.rs:129-145", "已补", at("src/app/Prefs.cpp", r'"finder"')),
    ("设置 › 关于 › 欢迎页 重新打开", "workspace/welcome.rs:9-12", "已补", at("qml/Main.qml", r'what === "welcome"')),
    ("首次运行 (没有设置文件) 自动打开欢迎页, 完成后该标签页原地变为主页", "workspace/welcome.rs:5-9", "已补", at("qml/Main.qml", r"function offerWelcome") + "; 无设置文件 = " + at("src/core/SettingsStore.cpp", r"m_firstRun =") + "; 完成 → onboarding_done + win.page home " + at("qml/Main.qml", r"onClosed: if \(firstRun\)") + " (欢迎页内容在 #67 的标签页之上以对话框呈现, 不是独立标签种类)"),
    ("更新后 What's new 提示一次 (onboarding_offered)", "workspace/welcome.rs:383-391", "不做", "HX-Erabu 没有 What's new (update_page); 设置项 onboarding_offered 已在 settings.json"),
    ("接管文件夹打开 (Takeover)", "onboarding.rs:169-230", "其它区域", "integration/window 区域 (Linux 仅 Off/Folders)"),
])
table("7. 侧栏底行 (workspace/sidebar/foot.rs)", [
    ("设置按钮, 打开时高亮 hereFill", "foot.rs:5-6, :142-170, :266-308", "已补", at("qml/components/sidebar/SidebarFoot.qml", r'"foot-settings"') + "; SidebarPane.settingsOpen / settingsClicked → Main.qml win.page"),
    ("保存的工作区图标 + \"+\"", "foot.rs:5-6", "其它区域", at("qml/components/sidebar/SidebarFoot.qml", r"id: slot") + " (workspaces 槽, HX-Erabu 暂无工作区)"),
    ("回收站按钮", "foot.rs:5-9", "已补", at("qml/components/sidebar/SidebarFoot.qml", r'"foot-recycle"') + " (#61); 打开回收站页 " + at("qml/components/sidebar/SidebarPane.qml", r"onRecycleClicked: pane.trashRequested\(\)", 1) + " → FileUi.openTrash() (#60 TrashPage)"),
    ("Shelf 按钮", "foot.rs:5-9", "其它区域", "shelf (未排期)"),
])
table("8. 背景图 / 外观绑定", [
    ("背景图画在文件列表下, 不透明度 5-100%", "theme.rs set_backdrop; look.rs:81-86", "已补", at("qml/Main.qml", r"set_backdrop")),
    ("图片右键 \"设为 Arke 背景\"", "menu_entries.rs:317-318", "已补", at("src/app/FileActions.cpp", r"setBackground")),
    ("主题/强调色/色调/密度/缩放/字体 绑设置", "workspace/look.rs:23-92", "已补", at("qml/Main.qml", r'property: "accent"')),
    ("显示隐藏文件 (show_hidden) 记住", "settings.rs:1572", "已补", at("qml/Main.qml", r'property: "showHidden"')),
    ("预览窗格 (preview_pane) 记住", "settings.rs:1515", "已补", at("qml/Main.qml", r"function onPreviewOnChanged")),
])
open(os.path.join(REPO, "docs/arke-parity/home-settings.md"), "w", encoding="utf-8").write("\n".join(out) + "\n")
print(counts, len(cmds), cb)
