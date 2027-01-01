# 压缩包: 作为文件夹浏览 / 解压 / 压缩 / 改 zip / 默认程序 — Arke 对照表

对照的 Arke 版本: `df73254`. 行号指该版本 (`crates/app/src/**` 省略前缀, `core/` = `crates/core/src/`).
HX-Erabu 行号指本 PR 的提交. Issue #50 (计划 s15).

本区域在 Arke 里散在这些文件, 每个都过了一遍 (下表每行一个可见元素/交互/状态):
`explorer/enter.rs`, `archive_password.rs`, `explorer/menu/archive.rs` + `menu/archive/admin.rs` + `menu/archive/run.rs`,
`explorer/extract_undo.rs`, `explorer/packed.rs`, `properties/archived.rs`, `explorer/menu/build.rs:775-781, 820-971`,
`explorer/view/context_bar.rs:287-299`, `prefs.rs:378` (`Col::OF_ZIP`), `open_request.rs:33-50`, `explorer/drop_policy.rs`
(`DestKind::FixedArchive`), `explorer/facts.rs:180-195`, `explorer/path_edit.rs:220-236`, `explorer/selection.rs:665-706, 1144-1152`,
`remote_shell/archive_ops.rs`, `core/archive/edit.rs`, `platform/linux/takeover.rs`.

本 PR 的结构 (逻辑/UI 分开):

| 层 | 文件 | 作用 |
|---|---|---|
| 逻辑 | `src/core/ZipEdit.{h,cpp}` | 改 zip (Arke `core/archive/edit.rs`): 放入/删除/改名/移动/新建文件夹, 一次操作一次重写; 副本改完读回再 rename 替换; `Stamp` 拒绝打开后被改过的文件; `Unchangeable` 原因; `Clash` Fail/Skip/Replace |
| 逻辑 | `src/core/ArchiveNames.{h,cpp}` | 压缩包名 (`zip_stem_for_targets`), 解压文件夹名 |
| 逻辑 | `src/core/PeerFolder.{h,cpp}` | "另一个窗格" 的文件夹 (窗口骨架区域调 `setPeerFolderLookup`) |
| 逻辑 | `src/core/ArchiveDefaults.{h,cpp}` | 压缩包默认程序 (mimeapps.list 注册/还原, 借 Arke folder_handler 机制) |
| 逻辑 | `src/app/ArchiveBrowser.{h,cpp}` | 一个窗格的压缩包: 列表、密码、取出、改 zip、冲突询问、嵌套压缩包、每窗格注册表 `holding()` |
| 逻辑 | `src/app/ArchiveMenu.cpp`, `CompressActions.cpp`, `StandardMenu.cpp` (`MenuWhere::InZip`) | 右键菜单各行 |
| 逻辑 | `src/app/Picker*.cpp` | 导航 (`navigateTyped` 路径栏尾斜杠), `opensHere` |
| UI | `qml/components/archive/ArchiveAskDialog.qml` | 密码 / 冲突 / 压缩炸弹 询问对话框 (内容是 `qml/ArchivePrompt.qml`) |
| UI | `qml/components/archive/ExtractToDialog.qml` | 解压到… 选文件夹 |
| UI | `qml/components/archive/ExtractAllButton.qml` | 工具栏 "解压" (context_bar extract_button) |
| UI | `qml/components/archive/ArchiveColumns.qml` | zip 独有列: 压缩后大小 / 比率 |
| UI | `qml/components/archive/ArchivePane.qml` | 窗格 ↔ 窗口的信号转接 (预览、提示、解压到…) |
| UI | `qml/components/archive/FixedArchiveDrop.qml` | 拖到不能改的压缩包上: "无法更改此压缩文件" 卡片, 拒收 |
| 挂载 | `qml/Main.qml`, `qml/Toolbar.qml`, `qml/FileUi.qml` | 只加组件挂载与一两行属性 |
| 测试 | `tests/tst_zipedit.cpp`, `src/app/tests/tst_archivebrowse.cpp`, `tst_extractui.cpp`, `tst_compressui.cpp`, `tests/tst_integration.cpp` | 控制器 QtTest + 组件 offscreen 实例化 |

