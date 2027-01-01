# 窗口骨架: 标签页 / 左右分屏 / 预览窗格开关 / 会话 — Arke 对照表

对照的 Arke 版本: `df73254` (crates/app/src/**). 行号指该版本.
Arke 有两种标签布局: 侧栏竖排 (`TabLayout::Vertical`, 默认, 拆分 = 一个标签页里两个窗格) 和顶部横排
(`TabLayout::Horizontal`, settings.rs:222-228, 两侧各有自己的标签条, sides.rs:1-15). 用户要的是 "Tab 栏 + 左右视图",
所以本 PR 迁的是 **顶部横排** 这一套 (sides.rs 的 "tabs on top"); 竖排标签与它的 "拆分标签页" 形式不做 (见文末).

HX-Erabu 之前: 没有标签页, 没有分屏, 只有一个 `Picker` 单例列一个文件夹 (`src/app/Picker.h` m_files/m_history),
预览窗格开关是 `qml/Main.qml:12` `previewOn` + `Main.qml:168` F3 + `qml/Toolbar.qml:92-97` 按钮.

本 PR 的结构 (逻辑/UI 分开):

| 层 | 文件 | 作用 |
|---|---|---|
| 逻辑 | `src/app/TabsModel.{h,cpp}` | 一侧的标签页 (QAbstractListModel), 每个标签一条 Back/Forward 历史, 固定标签在前 |
| 逻辑 | `src/app/PanesController.{h,cpp}` | 左右两侧 (各一个 TabsModel)、在用的一侧、分隔比例、预览开关、同步浏览、已关闭标签栈、会话存取 |
| 逻辑 | `src/app/Pane.h` | 一侧的列目录 (FolderModel + ArchiveBrowser + 该文件夹的视图设置); `Picker.paneAt(0/1)` |
| 逻辑 | `src/app/Picker.*` | `Picker.files/archive/folder/view/...` 仍是"在用一侧"的 (其它区域 QML 不用改), 导航改走 PanesController |
| UI | `qml/components/window/WindowTab.qml` | 一个标签的外观 (顶部 property 集中: 高度/宽度/圆角/颜色) |
| UI | `qml/components/window/WindowTabBar.qml` | 一侧的标签条: 标签、滚动按钮、"+"、拖动排序、文件拖到标签上 |
| UI | `qml/components/window/SplitPanes.qml` | 一侧或左右两侧 + 分隔条 + 拖标签时的并排落点提示; 每侧一个 slot |
| UI | `qml/components/window/SideView.qml` | 一侧的完整文件视图 (详细/图标), 只认传入的 `pane`, 不碰 Picker 单例; 每侧各实例化一份 |
| 胶水 | `qml/components/window/WindowFrame.qml` | 唯一认识 PanesController 的组件: 把上面几件接到控制器, 标签菜单, 快捷键 |
| 挂载 | `qml/Main.qml` | 加 `WindowFrame {}`, 两个 `SideView` (Repeater, `parent: frame.slotOf(i)`, `pane: Picker.paneAt(i)`); `view.item` = 在用一侧的视图 |
| 测试 | `src/app/tests/tst_panes.cpp` | 控制器逻辑 (QtTest, 无界面) |
| 测试 | `src/app/tests/tst_windowui.cpp` | 组件单独 offscreen 实例化 + 点击 + 截图 (`ERABU_SHOT_DIR`) |

状态: **有** = 本 PR 前已有且一致; **已补** = 本 PR 做了; **不一致** = 做了但与 Arke 有差别 (写明); **缺** = 还没做 (后续提交);
**不做** = 不迁 (原因).

## 标签页 (workspace/tabs.rs, sidebar/tabs.rs, tabstrip.rs, render.rs)

| # | Arke 元素/交互/状态 | Arke 出处 | HX-Erabu 之前 | 本 PR |
|---|---|---|---|---|
| T1 | 每个标签 = 一个文件夹 + 自己的 Back/Forward 历史 (KeptPane) | tabs.rs:19-43 | 缺 (单一历史 PickerFlow.cpp `m_history`) | 已补: `TabsModel::Tab{history,pos}`; Picker back/forward 走当前标签 |
| T2 | 顶部标签条, 每侧一条, 两侧标签条在分隔处相接 | render.rs:572-604 | 缺 | 已补: `SplitPanes.header` 每侧一个 `WindowTabBar` |
| T3 | 标签: 文件夹图标 + 名字, 悬停显示完整路径 | sidebar/tabs.rs:584-770 | 缺 | 已补: `WindowTab.qml` (图标统一用 folder, Arke 用文件夹自己的图标 → 不一致, 后续接 `Picker.folderIcon`) |
| T4 | 当前标签 / 另一侧显示的标签两种高亮 | sidebar/tabs.rs:639-668 | 缺 | 已补: `current` + `inUse` (在用一侧的当前标签带品牌色下划线) |
| T5 | 关闭按钮只在当前标签与悬停标签上显示, 不挤标题 | sidebar/tabs.rs:604-611, 734-751; tabstrip.rs:120 | 缺 | 已补: `WindowTab.closeShown`, 隐藏时保留占位 |
| T6 | 固定标签: 显示图钉代替关闭, 点图钉取消固定 | sidebar/tabs.rs:491-506, 728-730 | 缺 | 已补 |
| T7 | 单击切到该标签 | tabs.rs:265-291 | 缺 | 已补: `activated` → `PanesController.activateTab` |
| T8 | 双击关闭标签 (设置项, 默认关) | tabs.rs:257-262, 283-285; settings.rs:1510 | 缺 | 不做: 默认关, 设置页属主页设置区域 (s16); 信号已带 `clicks` |
| T9 | 中键关闭 (固定标签不关) | sidebar/tabs.rs:531-540 | 缺 | 已补 |
| T10 | 右键标签菜单 | sidebar/tabs.rs:541-549; sidebar/menu.rs:1806-1920 | 缺 | 已补: `WindowFrame.openTabMenu` (行见 M1-M12) |
| T11 | 标签宽度: 平分, 最窄 160, 固定标签 132, 再多就横向滚动 (滚轮也滚) | tabstrip.rs:33, 40; render.rs:660-690, 771-790 | 缺 | 已补: `WindowTabBar.tabWidth`, ListView 横向 |
| T12 | 放不下时两端滚动按钮 | tabstrip.rs:313-366 | 缺 | 已补 |
| T13 | 放不下时 "所有标签页" 列表 | render.rs:803-806; title_bar.rs:398-448 | 缺 | 已补: `WindowTabBar` 溢出时滚动按钮后的 "所有标签页" 按钮 (`allTabs`), 菜单列本条所有标签, 当前的打勾, 选中 → `activated`; Arke 在没地方放 "+" 时菜单末尾加 "新标签页" (fold.new_tab), HX-Erabu 的 "+" 总在 → 不加 |
| T14 | 当前标签变化时滚到可见 | render.rs:695-711 | 缺 | 已补: `list.reveal()` |
| T15 | "+" 按钮: 该侧新标签 | render.rs:837-895 | 缺 | 不一致: Arke "+" 与 Ctrl+T 默认打开 "转到文件夹" 框 (settings.rs:257-267 `NewTabAction::GoToFolder`, palette_overlay.rs:61-80), 本 PR 先按 `CurrentFolder` (tabs.rs:925-931 new_tab) 在当前文件夹开新标签; 转到文件夹框属命令面板 (s16) **依赖 s16** (命令面板/转到文件夹框由主页区域做, 合入后 Ctrl+T / "+" 改调它) |
| T16 | 拖动标签实时重排, 越过中线就换位 | tabdrag.rs:1-12, 359-445 | 缺 | 已补: `WindowTabBar` DragHandler → `moveRequested` → `TabsModel::move` |
| T17 | 固定标签只在固定区内移动, 其它只在其后 | tabs.rs:1184-1216 (clamp_move, move_tab), 98-108 (index_after_move) | 缺 | 已补 + 测试 (`indexAfterMove` 照搬 Arke 的单测) |
| T18 | 拖标签到 "放到这里以固定" 区域固定 (顶部横排: 条起点下方浮出) | tabdrag.rs:9-16, 509-570 | 缺 | 已补: `WindowFrame` 的 `pinZone` (拖未固定标签时显示在该侧条下, 松手在其上 → `togglePin`, 排到固定组末尾). 不一致: Arke 把固定标签拖出固定组会取消固定, 本 PR 仍按 clamp_move 夹在固定组内 |
| T19 | 把文件拖到标签上: 复制/移动进它的文件夹 | sidebar/tabs.rs:670-676; tabdrag.rs:501, 580 | 缺 | 已补: `filesDropped` → `FileActions.transfer` |
| T20 | 拖标签到窗口外开新窗口 / 拖进另一个窗口 | tabmove.rs:1-12; tabghost.rs | 缺 | 不做 (本轮): HX-Erabu 每个浏览窗口是独立进程, 跨进程搬标签要 D-Bus; 记为后续 |
| T21 | 后台打开 (中键) 已有同文件夹标签时闪一下 | tabs.rs:230-250, 128-152 | 缺 | 已补: `tabFlash` → `WindowTabBar.flashIndex` |
| T22 | 每个文件夹一个标签 (默认开): 再开同一文件夹 → 该标签到前面 | tabs.rs:122-152, 293-313; settings.rs:1509 | 缺 | 已补: `openFolderTab` (供侧栏/文件列表的 "在新标签页打开" 调用) |
| T23 | 从某标签内容开的新标签插在它后面, 连续后台打开按顺序排 | tabs.rs:155-228 (open_child_tab, child_slot) | 缺 | 已补: `PanesController::openChildTab` (opener run 同 Arke) + 测试 `childTabsAfterTheOpener`; 侧栏/文件列表的 "在新标签页打开" 调它 (`win.newTabRequested` 仍走 `openFolderTab`, 末尾) |
| T24 | 固定标签重命名 (原地输入; 空或文件夹本名 = 恢复; 取消固定即丢名字; 随会话保存) | tab_rename.rs:1-88; sidebar/menu.rs:1839-1849 | 缺 | 已补: `TabsModel::rename` + `Tab.name` (title 角色/titleAt 用它), 会话 `name`, 关闭回收栈带名字; `WindowTab.editing` 原地 TextField (Enter/失焦保留, Esc 放弃); 测试 `pinnedTabName` + `session` |
| T25 | 固定标签锁住文件夹: 在它里面导航会在新标签打开 | tabs.rs:909-923, 1070-1127 | 缺 | 已补: `PanesController::record` 在固定标签上去别的文件夹 → `openChildTab(folder, true)` (紧跟其后, 在前); 测试 `pinnedTabKeepsItsFolder`. 不一致: Arke 固定标签的文件夹打不开时可原地去别处 (keeps_folder), 本 PR 未做 |
| T26 | 标签条的无障碍名字 (左侧/右侧) | render.rs:897-912 | 缺 | 不一致: 标签有 `Accessible.PageTab`, 条没有分侧名字 |

## 标签快捷键 (commands.rs COMMANDS, tabs.rs on_key_down)

| # | 键 | Arke 出处 | 之前 | 本 PR |
|---|---|---|---|---|
| K1 | Ctrl+T 转到文件夹 / 新标签 | commands.rs:224-229, 231 | 缺 | 不一致: 见 T15, 现为当前文件夹新标签; **依赖 s16** (转到文件夹框) |
| K2 | Ctrl+W, Ctrl+F4 关闭标签 (分屏时只关在用一侧的标签) | commands.rs:249-254; tabs.rs:958-986 | 缺 | 已补 |
| K3 | Ctrl+Shift+T 重新打开关闭的标签 (带历史, 回到原位置/原侧) | commands.rs:255-260; tabs.rs:545-571, 635-704 | 缺 | 已补 + 测试 |
| K4 | Ctrl+Tab / Ctrl+PageDown 下一个, Ctrl+Shift+Tab / Ctrl+PageUp 上一个, 首尾循环, 只在在用一侧 | commands.rs:261-272; tabs.rs:1028-1043; sides.rs:341-348 | 缺 | 已补 + 测试 |
| K5 | Ctrl+1..8 第 N 个, Ctrl+9 最后一个 (在用一侧) | tabs.rs:1045-1068 | 缺 | 已补 + 测试 |
| K6 | Ctrl+N 新窗口 (当前文件夹; 压缩包里/页面上没有文件夹) | commands.rs:243-248; tabs.rs:934-947 | 缺 | 已补: `Picker.newWindow()` 起新进程 |
| K7 | 复制标签页 (无默认键) | commands.rs:232-237; tabs.rs:706-716 | 缺 | 已补 (菜单) |
| K8 | 拆分/取消拆分、交换两侧、另一侧打开当前文件夹 (无默认键) | commands.rs:273-283 | 缺 | 已补: `toggleSplit/swapSides/sameFolderInOtherPane` (Q_INVOKABLE, 按钮只给了拆分; 无默认键与 Arke 一致) |
| K9 | Ctrl+Shift+S 同步浏览 | commands.rs:284-289; saved.rs:192-207 | 缺 | 已补 |
| K10 | Ctrl+Shift+D 比较文件夹 | commands.rs:290-295; saved.rs:290-330; explorer/compare.rs | 缺 | 已补 (见 S15): `WindowFrame` Shortcut (分屏时) → `Picker.toggleCompare()` |
| K11 | Alt+C 复制到另一侧, Alt+M 移动到另一侧 (文件列表里; 没分屏时键落到别处) | commands.rs:653-666; explorer/ops.rs:1710-1756 | 缺 | 已补: `WindowFrame.copyOrMoveToPeer`, 同一文件夹提示 "两个窗格是同一个文件夹" |
| K12 | F6 / Shift+F6 在区域间移焦点 | commands.rs:297-308 | 缺 | 不做 (本 PR): 属侧栏键盘 (sidebar_keys.rs), 侧栏区域 s10 |
| K13 | 快捷键可在设置里改 | commands.rs:170-183; key_reorder.rs 是列表拖动的键盘替代 | 缺 | 不做: 设置页区域 s16; key_reorder.rs (Shift+Alt+方向移动收藏/列) 不属窗口骨架 |

## 标签菜单 (sidebar/menu.rs:1806-1920, 1769-1800)

| # | 行 | 出处 | 本 PR |
|---|---|---|---|
| M1 | 固定标签页 / 取消固定标签页 | menu.rs:1831-1840 | 已补 |
| M2 | 重命名 (固定的单文件夹标签) | menu.rs:1841-1851 | 已补 (T24): `tabMenu().rename`, 菜单行 "重命名" |
| M3 | 复制标签页 | menu.rs:1852-1855 | 已补 |
| M4 | 添加到收藏 / 从收藏移除 | menu.rs:1808-1829 | 不做 (本 PR): 收藏属侧栏区域 s10 |
| M5 | 关闭标签页 (Ctrl+W) | menu.rs:1857-1858 | 已补 |
| M6 | 关闭其他标签页 (只在有可关的时候, 限本侧, 放过固定的) | menu.rs:1859-1870; tabs.rs:718-736 | 已补 + 测试 |
| M7 | 关闭右侧标签页 | menu.rs:1871-1880; tabs.rs:751-773 | 已补 + 测试 |
| M8 | 关闭重复的标签页 | menu.rs:1881-1886; tabs.rs:775-826 | 已补 + 测试 |
| M9 | 关闭所有标签页 (没固定的话留一个主目录标签) | menu.rs:1887-1892; tabs.rs:738-749 | 已补 + 测试 |
| M10 | 重新打开关闭的标签页 (总在, 没有时置灰, #668) | menu.rs:1893-1899 | 已补 |
| M11 | 移到另一侧 / 在另一侧也打开 | menu.rs:1769-1800; sides.rs:688-724 | 已补 + 测试 |
| M12 | 取消拆分 | menu.rs:1901-1906; panes.rs:121-142 | 已补 |
| M13 | 工作区 (保存标签为工作区, 打开已存的) | menu.rs:1913-1914; saved.rs | 不做 (本 PR): 工作区是独立功能 (saved_workspaces.rs), 另开 |

## 左右分屏 (workspace/sides.rs, panes.rs, saved.rs, explorer/compare.rs)

| # | Arke | 出处 | 之前 | 本 PR |
|---|---|---|---|---|
| S1 | 拆分按钮: 右侧开一个新标签, 同一文件夹, 右侧在用 | context_bar.rs:1335-1361; panes.rs:144-157; sides.rs:444-492 | 缺 | 已补: 工具栏按钮 + `toggleSplit` |
| S2 | 再点拆分按钮: 刚开的右侧没动过就关掉它, 不留标签 (#796) | sides.rs:494-531 | 缺 | 已补 + 测试 |
| S3 | 取消拆分: 所有标签回到一条, 左侧的在前, 在用一侧的标签在前 | sides.rs:494-516, 546-557 | 缺 | 已补 + 测试 |
| S4 | 关掉一侧最后一个标签 → 回到一侧 | sides.rs:401-426, 758-780 | 缺 | 已补 + 测试 |
| S5 | 两侧各自标签、各自历史、各自列表 (各自的选中/滚动/筛选) | sides.rs:1-15; features.md:88-94 | 缺 | 已补: 标签/历史/列表 (Pane: FolderModel + ArchiveBrowser) 各自一份; 每侧一个完整 `SideView` (qml/components/window/SideView.qml) 绑自己的 Pane, 各自的选中/当前行/滚动/KeepSelection 在切换在用一侧时都保留 (视图不再交接). 文件列表区 (feat/arke-listview) 的 `components/list/DetailsView.qml` 合入后替换 SideView 里的 DetailList |
| S6 | 每侧有自己的路径栏/Up/视图按钮 | features.md:88-89; panes.rs:418-452; context_bar.rs; top_bar.rs:601-700 render_pane_row | 缺 | 已补 (#69, 见下窗口外壳节 X12): 每侧一整条自己的 pane row `qml/SideRow.qml` (Up + 路径框 + 搜索 + 按钮 + 视图), 全局路径栏与 `SidePathBar.qml` 删掉 |
| S7 | 在某侧任意处按下 → 成为在用一侧 | explorer/preview.rs:1039 pressed_preview 一类; sides.rs:350-362 | 缺 | 已补: `SplitPanes` PointHandler → `activateSide` |
| S8 | 分隔条拖动, 每侧至少 side_min 280 | panes.rs:22-24 (pane_min 420, 竖排), sides.rs:33-35 (side_min 280); panes.rs:397-416 | 缺 | 已补 (取顶部横排的 280) |
| S9 | 双击分隔条回到 50/50 | panes.rs:490-493 | 缺 | 已补 |
| S10 | 窗口太窄放不下两侧: 只画在用一侧, 有空间再回来 | sides.rs:187-216; features.md:98-99 | 缺 | 已补; 不一致: Arke 此时两侧标签合到一条标签条中间画一道线 (render.rs:654-668), 本 PR 只显示在用一侧的标签条 |
| S11 | 交换两侧 (标签一起换, 在用的仍在用) | sides.rs:726-749 | 缺 | 已补 + 测试 |
| S12 | 另一侧打开当前文件夹 (没分屏则在旁边打开) | panes.rs:167-184 | 缺 | 已补 + 测试 |
| S13 | 同步浏览: 进子文件夹/向上在另一侧重复同样的一步 (那边有才走), 固定标签不同步 | saved.rs:192-284; core path.rs:593-609 | 缺 | 已补 + 测试 (子文件夹存在检查是同步的, Arke 放线程里: 慢网络盘上会卡一下) |
| S14 | 同步浏览按钮 (分屏时在路径栏) | compare.rs:1-5; context_bar.rs:406-413 | 缺 | 已补: 工具栏按钮 (只在分屏时显示) |
| S15 | 比较文件夹: 按名字 (不分大小写) 配对, 仅此侧/较新/较旧 (2 秒容差)/不同 (大小), 标记在条目上, "N 项不同 · 选择" 选中两侧的不同项; 任一侧去别处/取消拆分即结束 | core compare.rs; explorer/compare.rs; saved.rs:285-330 | 缺 | 已补: 纯函数 `src/app/FolderCompare.h` (照搬 Arke 规则, 测试 `compareFolders`); `Picker.toggleCompare/comparing/compareCounts`, 结果经 `FolderModel::setMarks` 给 `mark/markText` 角色 (换文件夹自动清); 工具栏比较按钮 + "N 项不同"/"内容相同" + "选择" (`SideView.selectMarked`, 两侧). 不一致: Arke 把标记画成名字旁的彩色徽标, 本 PR 用一列 "比较" 文字 (DetailList 无徽标位, 等列表区 DetailsView); 比较在 GUI 线程做 (Arke 后台线程); 只比已显示的行 (筛选/隐藏文件外的不比); 按钮图标用 layers (HX-UI 无 compare 图标) |
| S16 | 拖标签到内容右半边 → 并排打开; 分屏时拖到另一侧的条/内容 → 移到那侧; 落点提示 "松开即可并排打开“名字”" | panes.rs:560-634; sides.rs:621-652; tabdrag.rs:359-445 | 缺 | 已补: `dragReleased/dragMoved` → `WindowFrame.dropSide` → `moveToSide`; `SplitPanes.dropZoneText` |
| S17 | 把文件夹拖到拆分按钮上 → 在旁边打开 (一个: 另一侧; 两个: 第一个在这侧, 第二个在旁边) | context_bar.rs:423-434; palette_overlay.rs:251-278; features.md:100 | 缺 | 已补: `Toolbar.qml` 拆分按钮的 DropArea → `Picker.openBeside` (只取文件夹) → `PanesController::openBeside`; 测试 `openBesideFromTheSplitButton`. 不一致: Arke 拖标签到拆分按钮也行 (drop_tab), 本 PR 只接文件夹 |
| S18 | 新窗口沿用上次是否分屏 | sides.rs:654-686 (start_split); features.md:104 | 缺 | 不一致: 浏览窗口不带文件夹启动时整套会话 (含分屏) 恢复, 带文件夹启动时不分屏 |
| S19 | 右侧刚拆出时从右滑入 (淡入 + 12 px) | panes.rs:536-554; sides.rs:751-756; ui motion.rs:72 SLIDE_LG | 缺 | 已补: `SplitPanes` `split` 变真时右侧 12 px 滑入 + 淡入 (180 ms = motion.rs BASE, 减弱动画时为 0) |
| S20 | 压缩包解压到另一侧、压缩到另一侧 (菜单) | features.md:103 | 缺 | 不做 (本 PR): 菜单属右键菜单/压缩包区域; 它们可用 `Picker.panes.peerFolder()` |

## 预览窗格开关 (explorer/preview.rs, context_bar.rs, panes.rs)

| # | Arke | 出处 | 之前 | 本 PR |
|---|---|---|---|---|
| P1 | 预览窗格开关是全局设置 (所有标签共用), 默认关 | settings.rs:1084, 1515; explorer.rs:1372-1405 | 不一致: 窗口属性 `Main.qml:12`, 不保存 | 已补: `PanesController.previewOn`, 随会话保存 |
| P2 | 路径栏的预览按钮, 提示 "预览窗格（Space 快速预览）" | context_bar.rs:1314-1333 | 有 (`Toolbar.qml:92-97`, 提示 "预览 (F3)") | 按钮改绑控制器; 提示文字属工具栏区域 (s11) |
| P3 | F3 切换预览 | Arke 无此键 (commands.rs 里 preview 无默认键, :453-459 只有 toggle_preview_details) | 有 (`Main.qml:168`) | 保留 (HX-Erabu 原有, 不删), 改绑控制器 |
| P4 | 分屏时只有一个共享预览, 在右端, 跟随在用一侧 | panes.rs:318-344, 252-316 | 缺 | 已补 (结构上): Preview 仍在 SplitPanes 右边, `currentEntry` 来自在用一侧 |
| P5 | 预览宽度可拖, 记住 | preview.rs:971-1110; explorer/layout.rs preview_width | 缺 | 不做 (本 PR): 预览区域 (s14) |

## 窗口外壳: 标题行 / 每侧 pane row / paper (#69, 对照 Arke `TabStripPlace::TitleBar` 与 hero.webp)

用户 (#69): 顶部搜索太大, 比例不对, 显示内容的地方很少. v0.5.0 (CI 截图 1040x660) 自上而下: 标题行 44 (导航 + 居中大搜索)
/ 全局路径栏 + 工具栏 44 / 标签独占一行 38 / 标签下空带约 35 / 列头 30 / 列表 / 状态栏 30 / 底部空条 56; 分屏时全局路径栏 +
每侧路径栏两套. 本节照 Arke 把标签放进标题栏 (`TabStripPlace::TitleBar`) 并设为 HX-Erabu 默认 (用户要内容区大; Arke 默认
`OwnRow`; 设置 `tab_strip_place` 在 src/core/SettingsStore.cpp 的默认改为 `title_bar`), 设成 `own_row` 回到标签独占一行 + 标题行搜索.

| # | Arke | 出处 | 之前 | 本 PR |
|---|---|---|---|---|
| X1 | 标签条放进窗口标题行, 标签自己那一行没有了 | settings.rs:243-252 `TabStripPlace::TitleBar`; explorer/top_bar.rs:80-92 `tabs_in_title_bar`; workspace/title_bar.rs:1-22, 44-52 `top_rows_height` | 不一致: 每侧上方一行 `WindowTabBar` (SplitPanes.header) | 已改 (默认): `components/window/TitleTabs.qml` 放进 `TitleRow.tabs`; `WindowFrame.tabsInTitle` (Prefs `tab_strip_place` 不是 `own_row` 时为真) |
| X2 | 标题行: 标签, 紧跟 "+", 其余是窗口拖动区, 窗口按钮收尾 | title_bar.rs:8-12, 269-319; tests/title_bar_tabs.rs:117-157 | 标签不在标题行 | 已补: WindowTabBar 自带紧跟的 "+"; 空处是 HX-UI TitleBar 的拖动/双击最大化 |
| X3 | 分屏时两侧标签各在其侧上方, 在两侧分隔处分开, 窗口按钮在右侧那段之后 | title_bar.rs:163-188 `title_part`, 233-266 | 缺 | 已补: TitleTabs `leftWidth` = SplitPanes.leftWidth; tst_windowui `titleTabs` |
| X4 | 导航组 (后退/前进/刷新) 不进标题栏的标签区, 留在侧栏顶行 (NavPlace::SidebarTop) | settings.rs:230-241; title_bar.rs:20-21 | 有: 标题行开头 | 保持: 标题行开头 (与侧栏同宽的一段), 标签从侧栏右边开始 (`TitleRow.tabsX`) |
| X5 | 标签在标题栏时标题行没有搜索框 | title_bar_tabs.rs:140 `no search box in the title row` | 标题行居中大搜索框 | 已改: TitleRow 有 `tabs` 时不画 SearchBox |
| X6 | 把标签移回侧栏的按钮 (toggle-tab-layout) | title_bar.rs:254-256; title_bar_tabs.rs:141-144 | 缺 | 不做: HX-Erabu 只有顶部横排标签 (本表文首), 没有侧栏竖排可回 |
| X7 | 路径框末尾放大镜 (最近位置 ⌄ 之后) | path_bar.rs:1358-1360, 1407-1410; top_bar.rs:817-833 `path_search_magnifier` | 缺 | 已补: `PathBox.searchButton` / `searchRequested` (objectName pathSearch) |
| X8 | 放大镜或 Ctrl+F 把同一个框变成搜索框, 同位置同宽, 行里别的不动; × 结束它 | top_bar.rs:15-25, 835-860; title_bar_tabs.rs:193-240 | 缺 | 已补: `PaneRow.searchInPath` 路径槽里 PathBox / SearchBox 互换; `SearchBox.inPath` 的 × (pathSearchClose); tst_toolbar `searchInPathBox` |
| X9 | 有查询时保持搜索框 (键盘不在也是); Esc 先清空仍留在框里, 空框 Esc 回到路径; 打开后空着离开也回到路径; 正在输路径时不显示搜索 | top_bar.rs:776-790 `path_shows_search`; sort_filter.rs:486-497; title_bar_tabs.rs:260-309 | 缺 | 已补: `PaneRow.searchShown`; `SearchBox` Esc; 同上测试 |
| X10 | 放大镜从默认范围开始搜 | title_bar_tabs.rs:242-258 | — | 有: `SearchController.focusFilter` 与 Ctrl+F 同一入口 |
| X11 | 每侧自己的路径框和自己的查询, 另一侧的放大镜搜那一侧 | top_bar.rs:22-24; title_bar_tabs.rs:330-366 | 不一致: 一个全局 SearchController 跟着在用一侧 | 已补: `qml/SideRow.qml` 每侧自己的 SearchController (筛选写进该侧 FolderModel), 按下某侧先成为在用一侧 |
| X12 | 每个 pane 一整条自己的 pane row: Up, 路径框, 文件夹/选中按钮, 分隔, 视图按钮; 高 h_ctx, 左 s_8 右 s_12, 间距 s_4 | top_bar.rs:601-700 (679-681) | 不一致: 全局一条 PaneRow 在侧栏上方横跨全窗, 分屏时每侧再加 SidePathBar (两套) | 已改: 每侧 `SideRow` (PaneRow + 该侧的 PathBarModel / PaneBarState / SearchController), 单侧也只这一套; `SidePathBar.qml` 删除. HX-Erabu 自有按钮 (PaneExtras) 与两侧工具 (SplitTools) 只在在用一侧那条上, 不重复 |
| X13 | 标签不在标题栏时: 标题行搜索框约 45% 宽, 280-600, 居中, 输入时可变宽 | top_bar.rs:12-14, 202-209, 343-353, 446-451 | 有 | 保留 (own_row 模式) |
| X14 | 标题行高 h_bar 48 | title_bar.rs:245 `.h(theme::h_bar())`; ui theme.rs:399 | 44 (HX-UI TitleBar 默认) | 已改: `Look.hBar` |
| X15 | 窗口底色是 frame: 标题行与侧栏同色 | ui theme.rs:1591 `frame()`; explorer/top_bar.rs:5-10 | 不一致: 标题栏 Theme.background, 侧栏 Look.frame, 两色 | 已改: Main.qml 自画标题行 (`showTitleBar: false` + HX-UI `TitleBar`) 在 `Look.frame` 底上 |
| X16 | 每侧文件夹是 frame 上的一张 paper: 圆角 r_paper, 下方与右方留 paper_gap; 两侧之间的分隔线就是两张 paper 间的缝, 指着才显出 | explorer/view.rs:341-358; ui theme.rs:501-509; workspace/panes.rs:466-482 | 缺: 列表直接铺满, 侧栏后 1 px 分隔线, 两侧间 1 px 线 | 已补: `SplitPanes.paperColor/paperGap/paperRadius` (WindowFrame 给 Look 的值), 分隔线透明、悬停 `Look.lineStrong` |
| X17 | 分屏时在用一侧的 paper 淡淡着色 | explorer/view.rs:355-357 `active_tint` | 缺 | 已补: `SplitPanes.activeTint` = `Look.activePaperTint` |
| X18 | 预览窗格也是一张自己的 paper | explorer/view.rs:650-668 | 不一致: 白底 + 左侧 1 px 线 | 已改: PreviewPane `paper`/`radius`/无边线, 右下 paper_gap |
| X19 | paper 下面没有窗口级 footer; 条目数/选中在 paper 底部的状态行 | top_bar.rs:28-31; explorer/status_chip.rs:5, 113-118 | 不一致: 浏览时空白的 BottomBar 56 px | 已改: BottomBar 只在选择器模式或压缩包密码行时出现 |
| X20 | 标签下不留空 | (Arke 无此空白) | bug: SplitPanes 的 Loader 卸下组件后保留旧高度 (分屏后再取消出现约 35 px 空带) | 已修: Loader 高度跟 item, 卸下为 0 |
| X21 | 截图尺寸与 hero 对照 (hero.webp 1800x1080, 窗口约 1440x940) | .github/assets/hero.webp | 只有 1040x660 | 已补: Shooter `browse-wide` / `browse-wide-split` 1440x940 |

## 会话 (session.rs, session_save.rs, restore.rs, app_windows.rs, window_place.rs)

| # | Arke | 出处 | 之前 | 本 PR |
|---|---|---|---|---|
| W1 | 标签 (文件夹、固定) 与两侧、每侧显示的标签、分隔比例、同步浏览写入会话 | session_save.rs:1-281; sides.rs:598-619 (saved_sides) | 缺 | 已补: `PanesController::save` → `ViewStore` 的 `ui.session` (StateFile schema 不变, 老版本会原样带着这个键) |
| W2 | 下次打开恢复 ("New windows open to: Last tabs"); 不存在的文件夹跳过; 比例夹在 0.2..0.8 | restore.rs:139-240; sides.rs:560-596 | 缺 | 已补: 不带路径打开浏览窗口时恢复; 测试覆盖 |
| W3 | 会话里保存每个标签的搜索、页面 (主页/回收站) | session.rs; tabs.rs:19-31 | 缺 | 不做 (本 PR): 搜索、主页属其它区域 |
| W4 | 窗口位置/大小/最大化记住, 下次在现有屏幕上按记住的大小打开 (不超过可用区域) | window_place.rs:89-160, 271-324; settings::WindowPlace | 缺 | 已补: `Picker.windowPlace` (x/y/width/height/maximized) 随会话存 (`ui.session.window`), `Main.qml` `keepPlace/applyPlace`; 不一致: Arke 记录所在屏幕、后开窗口错位叠放 (cascade), 本 PR 只夹到当前屏可用区, 位置在 Wayland 上由合成器决定 |
| W5 | 单窗口 (默认开): 从别处打开文件夹 / 再次启动 = 在上次用的窗口加标签; 自己的 "新窗口" 仍开新窗口 | features.md:137-142; session.rs:1-20; app_windows.rs:1-3 | 缺 | 已补: `src/app/BrowseService.h` (D-Bus `org.hx.Erabu.Browse` `Open(path)`): `hx-erabu [PATH]` 先交给已开的浏览窗口 (`Picker.openInTab`: 一个文件夹一个标签, 文件则选中, 窗口提前) 后退出; Ctrl+N (`Picker.newWindow`) 带 `ERABU_NEW_WINDOW=1` 开独立窗口. 不一致: 没有 "单窗口" 设置开关 (设置页 s16), 多窗口会话 (每窗口各存一份) 未做: 会话只存最后关的窗口; 不区分虚拟桌面 |
| W6 | 关闭标签回收栈只在内存 | tabs.rs:464-469 | — | 已补 (一致: 不写盘) |

## 布局编辑器 (layout.rs, layout/, workspace/edit_layout*, explorer/bar_layout.rs)

| # | Arke | 出处 | 本 PR |
|---|---|---|---|
| L1 | 布局编辑器: 路径栏按钮/导航组/侧栏分区的顺序与显隐 | layout.rs:1-20; edit_layout.rs; bar_layout.rs | 不做 (本 PR): 排的是工具栏和侧栏的按钮 (s10/s11 区域的内容); 用户要的 "UI 可单独调试配置" 已由组件顶部 property 给出 |
| L2 | 驱动器/位置顺序 | layout/places.rs | 不做: 侧栏区域 s10 |
| L3 | 编辑器标记 | layout/marks.rs | 不做 (随 L1) |
| L4 | 标签放在标题栏 (tab_strip_place) | title_bar.rs:1-20 | 已补 (#69): 见窗口外壳节 X1 |
| L5 | 标签放侧栏 (竖排, Arke 默认) 与拆分标签页、两个标签合并成拆分 (merge_tabs/take_apart) | settings.rs:222-228; panes.rs:26-70, 186-250; sides.rs:784-982 | 不做 (本 PR): 用户要的是顶部 Tab 栏; 竖排形式另议 |

## 其它过了一遍、不属本区域的文件

- `explorer.rs` (Explorer 实体本身, 一侧的所有状态): 本区域只取了 "每侧一个" 这个结构 (Pane); 列表/选择/排序属 s12.
- `explorer/navigation.rs` (去某文件夹、Back/Forward/Up/刷新): Back/Forward 历史已移到每个标签 (T1); 导航细节 (重试、光驱) 不属本区域.
- `explorer/layout.rs` (列宽、预览宽度、面包屑折叠): 属列表/预览/路径栏区域.
- `key_reorder.rs`: 见 K13.

## 与其它区域约定的接口 (本 PR 提供; 对方未合入时这边是占位)

| 谁用 | 接口 | 本 PR 里 |
|---|---|---|
| 路径栏 (#59 已合入) | `win.splitToggleRequested()`, `win.newTabRequested(path, activate)`, `win.previewToggleRequested()` | `Main.qml` 声明这三个信号, `PaneRow` / `PathBox` 发出, `WindowFrame` 的 Connections 接: `toggleSplit / newTab(path, activate) / togglePreview`; 拆分按钮上放下文件夹 = `PaneRow.splitDropped(paths)` → `Picker.openBeside`; 同步/比较开关与比较计数在 `components/window/SplitTools.qml` (PaneRow 的 extras 槽); 后退/前进菜单 `Picker.history/goHistory` 走当前标签自己的历史 (`PanesController::step`) |
| 侧栏 (feat/arke-sidebar) | `Sidebar.canOpenTabs / canOpenWindows / canSplit`, `places.focusSidebar()` | `WindowFrame.canOpenTabs / canOpenWindows / canSplit` 只读属性 (侧栏绑 `frame.*`); `focusSidebar()` 属侧栏自己 (F6 区域切换 K12 归侧栏) |
| 压缩包 (feat/arke-archive) | `PeerFolder.setPeerFolderLookup(fn)` | 那边未合入: 合入后在 `Picker` 构造里 `setPeerFolderLookup([this]{ return m_layout.peerFolder(); })`; 现可用 `Picker.panes.peerFolder()` |
| 文件列表 (#58 已合入) | `components/list/DetailsView.qml` / `IconView` / `FlowView` / `StatusBar` / `EmptyFolder` (可多实例) | 已用: 每侧 `SideView` 各自一份, 模型来自该侧 `Pane` (`files`, `columns` = 该侧自己的 `ListColumns`, `grouped`); 比较时的标记列是 `ListColumns.comparing` 加的 `mark` 列 |
| 主页/命令面板 (s16) | 转到文件夹框 | T15 / K1 |
| 任何 "在新标签页打开" | `Picker.panes.openChildTab(folder, inFront)` / `openFolderTab` | T22 / T23 |
