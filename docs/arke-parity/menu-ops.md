# Arke 对比表: 右键菜单与文件操作区 (计划 s13, #49)

Arke rev df73254 (`crates/app/src/**`, `crates/platform/src/linux/**`)。状态: **有** = 本 PR 前已有且一致; **已补** = 本 PR 补上;
**部分** = 本 PR 做了主干, 细节列在备注; **缺** = 未做 (原因); **不做** = 已定不做 (原因)。
HX-Erabu 位置: `FA` = src/app/FileActions.cpp, `SM` = src/core/StandardMenu.cpp, `FU` = qml/FileUi.qml,
`CM` = qml/components/menu/FileContextMenu.qml, `ops/` = qml/components/ops/。

## 1. 菜单的行 (explorer/menu/build.rs:718-1088, menu.rs 的 MenuCommand, locales/menus.yml zh-CN)

| # | Arke 元素 | Arke 位置 | HX-Erabu | 本 PR |
|---|---|---|---|---|
| 1 | 空白处菜单: 新建 ▸ / 粘贴 / 粘贴快捷方式 / 撤销·重做 / 查看 ▸ / 排序方式 ▸ / 刷新 / 在终端中打开 / 收藏 / 属性 | build.rs:728-811 | SM:296-373 | 已补 (行序照 build.rs; tst_menu 按新行序) |
| 2 | 打开 (Open) | build.rs:820 | SM:147 | 有 |
| 3 | 在新标签页中打开 (OpenInNewTab) | build.rs:826 | SM:148 (hasTabs 才显示) | 有; 本项目无标签页时不显示 |
| 4 | 在新窗口中打开 (OpenInNewWindow) | build.rs:835 | SM:197 (canNewWindow) | 已补 |
| 5 | 在分屏中打开 (OpenInSplit) | build.rs:845 | SM:199 (canSplit) | 已补 (行); 分屏窗口本项目尚无 → FileUi.canSplit 默认 false |
| 6 | 打开方式 ▸ (程序 + 选择其他应用 ChooseApp) | build.rs:851, open_with.rs | FA:422 openWithEntries, FA:905 | 有 |
| 7 | 以文件夹方式打开 (OpenAsFolder, 压缩包) | build.rs:856 | ArchiveMenu (用户自有压缩包菜单) | 有 (压缩包 agent) |
| 8 | 解压到 / 解压到此处 / 压缩 (ExtractToFolder/ExtractHere/Compress) | build.rs:863-883 | ArchiveMenu / CompressActions | 有 (压缩包 agent) |
| 9 | 解压到另一窗格 / 压缩到另一窗格 (ExtractToPeer/CompressToPeer) | build.rs:895-900 | ArchiveMenu archive.extractToPeer, CompressActions archive.compressToPeer (#66) | 有 (压缩包 PR #66; 分屏时显示) |
| 10 | 新建文件夹 (NewFolderIn, 单个文件夹) / 新建 ▸ 文件·文件夹 (NewFileIn) | build.rs:908-913 | SM:152 | 有 |
| 11 | 在此文件夹中搜索 (SearchInFolder) | build.rs:921 | SM:167 (canSearch) | 有 |
| 12 | 移到新文件夹 (MoveToNewFolder) | build.rs:931 | SM:184, FA:857 | 已补 |
| 13 | 复制到另一窗格 / 移到另一窗格 (CopyToPeer/MoveToPeer, Alt+C/Alt+M) | build.rs:944-949 | SM:189-191, FA:531 toPeer | 已补 (行与键); 需 Main 给 peerFolder, 现无分屏 → 不显示 |
| 14 | 粘贴到文件夹 (PasteInto) | build.rs:955 | SM:201 | 已补 |
| 15 | 转到链接目标 (GoToLinkTarget) | build.rs:964 | SM:203, FA:867 | 有 |
| 16 | 打开文件位置 / 在新标签页打开文件位置 (搜索结果 OpenHitLocation*) | build.rs:971-984 | SM:205-207 | 已补 (searchMode 时) |
| 17 | 添加到收藏夹 / 从收藏夹中移除 (TogglePin, 文件 file_pin_label) | build.rs:989, 1034 | SM:171, 224; FU isPinned | 已补 (行); 收藏的增删由 places 负责 (viewRequested togglePin) |
| 18 | 在终端中打开 (OpenTerminal) | build.rs:998 | SM:176 | 有 |
| 19 | 复制路径 / 复制相对路径 (CopyPath/CopyRelativePath) | build.rs:1039-1043, commands.rs:468-549 | SM:228 | 部分: 复制路径有; 相对路径只在 Details 树 (本项目无树) → 缺 |
| 20 | 在文件管理器中显示 / 打开 (RevealInExplorer, Linux FileManager1) | build.rs:1061, platform linux/file_manager.rs | SM:231, FA:647 | 已补 |
| 21 | 属性 (Properties, Alt+Enter) | build.rs:1066 | SM:235, FU props | 有 |
| 22 | 更多选项 ▸ (MoreOptions: 其他文件管理器的菜单) | build.rs:1067, 459-477 | SM:247, FA:1430 moreEntries | 已补 (见 §3) |
| 23 | 图标行 剪切 复制 重命名 删除 (MenuEntry::Actions) | build.rs:1069-1085, render.rs:575 | SM:255-259, CM | 已补; Shift+点删除 = 永久删除 |
| 24 | 图标行在菜单向上翻开时放顶部 (#671) | render.rs:465-588 | CM 固定底部 | 缺 (HX-UI Menu 不报告翻转方向) |
| 25 | 撤销“X” / 重做“X” (menu.undo_op / redo_op) | build.rs:761-772 | SM:302-307, UndoStack | 已补 |
| 26 | 查看 ▸ 详细信息/图标 (ViewDetails/ViewIcons) | build.rs:779-787 | SM View | 有 |
| 27 | 查看 ▸ 列/照片 (ViewColumns/ViewPhotos) | build.rs:783-792 | — | 缺 (本项目无该视图, 属视图 agent) |
| 28 | 排序方式 ▸ + 升序/降序 (SortBy/SortDirection) | build.rs:612-642 sort_submenu | SM SortBy (名称 修改日期 类型 大小 \| 递增 递减) | 有; 其后的文件夹顺序与分组依据见 #29 |
| 29 | 分组依据 / 展开·折叠全部组 / 文件夹单独一组 / 文件夹顺序 (GroupBy…FolderOrder) | build.rs:809-826 | — | 缺 (本项目无分组视图) |
| 30 | 刷新 (Refresh, F5) | build.rs:798 | SM:363 | 有 |
| 31 | 添加到暂存架 / 从暂存架移除 (AddToShelf/TakeOffShelf) | build.rs:1050, 1045 | — | 缺 (本项目暂无暂存架) |
| 32 | 标签 ▸ (menu/tags.rs) | tags.rs | — | 缺 (本项目暂无标签) |
| 33 | 自定义命令 (custom_commands.rs) | custom_commands.rs, menu/commands.rs | CustomCommands, FA commandEntries | 有 |
| 34 | 设为桌面背景 (SetBackground) / 导入设置 (ImportSettings) / 搜索网络 (ToggleSearchNetwork) | build.rs:1007-1024 | — | 不做 (已定) |
| 35 | 同步浏览 / 比较 (ToggleSync/ToggleCompare, 分屏) | build.rs:1110-1121 | — | 缺 (无分屏, 属窗口 agent) |
| 36 | 路径栏菜单 复制地址/编辑地址/清除历史 (CopyAddress/EditAddress/ClearHistory) | build.rs:1241-1302 | pathbar agent | 不做 (属路径栏区域) |
| 37 | 预览里 复制文字/全选文字 (CopyText/SelectAllText) | build.rs:1495-1497 | — | 不做 (属预览区域) |
| 38 | 拖放菜单 移动/复制/创建快捷方式/回收/永久删除/取消 (Drop*) | build.rs:1597-1604, drop_parts.rs | ops/DropMenu.qml, FA dropDecision | 已补 (见 §5) |
| 39 | Windows 外壳菜单 (windows_menu.rs, menu_names.rs, menu_pin_looks.rs, warmed.rs, lazy.rs) | 各文件 | — | 不做 (Windows 专有) |
| 40 | 云文件 / 格式化 / 磁盘清理 / 以管理员运行 | build.rs, archive/admin.rs | — | 不做 (已定) |

## 2. 菜单的键与访问键 (menu/access.rs, keys.rs, render.rs, recall.rs, side.rs, submenus.rs)

| # | Arke | 位置 | HX-Erabu | 本 PR |
|---|---|---|---|---|
| 41 | 访问键: 每行一个字母, 中文写在后面 “(X)” (writes_key_after) | access.rs:15-69 | src/core/MenuAccess.cpp; CM labelled() | 已补 |
| 42 | 按字母: 唯一即执行, 多个则循环高亮, Shift 反向 (access_hit) | access.rs:500-640 | FA:371 accessHit; CM pressAccess/keysComponent (菜单与每个子菜单各一组快捷键) | 已补: 顶层与子菜单层 (子菜单字母打开子菜单并高亮首行, 其中字母执行; tst_menuopsui accessKeysOpenAndRunSubmenus) |
| 43 | 图标行也参与访问键 | access.rs:900 | MenuAccess | 已补 (C++), CM 未画下划线 |
| 44 | 上下键环绕, 图标行在末尾之后进入 | keys.rs:106-132 | HX-UI Menu 原生 | 部分: 图标行不能用方向键进入 |
| 45 | 子菜单悬停延迟 / 斜移不关 (SUBMENU_DELAY, SPAWN_SLACK) | keys.rs:21-25 | HX-UI Menu 原生 | 不一致 (HX-UI 自有延迟) |
| 46 | Shift+F10 / 菜单键打开, Shift+菜单键 = 扩展菜单 | build.rs:96-106 | DetailList contextRequested | 有 (扩展菜单 extended 字段已传) |
| 47 | 右键未选中项先单选它 | build.rs:38-72 | DetailList | 有 |
| 48 | 点击刚出现/移动的行无效 (recall.rs) | recall.rs:40 | — | 缺 (HX-UI Menu 层) |
| 49 | 用户自定义子菜单、菜单布局 (menu_layout.rs, menu_order.rs, menu_rows.rs, submenus.rs, sample.rs) | menu_layout.rs | src/core/MenuLayout.cpp, FA menuLayout/menuHidden | 部分: 布局解析/排列/隐藏已补并可单测; 设置页编辑界面缺 (设置区域) |
| 50 | 菜单条目键表 (menu_entries.rs 47 个 key) | menu_entries.rs | src/core/MenuEntries.cpp | 已补 |

## 3. 更多选项 (platform/linux/file_actions.rs)

| # | Arke | 位置 | HX-Erabu | 本 PR |
|---|---|---|---|---|
| 51 | KDE 服务菜单 kio/servicemenus + kservices5/ServiceMenus, 用户目录先, 用户自己的须可执行 | file_actions.rs:116-137, 225-250 | src/core/ServiceMenus.cpp read | 已补 |
| 52 | Hidden / Type≠Service / TryExec / NoDisplay / 无可执行动作 过滤 | file_actions.rs:371-438 | ServiceMenus::add | 已补 |
| 53 | MimeType / X-KDE-ExcludeMimeTypes (all/all, all/allfiles, image/*) + 类型祖先 | file_actions.rs:440-453 | ServiceMenus::typeMatches, FA QMimeDatabase allAncestors | 已补 |
| 54 | Min/Max/RequiredNumberOfUrls, X-KDE-Protocols 须含 file | file_actions.rs:455-470 | Menu::applies | 已补 |
| 55 | X-KDE-ShowIfRunning / X-KDE-ShowIfDBusCall (500 ms) | file_actions.rs:470-490, 1213-1263 | FA busHasOwner/busCallSaysYes | 已补 |
| 56 | X-KDE-Submenu 合并同名子菜单, 菜单间分隔线, tidy | file_actions.rs:531-575, 208 | ServiceMenus::rows/tidy | 已补 |
| 57 | 空白处 = 当前文件夹的菜单 | file_actions.rs:537-542 | rows() | 已补 |
| 58 | Exec 展开 (%f %F %u %U %i %c %k), Terminal | apps.rs command_lines | MimeApps::commandLines, FA runMoreOption | 已补 |
| 59 | 本地化 Name[xx] / locale_keys | apps.rs:227-249 | ServiceMenus::localeKeys | 已补; gettext 域翻译 (X-Ubuntu-Gettext-Domain) 缺 |
| 60 | Nemo actions / Thunar uca.xml / Caja / GNOME·Nemo·Caja 脚本 | file_actions.rs:577-1210, thunar.rs, caja.rs | — | 不做 (已定) |

## 4. 文件操作 (explorer/ops.rs, ops/*.rs, conflicts.rs, conflict_dialog.rs, confirm.rs, paste_data.rs, restore_undo.rs)

| # | Arke | 位置 | HX-Erabu | 本 PR |
|---|---|---|---|---|
| 61 | 剪切/复制到剪贴板 (与 Dolphin 共用格式), 剪切标记 | ops/clipboard.rs:26-116 | FA:693 copy, FileClipboard | 有; 剪切项变淡 / 复制闪一下 (CutMarks/CopyFlash) 缺 (视图层) |
| 62 | 粘贴 / 粘贴快捷方式 “X 的链接” | ops.rs, platform linux/links.rs | FA:703, pasteShortcut | 已补 |
| 63 | 粘贴图片/文字成新文件 (paste_data.rs) | paste_data.rs:18-60, ops/clipboard.rs:236-243, 365-440, platform linux/clipboard.rs:87-136 | src/core/FileClipboard.cpp readPasteData/pastedFileName, FA pasteData | 已补: “粘贴 2026-12-06 153012.png/.txt”, 可撤销; 压缩包内粘贴 (new_file_in_zip) 不做 (压缩包内本项目只读) |
| 64 | 新建文件夹/文件, 名字取空闲的, 随后就地重命名 | ops/create.rs:50-171 | FA create | 有 |
| 65 | 就地重命名; 多选 F2 一起按 batch_names 命名 | ops/rename.rs, ops/batch_names.rs | FA beginRename/rename, BatchRename::arkeBatchNames | 已补 |
| 66 | 改扩展名询问 (warn_extension_change, 默认开) | ops/rename.rs:625-640, confirm.rs:1241 | FA rename → confirmRenameExt, ops/RenameConfirm.qml | 已补 |
| 67 | 重名: 文件 → 改成 “X (2)” 询问; 文件夹 → 合并询问 | ops/taken_name.rs:1-260 | FA renameChecked/mergeInto, RenameConfirm | 已补; 合并后空文件夹删除 |
| 68 | 拒绝后重命名框带回输入 (RenameAgain) | rename.rs:36-57, 804-868 | FA viewRequested renameAgain / confirmRename* 带 [path, 输入], ops/RenameConfirm.qml reopen | 已补: 说不、名称含 “/”、已有同名文件夹、系统拒绝 (任务失败) 都带回输入; 仅当选择仍是该项 (undisturbed_since) |
| 69 | 名称冲突: 先扫描, 一个对话框列出全部, 文件夹合并逐层 | conflicts.rs:377-470 | src/core/Conflicts.h scanConflicts, FileJob settleFirst | 已补 |
| 70 | 冲突对话框: 全部：按钮, 每行 两者都保留/替换/跳过, 较新标记, 继续/取消 | conflict_dialog.rs | ConflictResolver, ops/ConflictDialog.qml | 已补 |
| 71 | 冲突对话框键 Enter Esc ↑↓ Home End ←→ 1 2 3 Ctrl+1 2 3 | conflict_dialog.rs:72-91 | ConflictDialog Shortcuts | 已补 |
| 72 | 读屏播报 (said_all) | conflict_dialog.rs | ConflictResolver.spoken | 部分: C++ 有, QML 未接 Accessible |
| 73 | 回收站确认 (confirm_recycle, 默认关) | confirm.rs | FA confirmRecycle, ops/DeleteConfirm.qml | 已补 |
| 74 | 永久删除确认 (Shift+Delete, Y/N 键) | confirm.rs:57-62, 148-152 | DeleteConfirm | 有→挪进组件 |
| 75 | 没有回收站的盘: 只能永久删除的询问 | confirm.rs:1250-1266 | DeleteConfirm noTrash | 有→挪进组件; “部分放得下” 的 只删放得下的/全部删除 两按钮缺 |
| 76 | 属性无法保留询问 (lossy_*) | confirm.rs | — | 缺 (Windows 属性/ADS 为主) |
| 77 | 撤销/重做历史, 全局, 每项独立 id, 被阻塞项 (undo.rs) | ops/undo.rs:23-260 | src/core/UndoStack.cpp | 已补 |
| 78 | 还原的撤销 (restore_undo.rs) | restore_undo.rs:22-46 | src/core/TrashBin.cpp act (restored 信号), FA 构造处接 m_history | 已补: 还原后 Ctrl+Z 送回回收站; 有项目不是新放入 → 记为不可撤销 (pushBlocked); tst_menuops/tst_fileactions restoreFromTheBinIsUndone |

## 5. 拖放 (explorer/dnd.rs, drop_policy.rs, droppable.rs, bin_ask.rs)

| # | Arke | 位置 | HX-Erabu | 本 PR |
|---|---|---|---|---|
| 79 | 无键: 同卷移动, 跨卷复制; drag_default=Copy 总复制 | drop_policy.rs:20-66 | src/core/DropPolicy.cpp decide | 已补 |
| 80 | Ctrl 复制 / Shift 移动 / Ctrl+Shift 创建快捷方式 | drop_policy.rs:24-27 | DropPolicy | 已补 (修饰键经 FileActions.keyboardModifiers) |
| 81 | Alt / 右键拖 → 拖放菜单, 首项 = 无键时的动作 | drop_policy.rs:34-44 | DropPolicy Op::Ask, ops/DropMenu.qml | 部分: Alt 有; 右键拖 HX-UI DropArea 不报告按键 → 缺 |
| 82 | 放回原文件夹: 无效; Ctrl 旁边复制; Alt 菜单 复制/快捷方式 | drop_policy.rs 头 Folders | DropPolicy here | 已补 |
| 83 | 不能拖进被拖的文件夹自身 (useful) | 同上 | dropDecision useful | 已补 |
| 84 | 只能复制的来源 (另一程序/临时文件) | drop_policy.rs:44-52 | Allowed onlyCopy | 部分: 规则有, 来源判定未接 |
| 85 | 拖到回收站: 回收, Shift 永久删除, Alt 问 | 头 The Recycle Bin | DropPolicy Target::Trash | 已补: 侧栏回收站行与底部条回收站接受拖放, 走同一 DropPolicy (侧栏 #61, sidebar.md B4) |
| 86 | 拖到程序: 用它打开 | 头 Programs | DropPolicy Target::Program | 部分: 规则有, 视图未标程序目标 |
| 87 | 拖动卡片文字/键提示 (dnd.keys) | drop_policy.rs Label, dnd.rs | dropDecision text/keysHint | 部分: 文字有, 卡片未画 (视图层) |
| 88 | 弹簧文件夹 (SPRING_DELAY 800 ms) | drop_policy.rs:244 | — | 缺 (视图层) |
| 89 | 暂存架/标签/收藏插入/服务器/手机/压缩包/外壳拖放 | 头 各节 | — | 缺/不做 (无对应功能或 Windows 专有) |
| 90 | 从回收站拖出 = 还原到目标处 | 头 Items dragged out | — | 缺 |

## 6. 操作中心与队列 (op_center.rs, op_news.rs, op_queue.rs, explorer/op_view.rs)

| # | Arke | 位置 | HX-Erabu | 本 PR |
|---|---|---|---|---|
| 91 | 任务列表: 新的在上, 进度/速度/剩余, 暂停/继续/取消/撤销 | op_center.rs, op_view.rs | JobsModel, ops/TaskCenter.qml (HX-UI TaskPanel) | 已补 |
| 92 | 重做 / 重试失败项 | op_view.rs retry_button | FA redoJob/retryJob, TaskCenter 按钮 | 部分: 按钮在面板底部 (最新一行), 不在每行 (HX-UI TaskPanel 无行按钮扩展) |
| 93 | 暂停队列 / 继续队列 (+提示) | ops.queue_pause | FA queuePaused, TaskCenter | 已补 |
| 94 | 清除已完成, 历史上限 | op_center.rs HISTORY_MAX | FA clearFinished, JobsModel trimFinished | 已补 |
| 95 | 同一物理盘的任务排队依次运行, 小任务不排队 | op_queue.rs:204-244 | src/core/FileOpsQueue.cpp | 已补 |
| 96 | 运行 >TOAST_DELAY 才出右下角进度 toast | op_center.rs:25 | 面板常驻 | 不一致 |
| 97 | 顶栏操作按钮 / op_news | op_news.rs | — | 缺 (窗口顶栏区域) |

## 7. 回收站页面 (recycle_bin.rs, recycle_bin/*.rs)

| # | Arke | 位置 | HX-Erabu | 本 PR |
|---|---|---|---|---|
| 98 | 侧栏回收站行, 打开回收站页 | recycle_bin.rs 头, held.rs | SidebarPane 回收站行 (列表、底部条、图标列) `trashRequested` → FileUi.openTrash (侧栏 #61) | 已补; 有无内容的图标变化 (held.rs) 缺 |
| 99 | 列出所有盘的回收站: 名称/原位置/删除日期/大小 | recycle_bin.rs, columns.rs | src/core/TrashBin.cpp, ops/TrashPage.qml | 已补 (home + 各挂载点 .Trash/$uid, .Trash-$uid) |
| 100 | 排序 (sort.rs), 再点同列反向 | sort.rs | TrashBin::sortBy | 已补 |
| 101 | 搜索框按名称和原位置过滤 | recycle_bin.rs page_filter | TrashBin filter | 已补 |
| 102 | 还原 / 永久删除 (先问) / 全部还原 (先问) / 清空回收站 (先问) | recycle_bin.rs Ask | TrashPage | 已补 |
| 103 | 右键菜单 还原/永久删除/打开原位置 | recycle_bin/menu.rs | TrashPage Menu | 已补; 访问键缺 |
| 104 | 分批列出大回收站, 后台线程, 外部变化监视 | recycle_bin.rs 402-974 | 同步列出 | 缺 (大回收站会卡) |
| 105 | 图标视图/缩略图, 剪切出回收站粘贴还原 | recycle_bin.rs 头 | — | 缺 |
| 106 | 结果 toast “已还原 N 个项目”“已永久删除 N 个项目；M 个无法删除” | recycle.restored/purged | TrashBin done → toast | 已补 |

## 8. 用户自有 (保留)

压缩包右键菜单 (ArchiveMenu.cpp) 保留; 本 PR 只改其组名别名 (MenuRegistry 旧分组名保留)。

## 统计

106 行: 有 21, 已补 53, 部分 10, 缺 14, 不一致 2, 不做 6 (Windows 外壳/云文件/格式化/磁盘清理/设为背景/导入设置/网络搜索/Nemo·Thunar·Caja·脚本/路径栏与预览区域)。