状态: **有** = 本 PR 前已有且一致; **已补** = 本 PR 做了; **不一致** = 做了但与 Arke 有差别 (写明); **缺** = 没做;
**依赖 #区域** = 要别的区域的 PR 先落地; **不做** = 不迁 (原因). **自有** = 用户自有特性 (BRIEF 硬规矩 2), 保留.

## 1. 进入压缩包 (enter.rs, open_request.rs, path_edit.rs, selection.rs)

| # | Arke 元素 / 交互 | Arke 位置 | HX-Erabu 现状 | 本 PR |
|---|---|---|---|---|
| 1.1 | 双击压缩包: 系统没有别的默认程序 (或默认是自己/文件管理器) 就进入, 否则交给默认程序 | enter.rs:5-9, 89-93 `opens_here`, 162-196 `arrived_at_archive`/`archive_opens` | 有: `Picker::opensHere` Picker.cpp, `openFiles` PickerFlow.cpp | 有 |
| 1.2 | 设置 "压缩包都作为文件夹打开" (#2069) | enter.rs:7-8 | 有: `Picker.archivesAsFolders` | 有 |
| 1.3 | 菜单 "作为文件夹打开": 所选都是 Arke 能读的压缩包时出现, 无论默认程序都进入 | build.rs:821-827, enter.rs:150-160 | 已补: `archive.open` ArchiveMenu.cpp:129, `ArchiveBrowser::openAsFolder` | 已补 |
| 1.4 | 多个压缩包 "作为文件夹打开" 各开一个标签 | enter.rs:150-160 | 只进第一个 | 依赖 #47 窗口 (标签页) |
| 1.5 | 路径栏输入 `a.zip/` (尾斜杠) 总是进入; 不带斜杠按双击规则 | path_edit.rs:224-229, enter.rs:42-48 `typed_as_folder` | 以前不看斜杠, 总是进入 | 已补: `Picker::navigateTyped` PickerFlow.cpp, Main.qml PathBar `onActivated` |
| 1.6 | 路径穿过压缩包 (`a.zip/photos`) 直接进到包里那一层 | enter.rs:61-69 `place_through`, 197-211 `go_on_to` | 有: `splitArchivePath`, `ArchiveBrowser::show` | 有 |
| 1.7 | 命令行/"用 Arke 打开" 给一个压缩包或穿过它的路径: 当作包里的位置打开, 不管默认程序; 最多等 1 s 探测 | open_request.rs:33-50 `into_archive`, `ARCHIVE_PROBE_WAIT` | 有: PickerFlow.cpp:66-75 (`force` + navigate, 含伪装包) | 不一致: 没有 1 s 超时 (本地盘同步探测) |
| 1.8 | Ctrl+Enter / 中键 / "在新标签页打开" 用在压缩包上: 进入到新标签 | enter.rs:95-124 `open_archives_in`, selection.rs:665-671 | 缺 | 依赖 #47 窗口 |
| 1.9 | "在另一侧打开" 压缩包: 进到分屏另一侧 | selection.rs:698-704 `EnterIn::Split` | 缺 | 依赖 #47 窗口 |
| 1.10 | 行上的 "在新标签页打开" (中键一行) 对压缩包 | selection.rs:1144-1150 `open_row_in_tab` | 缺 | 依赖 #47 窗口 |
| 1.11 | `.lnk` 快捷方式当文件夹 | enter.rs:71-87 | — | 不做: Windows 专有 |
| 1.12 | 服务器/手机上的压缩包不能进入 | enter.rs:35-40 `as_folder` (`off_disk`) | HX 只有本地盘 (gvfs 挂载点也是本地路径) | 不做: 没有远程位置 |
| 1.13 | 压缩包内的嵌套压缩包: 取出副本再进入 | packed.rs:88-90 (`enter`) | 以前交给默认程序打开缓存副本 | 已补: `ArchiveBrowser` Fetch 完成时 `m_entersHere` → 进入缓存副本. 不一致: 路径栏显示缓存路径, "上一级" 回到缓存目录而不是外层包 |

## 2. 包里的文件: 打开 / 预览 / 打开方式 / 拖出 (packed.rs, dnd.rs)

| # | Arke 元素 / 交互 | Arke 位置 | HX-Erabu 现状 | 本 PR |
|---|---|---|---|---|
| 2.1 | 打开包里的文件: 一次性解到下载缓存, 程序拿到副本 | packed.rs:5-6, 28-49 `open_packed`, 91-157 `with_copies` | 有: `ArchiveBrowser::open` → `fetch(Purpose::Open)` | 有 |
| 2.2 | 第一次打开包里文件时提示 "打开的是副本, 更改不会保存回包里" | packed.rs:200-218 `say_copies_stay_copies` | 有: ArchiveBrowser.cpp `told` (saidCopy) | 有 |
| 2.3 | 包里文件的 "打开方式" → 某程序: 用该程序打开副本 | packed.rs:70-87 `open_packed_with` | 以前把虚拟路径直接交给程序 (打不开) | 已补: `FileActions::openWith` → `ArchiveEditor::copies` → `ArchiveBrowser::withCopies` |
| 2.4 | 包里文件的 "选择其它程序…" | packed.rs:51-68 `choose_app_for_packed` (Windows 对话框) | 以前同上 | 已补: `openWithOther` 对副本调 KDE/portal 选择器 |
| 2.5 | 取副本要密码时先问密码 | packed.rs:91-157, 159-188 `give_password`/`want_password` | 有: `fetch` → `ask("fetch")` | 有 |
| 2.6 | 预览窗格看包里文件 (先取出) | packed.rs:159-188 | 有: `ArchiveBrowser::preview` | 有 (预览窗格本身见 #47 预览区域) |
| 2.7 | 新文件放哪: 包里的项目 → 包所在的文件夹 | packed.rs:190-198 `folder_on_disk` | 有: 压缩时 `CompressActions` 用包所在文件夹 | 有 |
| 2.8 | 拖出到本窗口/另一窗格的文件夹: 取出 (从可改 zip 拖出可移动) | dnd.rs:1335-1350, archive_ops.rs:586-641 `take_out` | 有: `dropFiles` → `FileActions::transfer` → `takeOut` | 有 |
| 2.9 | 从不能改的压缩包拖出只复制, 不移动 | dnd.rs:1340-1350 | 有: `takeOut` (`!changeable()` 不删) | 有 |
| 2.10 | 拖出到别的程序: 虚拟文件 | dnd.rs:640-680 `stage_remote`, shell.rs:1552-1557 (非 Windows 返回 None) | 行的 `text/uri-list` 是不存在的虚拟路径 | 不做: Arke 在 Linux 上也没有 (`archive_items` 只有 Windows shell 实现) |
| 2.11 | 要密码的包拖出到别的程序: 拖拽留在 Arke 内 | dnd.rs:281-283 `locked` | — | 不做: 同 2.10 |

## 3. 密码 (archive_password.rs)

| # | Arke 元素 / 交互 | Arke 位置 | HX-Erabu 现状 | 本 PR |
|---|---|---|---|---|
| 3.1 | 对话框标题 "输入密码", 说明 "“name”受密码保护" | archive_password.rs:177-193 | 有: `qml/ArchivePrompt.qml` 密码卡 | 有 |
| 3.2 | 密码错: 对话框立即重出, 说 "密码不正确, 请重试", 输入清空, 不播打开动画 | archive_password.rs:10-12, 42, 73-75, 206-213 | 有: `attempt` > 0 文案 | 不一致: 没有 "重出不播动画" 区分 (HX-UI Dialog 无此参数) |
| 3.3 | Enter 确定, Esc 取消; 打字清掉 "密码不正确" | archive_password.rs:127-146 | 有 (ArchivePrompt) | 有 |
| 3.4 | 空密码按确定: 焦点回到输入框 | archive_password.rs:146-157 | 有: ArchivePrompt.qml `pw.forceActiveFocus()` | 有 |
| 3.5 | 按钮文字: 解压时 "解压", 打开包里东西时 "确定" | archive_password.rs:79, 120-125 `for_opening` | 一个文案 | 不一致 (小) |
| 3.6 | 密码只在内存, 不记日志不保存 | archive_password.rs:8-10 | 不一致: HX 有密码库记忆 | 自有: 密码嗅探+记忆 (BRIEF 例外) |
| 3.7 | 管理员解压停在密码上, 给了密码继续以管理员身份 | archive_password.rs:46, admin.rs:325-330 | — | 不做: 见 5.x 管理员 |

## 4. 解压 / 压缩 菜单与任务 (menu/archive.rs, build.rs, context_bar.rs, run.rs)

| # | Arke 元素 / 交互 | Arke 位置 | HX-Erabu 现状 | 本 PR |
|---|---|---|---|---|
| 4.1 | 一个压缩包: "解压到“name/”" | build.rs:886-896 | 已补: `archive.extractSubdir` ArchiveMenu.cpp:135-142 | 已补 |
| 4.2 | 一个压缩包: "解压到此处" | build.rs:897-901 | 已补: `archive.extractHere` ArchiveMenu.cpp:144 | 已补 |
| 4.3 | 多个压缩包: "分别解压到各自的文件夹" + "解压到此处", 一个接一个 (#407) | build.rs:902-916, archive.rs:83-106 | 已补: 同一行文案随数量变 (ArchiveMenu.cpp:142) | 不一致: 多个任务并行跑, 不是一个标签一条队列 |
| 4.4 | 包里空白处右键: "解压到“name/”" (整个包, 放包旁边) | build.rs:775-781, archive.rs:186-206 `archive_to_extract`/`extract_all` | 已补: `archive.extractAll` ArchiveMenu.cpp:195-203 | 已补 |
| 4.5 | 上下文栏按钮 "解压" (在包里时出现) | context_bar.rs:287-299 | 已补: `ExtractAllButton.qml`, Toolbar.qml:55 | 已补 |
| 4.6 | 嵌套包/搜索里没有 "整个解压" | archive.rs:186-195 | 已补: 嵌套副本 `archive_to_extract` 仍给 (解到缓存旁) | 不一致: 嵌套时仍显示 |
| 4.7 | "压缩为“name.zip”" (名字: 一项用自己的名, 多项用文件夹名, 同名不同扩展名用该名) | build.rs:934-947, archive.rs:738-788 | 已补: `archive.compressZip` CompressActions.cpp:62-70, `ArchiveNames.cpp` | 已补 (tst_zipedit namesForCompressing) |
| 4.8 | 搜索结果里不给压缩 | build.rs:933 | 有: 搜索区域模式下 `MenuWhere` | 有 |
| 4.9 | 包里的项目压缩: 先取出, zip 放包所在文件夹 | archive.rs:335-338 | 有: CompressActions.cpp | 有 |
| 4.10 | "移动到新文件夹" | build.rs:948-952 | 菜单区域 | 依赖 #49 菜单/文件操作 |
| 4.11 | 分屏: "解压到另一个窗格" (所选都是压缩包, 另一侧在本机盘且不在包里) | build.rs:961-968, archive.rs:233-258 | 已补: `archive.extractToPeer` ArchiveMenu.cpp:160 + `PeerFolder` | 依赖 #47 窗口 (要调 `setPeerFolderLookup` 才出现) |
| 4.12 | 分屏: "压缩到另一个窗格" | build.rs:969-971, archive.rs:260-266 | 已补: `archive.compressToPeer` CompressActions.cpp:74 | 依赖 #47 窗口 (同上) |
| 4.13 | 解压/压缩进度在操作中心, 可取消 | archive.rs:5-7, 38-41, 122-131, 730-736 | 有: `ArchiveTasks` + TaskPanel | 有 |
| 4.14 | 新文件夹/zip 名已占用时加编号 ("name (2)"), 也避开本标签排队任务将要占的名字 | archive.rs:43-45, 178-184 `free_folder`, 420-437 `taken_names` | 有: `extractDestination` 加编号 | 不一致: 不看排队中任务的名字 |
| 4.15 | 解压进已有文件夹 ("此处") 遇到同名: 保留两者/替换/跳过 | run.rs:173-250 | 有: ArchivePrompt 冲突卡 (覆盖/跳过/保留两者, 之后都这样) | 有 |
| 4.16 | SSD 上多线程解压, 机械盘单线程 | archive.rs:111-120 `archive_workers` | — | 不做: 引擎 (libarchive/7zz) 自己决定 |
| 4.17 | "可能已损坏 / 读不了此格式" 的错误文案 | archive.rs:132-163 | 有: 引擎 message | 不一致: 文案来自引擎 |
| 4.18 | Windows 10 不支持的格式的说法 + 打开按钮 | archive.rs:145-156, 860-880 | — | 不做: Windows 专有 |
| 4.19 | 解压到… (选文件夹) | — (Arke 无) | 有: `ExtractToDialog.qml`, `archive.extractTo` | 自有: 压缩包右键菜单 (BRIEF 例外) |
| 4.20 | 压缩为 7z / 压缩到… / 解压选中的 / 预览 | — (Arke 无) | 有: CompressActions.cpp:84-95, ArchiveMenu.cpp:172-186 | 自有: 压缩包右键菜单 |

## 5. 管理员文件夹 (menu/archive/admin.rs)

| # | Arke 元素 / 交互 | Arke 位置 | HX-Erabu 现状 | 本 PR |
|---|---|---|---|---|
| 5.1 | 解压/压缩到只有管理员能改的文件夹: 先拒, 卡片问 "需要管理员权限", 继续后在自己的临时夹做完再以管理员移过去 | admin.rs:5-11, 29-54, 75-93, 143-275, 285-330 | 没有: 直接报权限错 | 不做: Linux 上 Arke 的 admin.rs 走 pkexec; HX 本机红线不跑提权, 且用户没要求. 记为缺口 |
| 5.2 | 启动时清理自己留下的隐藏临时夹 | admin.rs:95-141 | — | 不做 (随 5.1) |

## 6. 撤销解压 / 压缩 (extract_undo.rs, archive.rs:534)

| # | Arke 元素 / 交互 | Arke 位置 | HX-Erabu 现状 | 本 PR |
|---|---|---|---|---|
| 6.1 | Ctrl+Z 撤销解压: 新建的文件夹进回收站, 仅当里面东西都没被改过 | extract_undo.rs:5-6, 27-77, 98-137 | 缺 | 依赖 #49 菜单/文件操作 (撤销栈 `FileActions::m_undo`) |
| 6.2 | 解压进已有文件夹的: 撤销说 "无法撤销", 不去撤销它前面那一步 | extract_undo.rs:8-10, 85 (`push_blocked`) | 缺 | 依赖 #49 |
| 6.3 | 撤销压缩: 删掉生成的 zip | archive.rs:534 | 缺 | 依赖 #49 |
| 6.4 | 撤销对 zip 的改动 (放入/改名/移动的反向) | archive_ops.rs:15-17, 238-300; edit.rs `ChangeSummary::undo` | 缺: `ZipEdit::Summary` 不给反向操作 | 依赖 #49 (撤销栈) + 缺 (反向操作列表) |

## 7. zip 作为文件夹可改 (core/archive/edit.rs, remote_shell/archive_ops.rs, facts.rs)

| # | Arke 元素 / 交互 | Arke 位置 | HX-Erabu 现状 | 本 PR |
|---|---|---|---|---|
| 7.1 | 只有 zip 能改; 其余格式/分卷/前面有程序/嵌套/签名/未知/多密码 → 说原因 | core/archive.rs:368-401 `Unchangeable` | 已补: `zipedit::Unchangeable` {Format, Split, Program, Nested}, `reason()` | 不一致: Signed / Unknown / Passwords 三种没有 (7zz 替换不破坏签名检查不到; 多密码由 7zz 报错) |
| 7.2 | 嵌套压缩包不能改 (`Unchangeable::Nested`) | core/archive.rs:389 | 已补: `ArchiveBrowser::nested()` → `fixedReason` | 已补 |
| 7.3 | 一次操作只重写一次; 原文件从不写, 副本完成、读回后 rename 替换; 出错/取消删副本 | edit.rs:5-23 | 已补: ZipEdit.cpp `change()` (7zz d/rn/a 在副本上) | 不一致: 用 7zz 而不是逐字节拷贝条目 (7zz 同样原样搬未改条目) |
| 7.4 | 必须是列出时那个文件 (`ArchiveStamp`), rename 前再看一次 | edit.rs:20-22 | 已补: `Stamp`, 前后各查一次 | 已补 (tst_zipedit refusesAChangedFile) |
| 7.5 | 保留原文件权限位 | edit.rs:25-28 | 已补 | 已补 |
| 7.6 | 放入时链接不放、读不了的列出 (`skipped`), 搬入时这些原件不删 | edit.rs:57-66, 126-128 | 已补: `mirror`, `Summary::skipped`, changeZip 不删 | 已补 |
| 7.7 | 同名冲突 `Clash`: Fail 全不改 / Skip 留包里的 (文件夹合并) / Replace 替换文件 (文件夹合并), 文件夹不被文件替换; 名字不分大小写 | edit.rs:90-103, 761-889 | 以前只有 Fail (报 "已存在") | 已补: `zipedit::Clash`, `Summary::kept`; `ArchiveBrowser::settleClashes` 逐个问 (跳过/覆盖/保留两者, 之后都这样), Esc 全不改 (tst_zipedit clashes) |
| 7.8 | 搬入 (剪切粘贴/拖入) 时被 Skip 留下的项原件不删 | archive_ops.rs:12-14, edit.rs:133 | 已补: changeZip 看 `kept` | 已补 |
| 7.9 | 删除包里项目 (无回收站, 确认) | archive_ops.rs:670-741 | 已补: `removeItems` | 已补 |
| 7.10 | 改名 / 包内移动 / 新建文件夹 / 新建文件 | archive_ops.rs:742-804 | 已补: `renameItem`, `moveInside`, `makeFolder`, `makeFile` | 已补 |
| 7.11 | 包内复制 (取出到暂存再放回) | archive_ops.rs:805-855 `stage` | 已补: `copyInside` | 已补 |
| 7.12 | 从服务器/另一个包放入: 先暂存 | archive_ops.rs:11 | 另一包: 取出再放 (`copyInside` 同路) | 有 (无服务器) |
| 7.13 | 菜单里改动类行只在可改的 zip 里出现 (`MenuWhere::InZip`) | build.rs 各 `where` | 已补: MenuRegistry.h:22-28, StandardMenu.cpp:83-118 | 已补 |
| 7.14 | 拖到不能改的压缩包上: 卡片 "无法更改此压缩文件", 什么都不收 | drop_policy.rs:32-33, 449, 692, 875-879 | 以前: 列表 `acceptDrops` 关掉后兜底 DropArea 会跳到被拖的路径 | 已补: `FixedArchiveDrop.qml`, Main.qml 兜底 DropArea 在固定包里关 |
| 7.15 | 空压缩包的文字: 顶层 "这个压缩包是空的"; 可改 zip 里给 "拖进来放入" 提示 | facts.rs:184-195 `empty_archive_texts` | 有: `emptyText` | 不一致: 没有 "可放入" 提示和 "有被略过的项" |
| 7.16 | zip 里显示 zip 独有列 (压缩后大小, 比率) 在其它列之后 | facts.rs:180-183, prefs.rs:377-378 `OF_ZIP` | 已补: `ArchiveColumns.qml`, FolderModel.cpp:146-151 | 已补 |
| 7.17 | 改完: 重新列出, 选中放入/改名的项 | archive_ops.rs:513-585 `landed` | 已补: `zipChanged` 信号 → 选中 | 已补 |

## 8. 属性 (properties/archived.rs)

| # | Arke 元素 / 交互 | Arke 位置 | HX-Erabu 现状 | 本 PR |
|---|---|---|---|---|
| 8.1 | 包里项目的属性: 压缩后大小, 比率 | archived.rs:113-121 | 有: `properties()` packed/ratio | 有 |
| 8.2 | 单个文件: 压缩方法 | archived.rs:123-127 | 缺: 引擎 `Entry` 不带方法 | 缺 |
| 8.3 | 单个文件: CRC-32 | archived.rs:128-130 | 有 | 有 |
| 8.4 | 加密: "需要密码" | archived.rs:132-135 | 有 | 有 |
| 8.5 | 为什么不能改 | archived.rs:136-138 | 缺 | 已补: `properties()["fixed"]`, FileUi.qml 一行 |
| 8.6 | 不解包: 没有缩略图/校验和/属性可改 | archived.rs:5-7 | 有 | 有 |

## 9. 默认程序 (platform/linux/takeover.rs)

| # | Arke 元素 / 交互 | Arke 位置 | HX-Erabu 现状 | 本 PR |
|---|---|---|---|---|
| 9.1 | 设置开着时每次启动重新注册 (把自己放回第一位), 关掉时还原 | takeover.rs:97-150 `follow_registration`/`sync` | 已补: `ArchiveDefaults` register/unregister, 每次安装 (`--install-integration`) 重新抢回 | 不一致 (见下注) |
| 9.2 | 还原时用户之后自己改过的默认不动 | folder_handler.rs (平台) | 已补: `unregisterDefaults` leftAlone | 已补 (tst_integration) |
| 9.3 | 只抢 Arke 在 desktop 文件里声明的类型 | desktop_entry.rs:199 (`MimeType=inode/directory;`) | 已补: packaging/hx-erabu.desktop MimeType 列表 | 不一致 (见下注) |

注 (9.x): Arke 在 Linux 上的 desktop 只声明 `inode/directory`, 接管的是 "打开文件夹", **并不接管压缩包**.
HX-Erabu 把压缩包的默认程序设为自己, 是借用 Arke folder_handler 的同一套机制 (mimeapps.list 记录原值、每次注册抢回、
还原时尊重用户改动) 用在压缩包 MIME 上, 属于用户自有要求 ("压缩包右键菜单"/"作为文件夹浏览" 一族), 不是 Arke 行为.

## 10. 用户自有特性 (保留)

| # | 特性 | HX-Erabu 位置 |
|---|---|---|
| 10.1 | galgame 加密包 / 无视后缀 / 伪装视频 (伪装的 zip 归 `Unchangeable::Program`, 不能改) | ArchiveEngine, `zipedit::of` |
| 10.2 | 密码嗅探 + 记忆 (密码库) | `PasswordVault`, `startSniffing` |
| 10.3 | 压缩包右键菜单 (解压到…, 压缩为 7z, 压缩到…, 解压选中的, 预览) | ArchiveMenu.cpp, CompressActions.cpp |
| 10.4 | 文件名编码选择 (GBK / Shift-JIS / Big5) | `ArchiveBrowser::encodings` |

## 统计

见 PR 正文. 依赖项: #47 窗口 (1.4, 1.8-1.10, 4.11-4.12 的 `setPeerFolderLookup`), #49 菜单/文件操作 (4.10, 6.1-6.4).
