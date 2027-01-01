# Arke 对比表: 文件列表区 (计划 s12, #46)

Arke rev df73254, 路径相对 `crates/app/src/`。HX-Erabu 路径相对仓库根。
状态: **有** = 迁移前已有且一致; **已补** = 本 PR 补上; **不一致** = 有但与 Arke 不同 (写明差别); **缺/不做** = 本 PR 不做 (写明原因)。

外观参数集中在 `qml/components/list/ListStyle.qml` (取自 Arke `crates/ui/src/theme.rs` 与 `explorer/layout.rs`), 组件只经属性/信号与 C++ 交互。

## 1. Details 视图: 列与表头 (explorer/details.rs, explorer/header.rs, prefs.rs Col)

| # | Arke 元素 / 交互 | Arke 源 | HX-Erabu 之前 | 本 PR |
|---|---|---|---|---|
| 1.1 | 名称列恒在最左, 其后可选列从左到右 | details.rs:1-12, prefs.rs:66-94 | 缺 (DetailList 固定 大小/修改时间) | 已补: `src/core/ListColumns.cpp` defs(), `qml/components/list/DetailsView.qml` columnX() |
| 1.2 | 默认列: 修改日期 / 类型 / 大小, 大小在最后 | prefs.rs:143-287, 350-369 Col::MOVABLE | 不一致 | 已补: ListColumns::defaultOrder() |
| 1.3 | 可选列: 创建日期, 扩展名, 属性(Unix 显示权限 rwx), 链接目标 | prefs.rs:190-229, details.rs:712-734, 963-973 | 缺 | 已补: FolderModel createdText/extensionText/permissionsText/linkTarget 角色 (`src/core/FolderModel.cpp:157-185`), ListText::extension/permissions |
| 1.4 | 压缩包内额外列 压缩后大小 / 比率 (OF_ZIP) | prefs.rs:89-93 | 有 (Main.qml 手写) | 已补: 并入 ListColumns::setArchive (`Picker.cpp` 连 ArchiveBrowser::activeChanged) |
| 1.5 | Dimensions (图片尺寸) 列 | dimensions.rs, prefs.rs:231-240 | 缺 | 不做: 需后台读图片/视频头的探测器 (Arke 自带解析器), 属预览区 (s14) 的媒体元数据, 那一路做好后再加列 |
| 1.6 | Length (时长) 列 | length.rs, prefs.rs:241-250 | 缺 | 不做: 同上, 需音视频时长探测 |
| 1.7 | Bitrate 列 | bitrate.rs, prefs.rs:251-260 | 缺 | 不做: 同上 |
| 1.8 | 单击表头按该列排序, 再点翻转; 新列起始方向 (名称/类型 A→Z, 日期大小 新/大在前) | details.rs:439-503, core sort.rs:50-57 | 有 | 有: `DetailsHeader.qml:136` startsAscending |
| 1.9 | Shift+单击表头加为第二/三排序键, 显示 1/2/3 小标 | details.rs:1-6, 439-503 | 缺 | 不做: FolderModel 只有单键排序 (`FolderModel::sortBy`), 多键需改 core 排序与 ViewStore 格式, 单独 PR |
| 1.10 | 排序箭头在标签旁 | header.rs:37-62 label_cell | 有 | 有: DetailsHeader.qml sort arrow |
| 1.11 | 列右缘分隔线拖动改宽, 夹在最小/最大宽 | header.rs:188-255, prefs.rs:503-510 clamp | 有 (DetailList) | 已补: ListColumns::setWidth + clampWidth (名称 160-1600, 其他 56-480) |
| 1.12 | 双击分隔线按屏上行自适应该列 | header.rs:117-131 autofit_column | 缺 | 已补: DetailsView.fitColumn() |
| 1.13 | Ctrl+小键盘加号: 全部列自适应 | commands.rs:598-605, header.rs:133-179 | 有 (Main.qml 内联测量) | 已补: 移入 DetailsView.fitAll(), Main.qml fitColumns() 只调用 |
| 1.14 | 自适应宽 = 粗体标签 + 箭头位 (s4+icon_sm)*2, 与屏上单元格最宽者取大, 再加 s4 | header.rs:163-179 fitted_width | 有 | 有: DetailsView.fittedWidth() |
| 1.15 | 名称列在 nameMin..nameMax 间跟随窗格, 用户改过后用用户宽 | layout.rs:103-117, theme.rs:629-631 | 不一致 | 已补: DetailsView.nameWidth |
| 1.16 | 列宽之外空白; 比窗格宽时横向滚动, 表头随动 | details.rs:7-9, 240-251 sideways_scroll | 缺 | 已补: DetailsView contentWidth + OverlayHeader |
| 1.17 | 拖表头到另一表头上移动列, 名称列固定第一; 落点线在目标左/右缘 | details.rs:504-522 move_column, 852-862 drop_side | 缺 | 已补: ListColumns::move/dropSide, DetailsHeader.qml:101-143 |
| 1.18 | 表头右键菜单: 调整此列宽度以适应内容 (空白处灰) / 调整所有列宽 / 各可选列勾选 / 重置列顺序 | menu/build.rs:1181-1225 | 缺 | 已补: DetailsView.openHeaderMenu() + runMenu() |
| 1.19 | 列设置 (显示/顺序/宽度) 按文件夹记忆, 未设过的跟全局 | folder_view.rs:340-360 columns_move, 506-525; folder_views.rs | 缺 | 已补: ViewStore "columns" (`src/core/ViewStore.cpp:43,62`), Picker::applyColumns + ListColumns::edited |
| 1.20 | "同时应用到子文件夹" (排序浮层勾选) | folder_views.rs:8-13, folder_view.rs:1-12 | 缺 | 不做: 属排序/视图选项浮层 (sort_flyout.rs), 由工具栏一路迁移 |
| 1.21 | 下载文件夹 (无记忆视图时) 按修改时间新到旧排序 | folder_view.rs:312-331 is_downloads / unremembered_view, 623-645; platform/linux/shell.rs:109 (XDG Download → KnownFolder::Downloads) | 缺 | 已补: `ViewStore::downloadsFolder` (QStandardPaths::DownloadLocation 即 XDG_DOWNLOAD_DIR, 须存在且非家目录) + `folderView` 无记忆时给 modified 降序, 记住的视图优先 (tst_statefiles views_downloadsNewestFirst); 1.20 的子文件夹规则链仍不做 |
| 1.22 | 链接目标在后台读并按列表缓存 | details.rs:12-13, 712-733 | 缺 | 不一致: 首次取数据时同步 QFile::symLinkTarget 并缓存 (`FolderModel.cpp:166`), 只对显示该列时求值 |

