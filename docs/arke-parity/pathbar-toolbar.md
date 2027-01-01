# 路径栏 · 搜索框 · 标题栏与窗格栏按钮: Arke 对照表

Arke 源码 rev `df73254` (crates/app/src/**, crates/core/src/**, crates/platform/src/linux/**)。HX-Erabu 现状指本 PR 之前的
`main` (`1838139`, v0.4.0)。每行一个可见元素 / 交互 / 快捷键 / 状态。结论列:

- **已补**: 本 PR 做了, 写出落在哪个文件
- **有**: main 已经一致, 本 PR 不动
- **不做**: 写出原因 (定位不到 Linux 上的对应物, 依赖别的区域, 或属于另一条并行 PR)

截图对照: Arke `.github/assets/hero.webp` 顶部两行 (标题行: 后退 / 前进 / 刷新 / 编辑布局, 侧栏开关, 居中搜索框
"Search Studio (Ctrl+F)", 窗口按钮; 窗格行: 上级, "› S: › Studio ›" 路径栏与 ⌄, 新建文件夹, 打开 →, 剪切, 复制, 重命名,
删除, 排序 ▾, 视图 ▾, 预览窗格, 拆分)。

本区域过过的 Arke 文件: `explorer/path_bar.rs`, `explorer/path_edit.rs`, `explorer/top_bar.rs`, `explorer/bar_layout.rs`,
`explorer/toolbar.rs`, `explorer/navigation.rs`, `explorer/view/context_bar.rs`, `explorer/sort_flyout.rs`,
`explorer/sortopts.rs`, `explorer/viewopts.rs`, `explorer/scope.rs`, `explorer/sort_filter.rs`, `explorer/search.rs`,
`explorer/search_tokens.rs`, `explorer/kept_search.rs`, `explorer/layout.rs`, `explorer/menu/build.rs`,
`explorer/menu/commands.rs`, `page_filter.rs`, `global_search.rs`, `search_history.rs`, `commands.rs`, `workspace/nav.rs`,
`workspace/rail.rs`, `core/src/path.rs`, `core/src/index_query.rs`, `core/src/search.rs`, `platform/src/linux/env.rs`,
`app/src/platform/linux/shell.rs`, `settings.rs`, `locales/*.yml` (中文文案全部取 zh-CN)。

## 分工 (UI 与逻辑分开)

| 层 | 文件 | 说明 |
|---|---|---|
| 纯逻辑 (erabucore, 无 Qt Gui) | `src/core/PathInput.{h,cpp}` | 面包屑、折叠 "…"、`~`/`$VAR` 展开、输入解析、补全匹配、最近位置去重、"是命令不是路径" |
| | `src/core/PathText.{h,cpp}` | 最近位置的中间省略 (取自本机工作树 `.wt/arke-pathbar` 8aef8ed) |
| | `src/core/SearchQuery.{h,cpp}` | 搜索语法: 名称词、`ext:` `*.x` 通配符 `size:` `dm:` `file:` `folder:` `type:` |
| | `src/core/SubfolderSearch.{h,cpp}` | "含子文件夹" 搜索的后台遍历 |
| | `src/core/ViewStore.*` | 最近位置的持久化 (`ui.recent`, 最多 50) |
| 控制器 (QML_ELEMENT, 可单测) | `src/app/PathBarModel.{h,cpp}` | 路径栏全部状态与行为 |
| | `src/app/SearchController.{h,cpp}` | 搜索框: 范围、等待首字符、占位符、范围标签、筛选、结果模型 |
| | `src/app/PaneBarState.{h,cpp}` | 窗格行按钮显示与启用条件 |
| | `src/app/Picker.*` | 历史菜单 `history()` / `goHistory()`, `recentLocations` |
| UI (只画, 属性进信号出) | `qml/components/toolbar/TitleRow.qml` | 标题行: 后退/前进/刷新、侧栏开关、居中搜索框 |
| | `qml/components/toolbar/SearchBox.qml` | 搜索框 |
| | `qml/components/toolbar/PaneRow.qml` | 窗格行: 上级、路径栏、动作按钮、排序/视图/预览/拆分 |
| | `qml/components/toolbar/PathBox.qml` | 路径栏 |
| | `qml/components/toolbar/SearchResults.qml` | 子文件夹搜索结果 |
| | `qml/components/toolbar/PaneExtras.qml` | HX-Erabu 自有按钮 (原 `qml/Toolbar.qml` 里的加密锁、文件名编码、node_modules、密码库、自定义命令) |
| 挂载 | `qml/Main.qml`, `qml/FileUi.qml` (+`popupPaths`) | 只实例化控制器并把组件接上 |
| 单独调试 | `src/app/tests/tst_toolbar.cpp` | 每个组件在 offscreen 单独实例化; `ERABU_SHOT_DIR=dir` 存 `toolbar-{light,dark}.png` |

外观参数集中在各组件顶部的 `// ── looks` 属性 (高度、间距、字号、填充色、搜索框占比等), 颜色都走 HX-UI `Theme`。

## 约定的信号 (给窗口骨架 / 预览 / 侧栏那几条并行 PR)

| 信号 | 谁发 | 现在的默认处理 (Main.qml) | 该由谁接 |
|---|---|---|---|
| `PaneRow.previewToggleRequested()` → `win.previewToggleRequested()` | 预览窗格按钮, F3 | `win.previewOn = !previewOn` | 窗口骨架 / 预览 (s9 / s14) |
| `PaneRow.splitToggleRequested()` → `win.splitToggleRequested()` | 拆分按钮 | 无 | 窗口骨架 (s9) |
| `PathBox.newTabRequested(path, activate)` → `win.newTabRequested(path, activate)` | Ctrl+单击 / 中键单击面包屑 | 无 | 标签页 (s9) |
| `TitleRow.sidebarToggled()` | 侧栏按钮 (Ctrl+B 是 SidebarPane 的) | `Sidebar.railed` 切换: 收成图标列/展开 (rail.rs:242 `toggle_sidebar`; 侧栏 #61 统一, sidebar.md E6) | 侧栏 (s10) 已接 |
| `PathBox.folderMenuRequested(path, x, y)` / `SearchResults.contextRequested` | 面包屑 / 结果右键 | `fileUi.popupPaths([path], x, y)` | 右键菜单 (s13) |
| `PathBox.filesDropped(path, urls, action)` | 拖放到面包屑 | `FileActions.transfer(…, action === MoveAction)` | 文件操作 (s13) |
| `PaneRow.actionClicked(id, modifiers)` | 窗格行动作按钮 | paste / newFolder 直达 FileActions, 其余 `fileUi.run(id)`, Shift+删除 = `delete` | 文件操作 (s13) |

## P. 路径栏

| # | Arke 元素 / 交互 | Arke 出处 | HX-Erabu main | 本 PR |
|---|---|---|---|---|
| P1 | 路径栏在窗格行, 上级按钮与视图按钮之间, 一个带边框的输入框外观 | top_bar.rs:601-710 `render_pane_row`; path_bar.rs:73-79 `path_field`, :1292-1306 | 不一致: 与搜索框同在一行 `qml/Main.qml:213-236`, HX-UI PathBar | 已补: `PaneRow.qml` 上级 → `PathBox.qml` → 动作 → 视图工具 |
| P2 | 面包屑 = 根 "/" 起每一级 (Linux), 当前文件夹更大且半粗 | core/src/path.rs:229-283 `breadcrumbs`; path_bar.rs:1954-1993 `crumb_piece` (fs_15 FW_STRONG) | 不一致: 家目录下以 "主目录" 为根 `qml/Toolbar.qml:13-29` | 已补: `PathInput.cpp breadcrumbs`, `PathBox.qml Crumb` (`currentFont`) |
| P3 | 单击面包屑 = 打开该文件夹 | path_bar.rs:2006-2018 | 有 (HX-UI PathBar) | 已补 (重做): `PathBox.qml` → `PathBarModel::open` |
| P4 | Ctrl+单击面包屑 = 新标签页, 再加 Shift 则切到前台 | path_bar.rs:2009-2015 | 缺 | 已补: 发 `newTabRequested(path, shift)`; 标签页本身属 s9 |
| P5 | 中键单击面包屑 = 新标签页, 加 Ctrl 切到前台 | path_bar.rs:2021-2031 | 缺 | 已补: 同上 |
| P6 | 右键面包屑 = 该文件夹自己的右键菜单 | path_bar.rs:1990-2004 (`FolderMenu`) | 缺 | 已补: `folderMenuRequested` → `FileUi.popupPaths` |
| P7 | 拖文件到面包屑 = 放进该文件夹 (当前文件夹除外), 悬停变色 | path_bar.rs:1962-1969, :1989 | 缺 | 已补: `Crumb` 的 `DropArea` → `FileActions.transfer` |
| P8 | 拖着文件在面包屑上停留会弹开 (spring) | path_bar.rs:1968 `spring_bar`; spring.rs | 缺 | 已补: `PathBox.qml` Crumb 里拖着文件停 800 ms (drop_policy.rs:244 `SPRING_DELAY`) 打开该层, 其间底部 2px 细条填满 (spring.rs:337 `bar`), 移开即取消; 拖拽没放下就结束时退回原文件夹 (spring.rs:292 `settle`) 不做: QML 的 DropArea 拿不到全局拖拽结束, 需拖放区域 (s13) 的拖拽会话 |
| P9 | 面包屑之间的 › = 列出左边那一级里的文件夹, 本级加粗, 打开时转成 ⌄ | path_bar.rs:1456-1485, :591-607 `show_folders`, :2099-2133 `chevron` | 缺 | 已补: `PathBox.qml Chevron` + `PathBarModel::listFolders` (后台线程) |
| P10 | 末尾 › = 当前文件夹的子文件夹 | path_bar.rs:1234-1260 `tail_chevron` | 缺 | 已补 |
| P11 | 首个 › = 主页、文档、各驱动器 (带可用空间)、打开过的网络共享, 当前所在驱动器加粗 | path_bar.rs:622-705 `show_roots`/`root_items` | 缺 | 已补: `PathBarModel::roots` (文档、`Sidebar.thisPc` 里的驱动器带 "xx 可用"、`Sidebar.network` (侧栏 #61 起由 SidebarModel 给出)); "主页" 不做: Erabu 没有 Home 页 (s16) |
| P12 | › 菜单里隐藏文件夹按列表的隐藏规则 | path_bar.rs:752-756 | 缺 | 已补: `listFolders` 按 `showHidden` |
| P13 | › 菜单里路径经过的压缩包作为一行文件 | path_bar.rs:244-252 `PopupItem::archive`, :758 | 缺 | 不做: Erabu 压缩包路径由 ArchiveBrowser 管, 属 s15 |
| P14 | 放不下时中间的层级折叠为 "…", 从中间向两边, 保留根和当前文件夹 | layout.rs:435-477 `collapse_crumbs`; path_bar.rs:1095-1145 `shown_crumbs` | 不一致: 整条横向滚动到末尾 (HX-UI PathBar.qml Flickable) | 已补: `PathInput.cpp collapseCrumbs`, `PathBox.qml rest.fit` |
| P15 | 当前文件夹会被截到不足 100px 时, 空白端让出空间 | layout.rs:479-504 `fit_crumbs` | 缺 | 已补: `fitCrumbs(…, spare)` |
| P16 | 单击 "…" = 列出被折叠的层级 | path_bar.rs:1800-1841 `more_piece` | 缺 | 已补: `PathBarModel::levels` |
| P17 | 拖着文件停在 "…" 上 = 折叠层级作为放置目标列出 | path_bar.rs:566-588, :1596-1638 | 缺 | 不做: 需要菜单行本身接受放置 (HX-UI Menu 行没有 DropArea), 同 P8 的拖拽会话属 s13 |
| P18 | 单击空白端 = 进入编辑, 框里是当前路径, 全选 | path_bar.rs:1362-1367; path_edit.rs:81-92 | 有 (HX-UI PathBar, 光标在末尾, 末尾多 "/") | 已补: `PathBarModel::edit` 不带尾 "/", `PathBox.qml` 全选 |
| P19 | 空白端的提示 "单击以输入路径（Ctrl+L）" | path_bar.rs:1386-1404; locales/browse.yml:2448 | 缺 | 已补 |
| P20 | Ctrl+L / Alt+D 进入编辑 | commands.rs:391-396 `focus_path_bar` | 有 `qml/Main.qml:154` | 有 (改调 `pathBar.edit()`) |
| P21 | 编辑中 ↑↓ 选补全, 到头回绕 | path_bar.rs:97-112, :934-962 | 有 (HX-UI, 不回绕) | 已补: `PathBarModel::move` (step_around) |
| P22 | Tab = 补全为选中的 / 整个名字已输入的 / 第一个, 末尾加 "/"; 已补全或什么都没输入时 Tab 交给下一个焦点 | path_bar.rs:905-932, :964-988 | 不一致: HX-UI 取第一个, 不交出焦点 | 已补: `PathBarModel::tab()` 返回 false 时 `tabOut()` |
| P23 | 补全: 前缀匹配在前、包含匹配在后, 最多 8 个, 已完整输入的不列; 隐藏文件夹仅在输入 "." 开头时出现 | path_bar.rs:84, :462-498 `matching` | 不一致: 只前缀, 12 个, 显示隐藏时全列 `src/app/PickerFlow.cpp:233-255` | 已补: `PathInput.cpp matchFolders` |
| P24 | 补全列表在后台线程读目录, 同一目录缓存不重读 | path_bar.rs:851-894 `refresh_suggestions` | 不一致: UI 线程同步读 | 已补: `PathBarModel::list` (QtConcurrent) |
| P25 | 补全列表下方提示 "↑↓ 选择 · Tab 补全 · Enter 前往" | locales/browse.yml:2520; path_bar.rs:1754 | 缺 | 已补 |
| P26 | 输入 `~`、`$VAR`、`${VAR}` 展开 (未设的变量保留) | platform/src/linux/env.rs:9-50; path_edit.rs:212 | 不一致: 只认开头 `~` `PickerFlow.cpp:192` | 已补: `PathInput.cpp expandTyped` (用 Arke 的测试用例) |
| P27 | 相对路径相对当前文件夹; 引号去掉 | core/src/path.rs:17-62 `resolve_input`; path.rs `unquote` | 不一致: 只认绝对路径 | 已补: `resolveInput` |
| P28 | Enter: 选中的补全 → 前往; 否则解析输入 → 前往 | path_edit.rs:151-250 `confirm_path` | 有 (部分) | 已补: `PathBarModel::accept` |
| P29 | 输入的不是路径 (首词无 / \ : % ~ 且不以 . 开头, 当前文件夹里也没有同名文件夹) = 在当前文件夹的终端里运行该命令 | path_edit.rs:195-204, :311-329; platform/linux/shell.rs:1120-1142 `run_in` | 缺 | 已补: `commandInPathBar` + `PathBarModel::runCommand` (KDE 终端 `terminalCommand`, 找不到程序时提示 "无法运行“x”：…") |
| P30 | Esc 退出编辑, 焦点回列表 | path_edit.rs:55, :144-149 | 有 (HX-UI) | 已补: `PathBox.leave()` → `done()` |
| P31 | 在别处按下鼠标 = 退出编辑不前往 | path_bar.rs:1311-1318 | 缺 | 已补: 失焦即 `leave()` |
| P32 | 导航到别处 = 退出编辑 | navigation.rs:328-330 | 缺 | 已补: `setFolder` → `leave()` |
| P33 | 栏尾 ⌄ = 最近位置 (访问或输入过的文件夹, 新的在前, 每个一次, 最多 20), 长路径中间省略, 提示是全路径, 最后一行 "清除历史记录" | path_bar.rs:137-153, :155-206, :793-836, :1414-1436 | 缺 (本机工作树 `.wt/arke-pathbar` 8aef8ed 有雏形, 未合) | 已补: `Picker.recentLocations` + `ViewStore` + `PathBarModel::recentRows` + `PathText.cpp elidePath` (取自该工作树) |
| P34 | 编辑中 Alt+↓ / F4 = 打开最近位置, 结束编辑 | path_bar.rs:101-106, :838-849, :797-805 | 缺 | 已补: `PathBox.qml` 键处理 |
| P35 | 最近位置存设置, 上限 50 | settings.rs:51 RECENT_MAX; session_state.rs:191 | 缺 | 已补: `ViewStore::rememberLocation` (`maxRecent = 50`) |
| P36 | 没有最近位置时 "没有最近的位置"; 空文件夹菜单 "没有文件夹" | locales/browse.yml:2466, :2502 | 缺 | 已补 |
| P37 | 右键路径栏: 复制地址 / 复制为路径 (带引号) / 编辑地址 / — / 清除历史记录 | menu/build.rs:1089-1130; menu/commands.rs:227-232, :468-545; settings.rs:420-437 (Quoted 默认) | 缺 | 已补: `PathBox.qml barMenu`, `PathBarModel::copyAddress/copyAsPath` + 提示 "已复制地址" |
| P38 | 没有文件夹的页面 (主页、暂存架) 只有一个不可点的面包屑 | path_bar.rs:1322-1336, :1931-1952 `lone_crumb` | 不一致: "最近" 是根面包屑 | 已补: `PathBarModel::lone` ("最近") |
| P39 | 搜索结果代替文件夹时, 末尾 › 换成 "“x”的搜索结果" 标签 | path_bar.rs:1040-1070 `path_tag`, :1349-1358; scope.rs:1180 | 缺 | 已补: `SearchController::resultsTag` → `PathBox.resultsTag` |
| P40 | 分屏中非活动窗格的筛选词作为标签显示 | path_bar.rs:1048-1050 | 缺 | 不做: 依赖分屏 (s9) |
| P41 | 窄窗格只显示当前文件夹 | path_bar.rs:1108-1118 (`compact`) | 缺 | 已补 (近似): `fitCrumbs` 让根也折叠; 专门的 compact 阈值随 s9 分屏再做 |
| P42 | 标签页在标题栏时, 路径框末尾的放大镜把它变成搜索框 | path_bar.rs:19-20, :1359-1361; top_bar.rs:817-866 | 缺 | 不做: Erabu 没有 "标签在标题栏" 布局 (s9) |
| P43 | 路径栏高度 h_ctl、圆角 r_8, 编辑时强调色边框 | path_bar.rs:1292-1306 | 有 (HX-UI) | 已补: `PathBox.qml` looks 属性 |
| P44 | 首页上也有路径栏读作 "主页" | path_bar.rs:22-23; top_bar.rs:712 | 缺 | 不做: 无 Home 页 (s16) |
| P45 | 输入 smb:// / http(s):// 网址, shell: / ::{CLSID} | path_edit.rs:166-215 | 缺 | 不做: Windows 专属或依赖 Arke 远程文件系统 (arke_remote), Linux 上 Erabu 走 gvfs 挂载 |

## S. 搜索框

| # | Arke 元素 / 交互 | Arke 出处 | HX-Erabu main | 本 PR |
|---|---|---|---|---|
| S1 | 搜索框在标题行正中, 约占行宽 45%, 280-600px, 不压到两侧按钮 | top_bar.rs:5-15, :345-379, :446-451 (SEARCH_SHARE) | 不一致: 在工具栏行尾, 固定 200px `qml/Main.qml:228-236` | 已补: `TitleRow.qml` (`searchShare/Min/Max`) |
| S2 | 占位符 "搜索“文件夹名”（Ctrl+F）"; 太窄时 "搜索（Ctrl+F）" | scope.rs:1225-1262 `filter_placeholder`; top_bar.rs:387-427; locales/browse.yml:262, :280, :2898 | 不一致: "筛选当前文件夹" | 已补: `SearchController::placeholder/shortPlaceholder` |
| S3 | 子文件夹范围占位符 "搜索“x”的子文件夹" | locales/browse.yml:316, :334 | 缺 | 已补 |
| S4 | 范围: 当前文件夹 (边输入边筛选) / 含子文件夹 (后台遍历) / 整台电脑 (索引) | scope.rs:5-19; locales/browse.yml:388-460 | 不一致: 只有当前文件夹 | 已补: 前两个 (`SearchController`, `SubfolderSearch`); 整台电脑见 S19 |
| S5 | 空框里选了更宽的范围 = 等第一个字符再开始, 期间列表仍是本文件夹 | scope.rs:394-412; sort_filter.rs:501-512 | 缺 | 已补: `waiting` |
| S6 | 范围标签 (chip): 框里有字或范围不是本文件夹时显示, 写搜的文件夹名, 单击 = 搜索选项, 提示 "搜索选项（Alt+↓）" | scope.rs:1160-1176, :1290-1300; locales/browse.yml:496 | 缺 | 已补: `SearchBox.qml chip` |
| S7 | 搜索选项面板: 搜索范围 + 筛选条件 (类型 / 大小 / 修改日期 / 清除筛选) | scope.rs:1-20; filters.rs; locales/browse.yml:550, :820-1306 | 缺 | 已补: `SearchBox.qml options` (HX-UI Menu 带子菜单; 选项写回查询文本 `SearchController::setFacet`) |
| S8 | 筛选条件以词元 (token) 显示在文字前, 放不下合为 "N 个筛选" | search_tokens.rs | 缺 | 不做: 需要富文本输入框 (HX-UI 没有带 chip 的 TextField), 条件以 `type:` 等文字留在框里, 语义一致 |
| S9 | 搜索语法 `ext:` `*.pdf` 通配符 `size:` `dm:` `file:` `folder:` `type:`, 未知 `x:` 当名字, 引号保留空格 | core/src/index_query.rs:1-27, :296-310, :383-466, :538-558, :842-1004 | 不一致: 整串子串匹配 `src/core/FolderListing.cpp:149` | 已补: `SearchQuery.cpp` (本文件夹筛选 `FolderListing.cpp` 与子文件夹搜索共用) |
| S10 | 名字: 每个词都要出现 (精确模式); 中文名按拼音也能匹配; "相似结果" 模糊匹配 | index_query.rs:1006-1018; core/search.rs:18-22 (nucleo, pinyin) | 缺 | 已补: 精确模式逐词 (`SearchQuery::nameMatches`); 中文名按拼音 (全拼、首字母、多音字几种读法, 简繁都有) 也能匹配: `src/core/Pinyin.cpp` 照 core/src/pinyin.rs, 读音表 `src/core/data/pinyin*.txt` 取自 Arke (CLDR Han-Latin 生成), 文件夹内筛选与子文件夹搜索都走它; "相似结果" 见 S28 |
| S11 | `content:` 搜文件内容 (含 PDF / Office) | index_query.rs:20, :452-455; core/content.rs | 缺 | 不做: 需要内容抽取引擎, 另开 issue |
| S12 | 子文件夹搜索: 广度优先, 不进符号链接, 默认跳过隐藏项, 最多 5000 条, 每次重新开始作废旧结果 | core/src/search.rs:5-38, :63 MAX_HITS | 缺 | 已补: `SubfolderSearch.cpp` (代数号丢弃旧批次) |
| S13 | 结果在文件夹位置显示, 含 "位置" 列; 正在搜索 "正在搜索…"; 无结果 "没有匹配的项目"; 搜不了 "无法搜索“x”" + 原因; 满 5000 提示 | search.rs; locales/browse.yml:3424, :3443, :3461, :3515, :730 | 缺 | 已补: `SearchResults.qml` |
| S14 | 结果排序: 相关度, 表头可改 | search.rs:40-45 (SearchSort) | 缺 | 不做 (部分): 结果按找到的先后 (广度优先, 浅的在前); 相关度依赖 nucleo (同 S10) |
| S15 | Esc: 清空并回列表 (路径框里的搜索框先清空) | sort_filter.rs:486-497, :525-550 | 有 (HX-UI SearchField 清空, 不回列表) | 已补: `SearchBox escaped` → `SearchController::reset` + 焦点回列表 |
| S16 | ↓: 列表获得焦点, 选第一项 (或保留光标) | sort_filter.rs:659-680 | 有 (只给焦点) `qml/Main.qml:234` | 已补: 没有当前项时选第一项 |
| S17 | Enter: 空框 = 进入搜索选项; 有字 = 打开光标处 (或第一项) | sort_filter.rs:452-485 | 不一致: 总是打开第一项 `qml/Main.qml:235` | 已补 |
| S18 | Alt+↓ 打开搜索选项 | scope.rs:66-75 | 缺 | 已补 |
| S19 | 整台电脑范围 (Ctrl+K, 全局热键), 索引状态、重建、后台服务 | global_search.rs:5-27; commands.rs:409-425; scope.rs | 缺 | 不做: 需要整盘文件名索引服务 (arke_core::index_service), 默认关闭; 选项里显示为灰的 "整台电脑 · 尚未开启" |
| S20 | 导航到别的文件夹 = 清空筛选并退出搜索 | navigation.rs:338-343 | 不一致: 只在窗口重新激活时清空 `qml/Main.qml:174` | 已补: `SearchController::setFolder` → `reset` |
| S21 | F5 刷新时子文件夹搜索重新遍历 | navigation.rs:1003-1007 | 缺 | 已补: `win.refresh()` → `SearchController::refresh` |
| S22 | "在此文件夹中搜索" (文件夹右键) = 以它为根的子文件夹搜索 | scope.rs:450-470 `search_in_folder` | 缺 | 已补: `SearchController::searchIn` (菜单项属 s13, 可直接调用) |
| S23 | 框有焦点时所搜窗格描边 | top_bar.rs:13 | 缺 | 不做: 依赖分屏 (s9) |
| S24 | 搜索历史下拉 | search_history.rs | 缺 | 不做: 原写作 "搜索历史下拉" 有误 — search_history.rs 是给 "整台电脑" 搜索按打开频率排序的 frecency 记录, 没有下拉; 依赖 S19 的索引 |
| S25 | 恢复标签页时带回上次的搜索 | kept_search.rs | 缺 | 不做: 依赖会话/标签恢复 (s9) |
| S26 | 宽度随文字增长、状态切换时滑动 | top_bar.rs:340-379 | 缺 | 已补: `TitleRow.qml` 静止时 45 % 行宽 (280-600), 输入时随文字 (`SearchBox.contentWidth`) 向两侧空处变宽、不压按钮 (layout.rs:526 `search_width`), 进出输入状态时缓动 (top_bar.rs:345 `search_box_width`) |
| S27 | 各页面 (回收站等) 共用搜索框接口 | page_filter.rs:5-17 | 缺 | 不做: Erabu 没有这些页面 |
| S28 | "相近结果": 完全匹配之后一行收起的 "相近结果", 点开才找字母按顺序出现 (模糊) 的名字; 一个完全匹配都没有时直接列出, 上方注明 "没有完全匹配的项目，改为显示相近结果"; 1-2 个 ASCII 字母的词只按原样 | explorer/similar.rs:5-23; index_query.rs:281 `NameMatch::Similar`, :1020 `fuzzy_text`, :1041 `has_similar`; locales/browse.yml:3479, :3497 | 缺 | 已补: `SearchQuery::similarMatches` / `hasSimilar` (字母按序, 也看拼音拼写), `SubfolderSearch::start(..., similar)`, `SearchController.similar` ("closed" / "open" / "only") 与 `openSimilar()`, `SearchResults.qml` 列表下的 similarRow 与上方的 similarOnlyNote; 按 nucleo 打分排序不做 (S14); "此文件夹" 筛选里的相近结果属列表区域 (s12) |
| S29 | 子文件夹搜索在慢速挂载盘上关掉后立即停 | core/src/search.rs (取消标志, 每项检查) | 不一致: 整个文件夹一次 `entryInfoList` 读完才看取消 | 已补: `SubfolderSearch` 逐项读 (QDirIterator), 每次碰盘 (进文件夹、读一项、stat) 前查取消, 名字不匹配不 stat; 应用退出后不再投递 |

## T. 标题行与窗格行按钮

| # | Arke 元素 / 交互 | Arke 出处 | HX-Erabu main | 本 PR |
|---|---|---|---|---|
| T1 | 标题行左侧: 后退 / 前进 / 刷新 (标签在上方时) | top_bar.rs:7-9; bar_layout.rs:104-177; workspace/rail.rs:600-660 | 不一致: 后退/前进在工具栏行 `qml/Toolbar.qml:39-40`, 无刷新按钮 | 已补: `TitleRow.qml` |
| T2 | 后退启用条件 = 本窗格历史可退 | navigation.rs:681-694 `nav_state`/`can_go` | 有 `Picker.canBack` | 有 |
| T3 | 后退/前进提示写目标文件夹 "后退到“src”（Alt+←）" | workspace/nav.rs:392-427 `nav_tip`; locales/browse.yml:136-190 | 缺 | 已补: `TitleRow.tipFor` |
| T4 | 右键后退/前进 = 历史菜单, 近的在前, 最多 15 个, 选中跳过中间的 | bar_layout.rs:112-121, :131, :144; workspace/nav.rs:342-388; navigation.rs:894-952; explorer.rs:1503 | 缺 | 已补: `Picker::history/goHistory`, `TitleRow.showHistory` |
| T5 | 刷新 (F5 / Ctrl+R): 重读文件夹, 搜索中重新遍历 | navigation.rs:983-1008; commands.rs:426-431 | 有 (F5, 压缩包内禁用) `qml/Main.qml:155` | 已补: 按钮 + `win.refresh()` |
| T6 | 编辑布局的笔 (拖动重排按钮、隐藏按钮、Shift+Alt+方向键移动) | bar_layout.rs:26-38, :178-309; toolbar.rs:22-24; layout.rs | 缺 | 不做: 整套可排布局编辑器 (layout/*, workspace/arrange.rs) 不在本区域, 另开 issue |
| T7 | 侧栏开关按钮 + Ctrl+B "折叠或展开侧边栏" | workspace/rail.rs:660-680; commands.rs:297-301; locales/workspace.yml:2936 | 缺 | 已补: `TitleRow` 按钮 → `Sidebar.railed`, Ctrl+B 在 `SidebarPane` (同一状态, 收成图标列; sidebar.md E6) |
| T8 | 标题行空白处拖动窗口、双击最大化 | top_bar.rs:549-600 `title_drag` | 有 (HX-UI TitleBar) | 有 |
| T9 | 窗口按钮 (最小化 / 最大化 / 关闭) 在最右 | top_bar.rs:500-511; view/buttons.rs `caption_group` | 有 (HX-UI AppWindow) | 有 |
| T10 | 操作进度环在标题行 | top_bar.rs:476-479 `render_op_center` | 不一致: 任务面板在列表右下 `qml/FileUi.qml` | 不做: 属 s13 文件操作 |
| T11 | 管理员盾牌 | top_bar.rs:56-78 | 缺 | 不做: Windows 专属 |
| T12 | 窗格行: 上级按钮 "上一级（Alt+↑）", 有父文件夹才启用 | top_bar.rs:641-648; navigation.rs:955-980; commands.rs:367-372 | 有 `qml/Toolbar.qml:41` (在 "最近" 里禁用) | 已补: `PaneBarState::canUp` + `PaneRow.qml` |
| T13 | 从驱动器根上级 = 主页 | navigation.rs:965-968 | 缺 | 不做: 无 Home 页 (s16) |
| T14 | 无选中时: 粘贴 (剪贴板有文件且文件夹可写) / 新建文件夹 (列出的是文件夹、非搜索、压缩包可改) | context_bar.rs:241-270 `folder_buttons`/`can_new_folder`, :327-364 | 缺 | 已补: `PaneBarState::actions` |
| T15 | 有选中时: 新建文件夹、打开、重命名 (仅 1 项)、剪切、复制、删除 (红色); 顺序即折叠顺序 | context_bar.rs:535-610, :626-700, :1127-1224 `hide_order` | 缺 | 已补 |
| T16 | 不可修改的压缩包里只留不改动的按钮 (打开、复制) | context_bar.rs:582-590, :1169-1174 `changes` | 缺 | 已补 (`inArchive`) |
| T17 | 分屏两侧不同文件夹: 移动到 / 复制到另一侧 (带名字) 替代常规按钮 | context_bar.rs:1206-1213, :1363-; locales/browse.yml:1944-1962 | 缺 | 已补 (状态): `peer` 时给出 `moveToPeer/copyToPeer`; 按钮外观与动作随 s9 分屏 |
| T18 | Shift+单击删除 = 永久删除 (先确认) | context_bar.rs:522-531 | 缺 | 已补: `actionClicked("delete", Shift)` → `fileUi.run("delete")` |
| T19 | 放不下的按钮收进 "⋯ 更多操作" | context_bar.rs:1226-1260; fold.rs | 缺 | 已补: `PaneBarState` fold (explorer/fold.rs): 路径栏保留行宽 40 % (240-520), 其余放不下时先把排序收进 "⋯", 再按 hide_order 逐个收选中项按钮 (新建文件夹先, 删除最后); 未选中时粘贴/新建文件夹不收, "⋯" 在视图工具里; "⋯" 打开选中项或文件夹的右键菜单 (context_bar.rs:1226 `more_button`), `PaneRow.qml` moreButton / moreViewButton |
| T20 | 解压按钮 (压缩包里) | context_bar.rs:285-298 | 不一致: Erabu 压缩包有自己的菜单 | 不做: 属 s15 |
| T21 | 排序 ▾: 列 (名称/修改日期/类型/大小) 与方向 (递增/递减); 新列按 starts_ascending | sort_flyout.rs; sortopts.rs:494-560, :605; core/sort.rs:50-57; locales/settings.yml:3896-4256 | 缺 (只能点表头) | 已补: `PaneRow.qml sortMenu` |
| T22 | 排序里的文件夹位置、分组、"也应用到子文件夹" | sortopts.rs:880-900; locales/menus.yml:1055-1181 | 缺 | 不做: 列表分组/文件夹顺序属 s12 |
| T23 | 视图 ▾: 布局 (详细信息/列表/图标/分栏/照片)、图标大小滑条、行密度、开关 (分组/树/隐藏项目/扩展名) | viewopts.rs:1-150; toolbar.rs:544-560 | 不一致: 列表/网格分段控件 + 眼睛按钮 `qml/Toolbar.qml:69-80` | 已补: 详细信息 / 超大·大·中·小图标 (Ctrl+Shift+1-4 的四档) / 显示隐藏的项目; 列表·分栏·照片视图、滑条、密度、分组、树、扩展名不做: 视图本身属 s12 |
| T24 | 预览窗格开关, 提示 "预览窗格（Space 快速预览）" | context_bar.rs:1315-1333; locales/menus.yml:3220 | 有 (提示 "预览 (F3)") `qml/Toolbar.qml:93-98` | 已补: 只发 `previewToggleRequested` |
| T25 | 拆分开关 "拆分为两个窗格" / "取消拆分", 文件夹拖到上面 = 并排打开 | context_bar.rs:1335-1362, :427-446; locales/menus.yml:226-244 | 缺 | 已补: 只发 `splitToggleRequested`; 拖放打开属 s9 |
| T26 | 同步浏览、比较开关 (分屏) | context_bar.rs:412-424 | 缺 | 不做: 属 s9 |
| T27 | 窗格行 F6 键盘: ←→ Home End 在按钮间移动, Space/Enter 按下, Esc 回列表, Shift+F10 按钮菜单 | toolbar.rs:1-24, :318-375 | 缺 | 已补: `PaneRow.qml` focusButtons() + Keys: ←→ 在按钮间, Home/End 首尾, Space/Enter 按下, Esc 回列表 (toolbar.rs:318 `toolbar_key`); Shift+F10 打开的是布局编辑菜单 (`open_bar_menu`, bar_layout.rs) 不做, 同 T6 |
| T28 | 排序/视图弹出层的键盘 (↑↓ Tab 循环, ←→ 改图标大小, Esc 回按钮) | toolbar.rs:380-700 | 有 (HX-UI Menu 自带 ↑↓ Enter Esc) | 有 |
| T29 | 右键窗格行空白 = 编辑布局菜单 | top_bar.rs:656-658; bar_layout.rs | 缺 | 不做: 同 T6 |

## K. 快捷键 (本区域)

| # | 键 | Arke 出处 | HX-Erabu main | 本 PR |
|---|---|---|---|---|
| K1 | Alt+← / Alt+→ / 浏览器后退前进键 | commands.rs:377-390 | 有 `qml/Main.qml:161-162`, Picker eventFilter | 有 |
| K2 | Alt+↑ 上一级; 列表里 Backspace | commands.rs:367-372 | 有 `qml/Main.qml:158-160` | 有 |
| K3 | Ctrl+L / Alt+D 编辑路径 | commands.rs:391-396 | 有 | 有 |
| K4 | 路径框里 Alt+↓ / F4 最近位置 | path_bar.rs:104-106 | 缺 | 已补 |
| K5 | Ctrl+F 本文件夹 (已在框里搜子文件夹时回到本文件夹, 文字保留) | commands.rs:397-402; sort_filter.rs:564-586 | 有 (只聚焦) | 已补 |
| K6 | Ctrl+Shift+F 含子文件夹 | commands.rs:403-408; sort_filter.rs:615-623 | 缺 | 已补 |
| K7 | Ctrl+K 整台电脑 | commands.rs:409-414 | 缺 | 不做 (S19) |
| K8 | Alt+S 本文件夹 ↔ 含子文件夹 | commands.rs:432-437; sort_filter.rs:635-648 | 缺 | 已补 (仅浏览模式) |
| K9 | F5 / Ctrl+R 刷新 | commands.rs:426-431 | 有 (压缩包里禁用) | 已补: 不再禁用 (压缩包里只刷新搜索; 压缩包重读属 s15) |
| K10 | Ctrl+B 侧栏 | commands.rs:297-301 | 缺 | 已补 |
| K11 | Ctrl+H 隐藏项目 | commands.rs:438-443 | 有 | 有 |
| K12 | F6 / Shift+F6 区域循环 (含窗格行) | commands.rs:303-312 | 缺 | 已补: F6 / Shift+F6 列表 → 侧栏 (显示时) → 路径栏 → 窗格行按钮 → 搜索框 → 列表 (sidebar_keys.rs:569 `step_region`, Region::ORDER :1095): 顺序在 `PaneBarState::nextRegion` (C++ 测), `components/toolbar/RegionFocus.qml` 找焦点并交过去, 离开路径栏取消输入; 侧栏里的方向键归侧栏区域; 进侧栏调 `SidebarPane.focusSidebar()`, 收成图标列时跳过 (sidebar_keys.rs:354; 侧栏 #61, sidebar.md K8) |
| K13 | 拆分无默认键 | commands.rs:274-276 | 缺 | 有 (不绑键) |
| K14 | 预览窗格无默认键 (Space 是快速预览) | context_bar.rs:1317-1321 | 不一致: F3 `qml/Main.qml:168` | 不做: F3 是用户已有习惯, 保留, 改为发 `previewToggleRequested` (窗口/预览 PR 决定) |

## 统计

(按每行最后一列自动统计)

- P 45 行: 有 1, 已补 38, 不做 6
- S 29 行: 已补 21, 不做 8
- T 29 行: 有 4, 已补 17, 不做 8
- K 14 行: 有 5, 已补 7, 不做 2

合计 117 行: 有 10, 已补 83, 不做 24, 缺 0。