## 2. Details 视图: 行 (details.rs cells, view/list.rs, view/shells.rs, view/cells.rs, view/name_text.rs)

| # | Arke 元素 | Arke 源 | 之前 | 本 PR |
|---|---|---|---|---|
| 2.1 | 行高 32 (分屏 28), 左内边 16, 行 padding 12/16, 列间距 12 | theme.rs:369-403, 516-532; layout.rs:52-66 | 不一致 (HX-UI 默认) | 已补: ListStyle.qml |
| 2.2 | 悬停底色 / 选中底色 (有焦点用强调色淡底, 失焦中性), 圆角 8 | theme.rs:1690-1701 list_selection | 不一致 | 已补: DetailsRow.qml + ListStyle.selection() |
| 2.3 | 键盘光标环 | view/shells.rs | 有 | 有 |
| 2.4 | 隐藏项淡显 | view/decor.rs | 有 (dim) | 有: ListStyle.hiddenOpacity |
| 2.5 | 日期短格式: 今天 HH:mm / 昨天 HH:mm / M月D日 / Y/M/D | shell.rs:74-116, platform/linux/shell.rs:522-527 | 不一致 | 已补: ListText::shortTime (tst_listtext) |
| 2.6 | 大小 1024 进制 "1.8 KB"; 文件夹大小未算时空, 计算中 "…", 旧值淡显 | core format.rs:69-86, sizes.rs | 部分 | 已补: FolderModel sizeText/sizeSubtle (`FolderModel.cpp:496-500`) |
| 2.7 | 类型列文案: 文件夹/文件夹快捷方式/文件/已知扩展名中文名/系统 MIME 注释/"XX 文件" | core format.rs:138-162, 329-372 | 缺 | 已补: ListText::typeLabel |
| 2.8 | 扩展名列保留大小写带点 ".JPG" | details.rs:963-973 | 缺 | 已补: ListText::extension |
| 2.9 | 名称后的标签小书签, 最多 3 个再 "+N" | view/tag_marks.rs:1-60, SHOWN=3 | 缺 | 已补: TagMarks.qml, FolderModel tags 角色, TagColors |
| 2.10 | 指向标签时点亮同标签项, 其他淡出 | tagging.rs:1-15, tag_marks.rs:8-10 | 缺 | 不做: 需 TagStore 与标签区 (tagging/*) 的全局点亮状态, 属标签功能一路 |
| 2.11 | 文件夹只因内部有标签而亮时画空心书签+数量 | tag_marks.rs:76-100 holds_mark | 缺 | 不做: 同上 |
| 2.12 | 行空白处 (未选中行) 算空白, 可起框选; 图标与文字才拖动 | marquee.rs:5-8 (#917, #973) | 缺 | 已补: DetailsRow 只在图标/文字区起拖, 其余交给 DetailsView ground/Marquee |
| 2.13 | 文件图标: Arke 自绘彩色文件类型图标 | file_icons.rs, file_art | 不一致 (系统图标主题) | 不做: HX-Erabu 用用户 KDE 图标主题以与 Dolphin 一致 (用户自有特性: 同步本机 KDE), 不换成 Arke 自绘图 |
| 2.14 | 无列表处的文件夹图标按路径画 | folder_icon.rs | 有 (IconTheme) | 不做 (同 2.13 原因) |
| 2.15 | 行内重命名编辑器 (F2) | view/name_text.rs, typing.rs | 有 | 有: DetailsView InlineRename |

## 3. 分组 (explorer/groups.rs, menu/build.rs group_submenu)

| # | Arke 元素 | Arke 源 | 之前 | 本 PR |
|---|---|---|---|---|
| 3.1 | 按排序列分组 ("与排序相同") | groups.rs:1-20, 926-940 | 缺 | 已补: FolderModel::setGrouped + groupOf (`FolderModel.cpp:505`), Picker.grouped (按文件夹记忆 ViewStore "group") |
| 3.2 | 日期分组: 今天/昨天/本周早些时候/上周/本月早些时候/上个月/今年早些时候/年份/未来/未知 | core sort.rs:247-303 | 缺 | 已补: ListText::dateGroup |
| 3.3 | 大小分组: 空/微小/小/中/大/特大/巨大 | core sort.rs:219-232 | 缺 | 已补: ListText::sizeGroup |
| 3.4 | 名称分组: 0–9, A–Z (全角同), 其他 | core sort.rs:186-213 | 缺 | 已补: ListText::nameGroup |
| 3.5 | 中文名按拼音首字母分组, 简繁同组, 与同字母拉丁名同一节 (#1403) | core pinyin.rs:129-136 initial, data/pinyin.txt + pinyin-more.txt; groups.rs:1268; sort_filter.rs:106-116 | 缺 ("其他") | 已补: `scripts/gen-pinyin-initials.py` 从 Arke 数据生成 `src/core/PinyinTable.inc` (每字首字母 1 字节); `listtext::pinyinInitial/nameRank`; 按名称分组时 `ViewParams::nameGroups` 让字母组领先排序 (tst_listtext, tst_foldermodel chineseNamesGroupByPinyinInitial). 搜索的拼音匹配 (spellings, #217) 属搜索区, 不在本 PR |
| 3.6 | 分组依据 › 其他列 (非排序列) | menu/build.rs:667-700 | 缺 | 不做: FolderModel 分组键=排序键; 独立分组列需二级排序, 与 1.9 一起做 |
| 3.7 | 文件夹自成一组 | menu/build.rs:688-697 (#995) | 缺 | 不做: 依赖 "文件夹位置" 选项 (#309, sort_flyout), 该选项未迁移 |
| 3.8 | 组标题: 名称 + 数量, 点箭头折叠/展开, 点标题选中整组 | groups.rs:14-20, 828-866 | 缺 | 已补: GroupHeading.qml, DetailsView.toggleGroup/selectGroup |
| 3.9 | 组标题右键: 折叠所有分组 / 展开所有分组 / 分组依据 | menu/build.rs:1226-1255 | 缺 | 已补: DetailsView.openGroupMenu(), groupByRequested 信号 → Picker.grouped |
| 3.10 | 换文件夹时清空折叠状态 | groups.rs:20-23 | 缺 | 已补: DetailsView onFolderChanged |
| 3.11 | 键盘上下移动跳过折叠组内的行 | groups.rs (ListOf), selection.rs | 缺 | 已补: DetailsView Keys 跳过 foldedGroups 的行, 到头则反向找最近可见行 |
| 3.12 | 框选在分组列表中按组标题偏移计算 | marquee.rs:328-351 | 缺 | 已补: ListOps::rowTops/rowsBetween (tst_listops) |

## 4. 框选与选择 (explorer/marquee.rs, marquee/drawn.rs, selection.rs)

| # | Arke 元素 | Arke 源 | 之前 | 本 PR |
|---|---|---|---|---|
| 4.1 | 在空白处按下拖出框, 过阈值后选中框内项 | marquee.rs:1-20, drawn.rs | 缺 | 已补: Marquee.qml (Details/Icons/List 三视图共用) |
| 4.2 | Ctrl 框选: 保留原选择, 框内翻转 (#1950); 离开框的项恢复 | drawn.rs:316-361 select_hits, marquee_selection | 缺 | 已补: ListOps::marqueeSelection (tst_listops) |
| 4.3 | 光标移到最后命中项 | drawn.rs:316-335 | 缺 | 已补: Marquee.selectUnder |
| 4.4 | 拖出上下边缘自动滚动, 半个越界量一拍 | drawn.rs:72-101, dnd.rs SCROLL_TICK | 缺 | 已补: Marquee edge Timer |
| 4.5 | List 视图框拖出左右缘横向滚动 | marquee.rs:8-9 | 缺 | 已补: Marquee.sideways (FlowView) |
| 4.6 | 框: 圆角 4, 强调色淡底 + 线 | drawn.rs:474-500 marquee_box | 缺 | 已补: Marquee.qml Rectangle |
| 4.7 | 框选命中行 = 框与行区间相交 | drawn.rs:404-412 lines_between, 459 hits | 缺 | 已补: ListOps::linesBetween |
| 4.8 | 空白处单击清除选择 (Ctrl 保留) | selection.rs | 有 (Details); 缺 (Icons) | 已补: IconView.qml ground |
| 4.9 | 触摸: 沿滚动方向滑动即滚动, 其他方向是按下 | marquee.rs:11-13 (#2409) | 缺 | 不做: 桌面 Linux 目标无触屏要求, Qt Flickable 已处理滑动滚动 |
| 4.10 | 键: 方向/Home/End/PgUp/PgDn, Shift 扩展, Ctrl 只移光标, Ctrl+A, Space 选, 按字跳转 | selection.rs | 有 | 有: DetailsView Keys, FlowView Keys |

## 5. 视图模式与图标大小 (icons.rs, flow.rs, view/flow.rs, commands.rs:540-595)

| # | Arke 元素 | Arke 源 | 之前 | 本 PR |
|---|---|---|---|---|
| 5.1 | Ctrl+Shift+6 详细信息 | commands.rs:548-553 | 有 | 有 |
| 5.2 | Ctrl+Shift+1/2/3/4 超大/大/中/小图标 | commands.rs:555-582, icons.rs:1-10 | 有 (#54) | 有 |
| 5.3 | Ctrl+滚轮 / 触摸板捏合按 Details→List→图标阶梯缩放 | icons.rs:46-140, 95-114 order | 有 (不含 List) | 已补: Main.qml zoomStep 插入 List (flow) 档; 三个视图都接 Ctrl+滚轮 |
| 5.4 | Icons 视图空白处框选与单击清选 | marquee.rs, view/grid.rs | 缺 | 已补: IconView.qml (ThumbnailGrid 上加) |
| 5.5 | Ctrl+Shift+5 List 视图: 小图标+名称, 竖排流入下一列, 横向滚动, 滚轮也横向 | commands.rs:584-589, flow.rs:1-25 | 缺 | 已补: FlowView.qml, Main.qml Ctrl+Shift+5 → Picker.view="flow" (按文件夹记忆) |
| 5.6 | List 视图每列宽按该列最长名 (min_cell 140 .. 列表宽), 截断时提示全名 | flow.rs:9-18, 38-60 | 缺 | 不一致: FlowView 全部列同宽 (取屏上最长名), 截断有 Tooltip; 逐列测宽需自绘布局, 下一步 |
| 5.7 | List 视图键: 上下跨列, 左右到相邻列同行, PgUp/PgDn 一屏列 | flow.rs:19-21 | 缺 | 已补: FlowView Keys |
| 5.8 | List 视图行内重命名 | view/flow.rs | 缺 | 不做 (本 PR): FlowView 未挂 InlineRename, F2 在 Details/Icons 可用 |
| 5.9 | Ctrl+Shift+9 照片墙视图 | commands.rs:591-596, photos.rs, view/photos.rs | 缺 | 不做: 需按拍摄日期的时间线、缩略图批量解码与 EXIF 读取, 是独立的大块视图, 单独计划 |
| 5.10 | 列视图 (Finder 式 Miller 列 + 预览列) | columns.rs:1-40 | 缺 | 不做: 独立视图含每级路径列、驱动器根列与右侧预览, 依赖预览区组件, 体量接近一个区域, 单独计划 |
| 5.11 | List 视图拖出选中项 (按在已选项上保留选择) 与拖入: 落在文件夹上进该文件夹, 否则进当前文件夹 | view/flow.rs, view/list.rs (与 Details 同一套拖放) | 缺 | 已补: FlowView dragData/dragActions/DropArea + dropOnIndex, Main.qml 接 win.dropFiles |

## 6. 文件夹大小 (sizes.rs, asked_sizes.rs, status_total.rs)

| # | Arke 元素 | Arke 源 | 之前 | 本 PR |
|---|---|---|---|---|
| 6.1 | 屏上与选中的文件夹后台逐个算大小, 低优先级, 不跟随链接, 不跨文件系统, 网络挂载不算 | sizes.rs, core dirsize.rs | 缺 | 已补: `src/core/FolderSizes.cpp` walk/want/walkable (tst_foldersizes) |
| 6.2 | 所有窗格共享缓存, mtime 未变且在可信期内复用, 过期显示旧值并重算 | sizes.rs SharedSizes, trusted_until | 缺 | 已补: FolderSizes 共享缓存 |
| 6.3 | F5 遗忘所有大小 | sizes.rs | 缺 | 已补: FolderModel::reload → FolderSizes::refresh (`FolderModel.cpp:293`) |
| 6.4 | "计算文件夹大小" 关闭时选中文件夹可点 "计算大小" 单独算 | asked_sizes.rs:1-15, 87-135 | 缺 | 不做: HX-Erabu 无该设置开关 (设置页未迁移), 本地盘总是算; 网络盘选中文件夹的 "计算大小" 链接留待设置页 |
| 6.5 | 状态行点项目数显示/隐藏本文件夹大小: "文件共 X" · "正在计算…" / "含子文件夹共 Y"; 提示 显示/隐藏文件夹大小 | status_total.rs:1-15, 52-160 | 缺 | 已补: ListStatus.totalShown/toggleTotal, FolderModel::folderTotal, StatusBar.qml Tooltip |
| 6.6 | 离开文件夹或搜索时隐藏并停止遍历 | status_total.rs:16 | 缺 | 已补: ListStatus folderChanged 与搜索时 `FolderModel::stopTotal` (`src/app/ListStatus.cpp`) |

## 7. 状态行 (status_chip.rs, view/context_bar.rs info_parts)

| # | Arke 元素 | Arke 源 | 之前 | 本 PR |
|---|---|---|---|---|
| 7.1 | 列表下独立一行, 高 s_24, 从名称列起点开始, 12px subtle 文字, 无背景无分隔线 | status_chip.rs:1-12, 118-170 | 不一致 (BottomBar 里 "N 项") | 已补: StatusBar.qml 挂在列表下; BottomBar 浏览模式不再显示计数 |
| 7.2 | "16 个项目"; 过滤时 "匹配 3 个，共 16 个项目" | context_bar.rs:1036-1110 | 不一致 | 已补: ListText::folderInfo |
| 7.3 | "另有 2 个隐藏项（Ctrl+H 显示）" | context_bar.rs info.hidden | 部分 (空状态里) | 已补 |
| 7.4 | 选中: "已选择 N 个 · 大小 (不含 K 个文件夹) · 修改于 … · 创建于 …" (单项才有日期) | status_chip.rs:57-111 | 缺 | 已补: ListText::selectionInfo, ListStatus.selection |
| 7.5 | 加载中不显示计数, 但行一直在, 列表不跳高 | status_chip.rs:113-117, context_bar.rs:1077-1099 | 缺 | 已补 |
| 7.6 | 窄窗格时选中信息先截断, 计数不截 | status_chip.rs:195-205 | 缺 | 已补: StatusBar selection Text 宽度受限 elide |
| 7.7 | 右侧标签角落 (列出本文件夹用到的标签, 点亮/钉住) | status_chip.rs:9-12, tagging/list.rs | 缺 | 不做: 依赖 2.10 的标签点亮状态与 TagStore, 属标签功能一路 |
| 7.8 | 状态行右键菜单 (关掉标签角落) | status_chip.rs:176-185 open_status_menu | 缺 | 不做: 唯一菜单项是标签角落开关, 随 7.7 |
| 7.9 | 设置里关掉状态行时仅留读屏用状态 | status_chip.rs:125-145 | 缺 | 不做: 设置页未迁移 |

## 8. 空文件夹与错误 (view/list.rs:1240-1270, facts.rs:20-35)

| # | Arke 元素 | Arke 源 | 之前 | 本 PR |
|---|---|---|---|---|
| 8.1 | 空文件夹: 图标 + "此文件夹为空" | locales/browse.yml list.empty | 不一致 ("空文件夹") | 已补: EmptyFolder.qml |
| 8.2 | 提示 "将文件拖到这里，或按 %{shortcut} 新建文件夹" (只在可新建处) | facts.rs:28-31, browse.yml list.empty_hint | 缺 | 已补: EmptyFolder.hint, Main.qml fillable (非最近/非压缩包/无过滤) |
| 8.3 | 过滤无结果 / 无权限 / 不存在 | view/list.rs | 有 | 有: 标题沿用, 组件换为 EmptyFolder |

## 9. 每文件夹视图记忆 (folder_views.rs, folder_view.rs)

| # | Arke 元素 | Arke 源 | 之前 | 本 PR |
|---|---|---|---|---|
| 9.1 | 视图、图标大小、排序按文件夹记忆 | folder_views.rs:1-5 | 有 | 有 |
| 9.2 | 分组按文件夹记忆 (#478) | folder_view.rs:1-6 | 缺 | 已补: ViewStore "group" |
| 9.3 | Details 列按文件夹记忆 (#732 #1020) | folder_view.rs:506-525 | 缺 | 已补: ViewStore "columns" |
| 9.4 | 搜索结果不记不套用 | folder_view.rs:14 | 部分 ("recent:" 不记) | 有: Picker 对 recent: 不记列 |

## 10. 其余本区域文件

| # | Arke 文件 | 内容 | 本 PR |
|---|---|---|---|
| 10.1 | ahead.rs | 窗口创建期间预先列目录, 冷启动提前 | 不做: Arke 的多窗口单实例启动流程专属; HX-Erabu 作为 portal 常驻进程, 列目录已在 FolderWorker 线程, 无等价窗口创建等待 |
| 10.2 | localized_names.rs | 读 desktop.ini 的本地化文件夹名 (#370) | 不做: 仅 Windows (`localized::may_have_name` 只认 desktop.ini), Linux 无对应 |
| 10.3 | file_icons.rs / folder_icon.rs | 自绘彩色图标 | 不做: 见 2.13 |
| 10.4 | view/tag_marks.rs 平铺上的单个大书签 | tag_marks.rs:10-12 | 不做: ThumbnailGrid 单元格未开放角标插槽, 需改 HX-UI |
| 10.5 | explorer/hover_info.rs | 指针停在项上的提示: 类型、版本/像素/时长、大小、日期、标签、被截断的全名 (#865) | 部分: 只有截断时提示全名 (FlowView Tooltip); 完整提示不做: 需按类型读元数据 (程序版本、图片像素、视频时长), 属属性/预览一路 |
| 10.6 | explorer/refresh_flash.rs | F5 后列表从空白淡入, 表示已是最新 (#612) | 缺, 待做: 需 FolderModel 报告"本次刷新的列表已到" 再让视图淡入; 本 PR 未做 |
| 10.7 | explorer/typing.rs | 键入跳到名称开头匹配的项; 输入法组字框在光标项下 | 有 (ItemViewKit typeAheadRole); 输入法组字框不做: HX-UI ItemViewKit 未开放输入法组字, 需改 HX-UI |
| 10.8 | explorer/point.rs | 单击模式下指针停留即选中 (#46) | 不做: 依赖设置页的 "单击打开" 开关, HX-Erabu 无单击模式 |
| 10.9 | explorer/program_marks.rs | 其它程序的覆盖图标 (同步勾、加密锁) 画在名称后 (#743) | 不做: 来源是 Windows 覆盖图标处理器 (platform/windows/overlay_host.rs), Linux 无等价源 |
| 10.10 | explorer/version_marks.rs | Git/SVN 状态标记在名称后 (#271) | 不做: 需后台 VCS 读取 (core vcs), 独立功能, 单独计划 |
| 10.11 | explorer/selection_totals.rs | 选中合计: 总大小、文件/文件夹数、修改时间范围、按类型计数 | 已补: ListStatus.selection + ListText::selectionInfo (见 7.4); 按类型计数给预览区的部分不在本区域 |

## 统计

- 行数: 103
- 有 (迁移前已一致, 保持): 13
- 已补 (本 PR): 60
- 不一致 (已写明差别): 2 (1.22 链接目标同步读, 5.6 List 视图列同宽)
- 部分: 1 (10.5 悬停提示只有截断全名)
- 缺, 待做: 1 (10.6 刷新淡入)
- 不做 (每条写了原因): 26

## 测试

- `tests/tst_listtext.cpp` 日期/大小/类型/分组/状态行文案
- `tests/tst_listcolumns.cpp` 默认列、切换、移动、重置、宽度夹取、压缩包列、JSON 往返
- `tests/tst_foldersizes.cpp` 遍历求和 (不跟链接)、后台求值、共享缓存、遍历中取消并销毁、描述符上限下 1100 个子文件夹、按大小排序
- `tests/tst_statefiles.cpp` views_downloadsNewestFirst (1.21)
- `tests/tst_foldermodel.cpp` chineseNamesGroupByPinyinInitial (3.5)
- `src/app/tests/tst_listops.cpp` 框选选择、行区间、分组行位置
- `src/app/tests/tst_listui.cpp` DetailsView / IconView / FlowView / StatusBar / EmptyFolder offscreen 实例化与交互
