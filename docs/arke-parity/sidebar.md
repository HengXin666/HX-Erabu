# 左侧侧栏 — Arke 对比表 (s10, Refs #48)

Arke 源码 rev `df73254` (crates/app/src/**、crates/platform/src/linux/**、crates/app/locales/*.yml 的 zh-CN 文案)。
"之前" 指本 PR 之前的 main (`3df65e7` #55 合入的侧栏: `qml/PlacesPane.qml`、`src/app/Picker.cpp` loadPlaces/loadDevices、
`src/core/Mounts.cpp`)。"本 PR" 指 `feat/arke-sidebar`。

状态: **有** = 之前已一致 · **已补** = 之前缺/不一致, 本 PR 做了 · **自有** = 用户自有特性 (BRIEF 例外, 非 Arke) ·
**不做** = 定位到 Arke 但本 PR 不做, 写明原因 · **Linux** = Arke 此处是 Windows 专有, Linux 上 Arke 本身也没有/返回 Unsupported。

## 结构 (逻辑与 UI 分离)

| 层 | 文件 | 作用 |
|---|---|---|
| core (纯 Qt Core, `tests/tst_places.cpp` 单测) | `src/core/UserPlaces.{h,cpp}` | KDE `user-places.xbel` 读/原样写回 (增删改名改图标隐藏移动, 未知元数据保留) |
| | `src/core/Favorites.{h,cpp}` | Arke 的磁贴/列表/分组/全部以列表显示 (settings/favorites.rs、settings/groups.rs) |
| | `src/core/Mounts.{h,cpp}` (扩) | `Mount::isStorage`/`isWhole`、`storageDrives` (全部真实存储挂载, 去重绑定挂载)、`diskClass` (/sys 可弹出判断) |
| | `src/core/UDisksModel.{h,cpp}` | UDisks2 对象→模型, Arke 弹出计划 `plan`, 未挂载卷 `unmounted` |
| | `src/core/NetPlaces.{h,cpp}` | 添加网络位置表单→URL、gio URL、gvfs 挂载目录匹配、gio 应答/错误、名字 |
| app (`src/app/tests/tst_sidebar.cpp` 单测) | `src/app/SidebarModel.{h,cpp}` | QML 单例 `Sidebar`: 扁平行模型 + 菜单 + 动作 + 状态 (独立 `sidebar.json`) |
| | `src/app/Disks.{h,cpp}` | UDisks2 D-Bus (GetManagedObjects、热插拔信号、Mount/Unmount/Eject 异步) |
| | `src/app/NetMounts.{h,cpp}` | `gio mount` / `gio mount -u` 异步 |
| QML (`qml/components/sidebar/`) | `SidebarLook.qml` | 外观参数集中 (高度/缩进/磁贴/颜色) |
| | `SidebarPane.qml` | 根组件, 只通过 `sidebar`/`picker`/`actions` 属性与外部交互, 可单独加载 (tst_sidebar 就这样加载) |
| | `SectionHeading.qml` `PlaceRow.qml` `FavoriteTiles.qml` `GroupTitle.qml` `SidebarFoot.qml` `SidebarRail.qml` `AddNetworkDialog.qml` | 各行/部件 |
| 公共文件 | `qml/Main.qml` 只换挂载 (PlacesPane → SidebarPane, +10 行; rebase 到 #59 后: 标题行侧栏按钮/F6 接 `Sidebar.railed`/`places`, 路径栏 › 的 thisPc/network 改读 `Sidebar.thisPc/network`, 删 `win.sidebarShown` 与 Ctrl+B 重复 Shortcut; rebase 到 #60 后: 回收站行 → `fileUi.openTrash()`, 拖放 → `dropPolicy: FileActions` / `dropInto: fileUi.dropInto`); `qml/components/toolbar/RegionFocus.qml` 侧栏区域调 `focusSidebar()`; `src/app/CMakeLists.txt` QML glob 改 `GLOB_RECURSE` + 3 个源文件 + tst_sidebar; `src/core/CMakeLists.txt` +4 源; `tests/CMakeLists.txt` +tst_places; `src/app/Picker.{h,cpp}` 删掉迁走的侧栏代码; `src/app/main.cpp` self-test 计数改读 Sidebar; `src/core/ViewStore.{h,cpp}` +`uiValue/setUiValue` |

## Arke 文件逐个过 (本区域)

| Arke 文件 | 内容 | 本 PR 结论 |
|---|---|---|
| workspace/sidebar.rs | 侧栏总述、`SidebarAction` 全部动作 (76-286)、`place_icon` (986) | 逐条见下表 A/B/C/D |
| workspace/sidebar/layout.rs | 分区顺序、滚动、被切掉行变淡 (`cut_opacity` 125)、标签页让位 | 见 L 行 |
| workspace/sidebar/sections.rs | 标题行、折叠、隐藏/上下移、空白处菜单 | 见 S 行 |
| workspace/sidebar/favorites.rs | 收藏列表行、回收站行、改名、拖放处 | 见 F 行 |
| workspace/sidebar/tiles.rs | 磁贴网格布局与拖动 | 见 T 行 |
| workspace/sidebar/groups.rs | 收藏分组 | 见 G 行 |
| workspace/sidebar/pin_drag.rs、workspace/pindrop.rs | 收藏拖动重排、拖出移除+撤销、外部拖入添加 | 见 D 行 |
| workspace/sidebar/tree.rs、tree_run.rs | 此电脑/网络的文件夹树、驱动器行、跟随当前文件夹 | 见 P/N/R 行 |
| workspace/sidebar/menu.rs、submenu.rs | 各处右键菜单行 | 见 M 行 |
| workspace/sidebar/actions.rs | 菜单动作执行、弹出/断开 | 见 M/P 行 |
| workspace/sidebar/foot.rs | 底部工具条 (设置/工作区/暂存架/回收站) | 见 B 行 |
| workspace/sidebar/tabs.rs | 侧栏里的标签页列表 | 不做: 属 window 区域 s9 (#47) 的标签页 |
| workspace/sidebar_keys.rs | 侧栏键盘导航 + F6 | 见 K 行 |
| workspace/sidebar_edge.rs | 拖边改宽、双击复位、拖窄收成图标列 | 见 E 行 |
| workspace/rail.rs | 收起的图标列 (Ctrl+B) | 见 E 行 |
| workspace/place_rename.rs | 网络位置/树文件夹原地改名 | 见 M14/R6 |
| known_places.rs | 已知文件夹 (桌面/下载…) 的名与图标 (Windows `SHGetKnownFolderPath`) | Linux 等价: XDG 用户目录 (见 F2) |
| quick_access.rs | 把 Windows 资源管理器"快速访问"的固定项同步为收藏 (单向) | Linux: Arke 读 GTK 书签; 本 PR 按用户要求同步 Dolphin (见 X 行) |
| place_names.rs | 网络位置/收藏的自定义名、`share_label`、`remote_label`、`clean_name` | 见 N5、F6 |
| drive_looks.rs | 驱动器图标种类 (U 盘/光盘/外接)、BitLocker 锁、映射盘断开叉 | Linux: Arke Linux `drive_look` 恒为 Fixed (shell.rs:2069), 图标统一磁盘; 见 P9 |
| drive_check.rs | Windows 盘符无通知时补查 | Linux: Arke 用 mount_watch (见 P8) |
| disk_turns.rs | 机械盘读盘排队 | 不属侧栏 UI (缩略图/文件夹大小调度), 不做 |
| cloud_places.rs | OneDrive 等云同步根 | Linux: Windows Cloud Files 专有, 不做 |
| net_dialog.rs | 添加网络位置 / 登录 / SFTP 主机密钥 / 明文 http 许可 | 见 N 行 |
| net_space.rs | 网络盘可用空间异步读取 | 见 N7 |
| remote crate (sftp/dav/ftp/mtp 客户端) | Arke 自带远程协议客户端 | Linux 缺口: 用 gvfs (`gio mount`) 代替, 见 N2 |
| platform/src/linux/mounts.rs | 挂载表解析、`is_listed`、`space` | 见 P1-P3 |
| platform/src/linux/mount_watch.rs | mountinfo POLLPRI 热插拔 | 有 (见 P8) |
| platform/src/linux/udisks.rs | 弹出计划、忙碌进程名、`is_ejectable` | 见 P5-P7 |
| platform/src/linux/smb.rs | `gio mount smb://`、gvfs 目录、应答顺序、错误原因 | 见 N2-N4 |
| platform/src/linux/gvfs_devices.rs | gvfs 手机/相机 (MTP/PTP) + MountTracker 监听 | MountTracker 监听: 有 (N6); MTP 手机当设备浏览: 不做 (需 Arke 的 remote 虚拟文件系统, HX-Erabu 无; gvfs 挂载的手机文件夹仍可在文件列表里打开) |
| platform/src/linux/bookmarks.rs | GTK 书签 | 有 (无 KDE 位置文件时的回退, 见 X5) |
| platform/src/linux/disks.rs | 固定盘/网络盘根 (全局搜索用) | 不属侧栏 (全局搜索), 不做 |
| app/src/platform/linux/shell.rs | `folder_places` (94)、`drive_places` (134)、`share_places` (170)、`connects_smb` (472)、`net_connect` (490)、`open_in_other_file_manager` (238)、`is_ejectable`/`eject_drive` (1250-1262) | 见各行 |

## 表

### L 布局与分区 (sidebar/layout.rs, layout.rs:145, sections.rs)

| # | Arke 元素/交互 | Arke 出处 | 之前 (main) | 本 PR |
|---|---|---|---|---|
| L1 | 分区内建顺序: 主页、收藏夹、回收站、暂存架、此电脑、网络、标签页 | layout.rs:145-153 `Region::Sidebar` | 最近/收藏夹/此电脑/网络/文件夹树 (PlacesPane.qml:50-120), 不一致 | **已补**: `builtinSections` home/favorites/recycleBin/thisPc/network (SidebarModel.cpp:43); 暂存架、标签页不在本区 (见 B3、tabs.rs) |
| L2 | 各区可隐藏、可上移/下移, 顺序记住 | sections.rs:282 `item_menu`, arrange.rs:117 `item_rows` | 缺 | **已补**: 标题菜单 隐藏“X”/上移/下移, `sections`/`hiddenSections` 存 sidebar.json |
| L3 | 分区列表独立滚动, 底部条不动 | layout.rs:36 `scrolling` | Flickable 整体滚 (PlacesPane.qml:37), 树在下面固定 8 行 | **已补**: ListView 滚动 + SidebarFoot 固定 |
| L4 | 被底边切掉的行按被遮比例变淡 | layout.rs:125 `cut_opacity` | 缺 | **不做**: 纯视觉 (gpui 无 Mica 渐变的替代), HX-UI 的 ScrollBar 已表示可滚; 不影响功能 |
| L5 | 标题之间无分隔线, 只有标签页下方一条细线 | sections.rs:214 `section_rule` | 一致 (无线) | **有** |
| L6 | 标签页在侧栏时与地点区分高度的分隔线 | layout.rs:1-10 | — | **不做**: 标签页属 s9 |
| L7 | 各区标题折叠后只剩标题, 网络折叠时 "+" 仍在 | tree.rs:1275 | 折叠有, 网络无 "+" | **已补** |

### S 标题行 (sections.rs)

| # | Arke | 出处 | 之前 | 本 PR |
|---|---|---|---|---|
| S1 | 标题: 灰图标 + 14px 半粗全墨标题, 行高同行 | sections.rs:180 `section_label` | SidebarHeading.qml 一致 | **有** (移为 components/sidebar/SectionHeading.qml) |
| S2 | 图标: 收藏夹=图钉、此电脑=驱动器、网络=地球 | sections.rs:245 | 一致 | **有** |
| S3 | 点击折叠/展开, 记住 | sections.rs:137 | 有 (Picker.toggleSection, views.json) | **有**, 改存 sidebar.json 并一次性迁移旧 `collapsed` (SidebarModel.cpp 构造) |
| S4 | 折叠箭头: 悬停显示, 折叠时常显, 转动动画 | sections.rs:149 | 一致 | **有** |
| S5 | 此电脑再展开时追上当前文件夹 | sections.rs:137-145 | 缺 | **已补** (`toggleSection` → `followCurrent` 当跟随开启) |
| S6 | 标题右键菜单 = 隐藏/上下移 + 空白处菜单 | sections.rs:277 | 缺 | **已补** `sectionMenu` |
| S7 | 收藏夹标题菜单: "全部以列表显示" (勾选)、"加回默认文件夹" | sections.rs:286-304 | 缺 | **已补** |
| S8 | 空白处菜单: "显示隐藏的项目 ›" (隐藏的区与地点)、"重置侧边栏区域"、"展开到当前文件夹" (勾选, 默认关) | sections.rs:324, settings.rs:1551 | 缺 | **已补** `spaceMenu` |
| S9 | Home 不是标题而是一行 "主页" (房子图标) | sections.rs:230, :247 | "最近" 行 (PlacesPane.qml:52) | **已补**: "主页" 行, 点击 `homeRequested` — 主页页面属 s16, 暂时 Main 接到 `recent:///` |
| S10 | 标题键盘: Enter 折叠/展开, Shift+F10 菜单, Shift+Alt+↑↓ 移动区 | sections.rs:258 `heading_row` | 缺 | **已补** (SidebarPane Keys) |

### F 收藏夹 (favorites.rs, settings/favorites.rs)

| # | Arke | 出处 | 之前 | 本 PR |
|---|---|---|---|---|
| F1 | 收藏 = 磁贴 (最多 12) + 下方列表 | settings.rs:53, favorites.rs:207 `render_pins` | 磁贴=已知文件夹, 列表=GTK 书签 | **已补** `Favorites` (core); 成员与顺序来自 Dolphin 位置文件 (X 行) |
| F2 | 默认磁贴: 桌面/下载/文档/图片/音乐/视频 (存在的) | settings/favorites.rs:13, platform/linux/shell.rs:94 | 有 | **有** (Config::known) |
| F3 | 添加到收藏夹: 磁贴有空位进磁贴, 否则进列表并提示 "磁贴已满，已添加到下方列表" | settings/favorites.rs:62, actions.rs:289-314 | 缺 | **已补** `pin` (写回 xbel) |
| F4 | 从收藏夹中移除, toast 带撤销 | actions.rs:291, pin_drag.rs:536 | 缺 | **已补** `unpin` + `undoTakeOff`; KDE 系统项改为 IsHidden (Dolphin 对系统项只能隐藏) |
| F5 | 移到下面的列表 / 移到磁贴 | menu.rs:780-806 | 缺 | **已补** |
| F6 | 收藏改名 (只改显示名), 空名或默认名恢复默认 | favorites.rs:839, place_names.rs:290/308 | 缺 | **已补**, 名字写 xbel `<title>` (Dolphin 同步) |
| F7 | 更改图标… / 还原默认图标 (本机图片, 网络上的/不能画的拒绝并提示) | actions.rs:31, menu.rs:577 | 缺 | **已补** (FileDialog → `setFavoriteIcon`, 写 xbel `bookmark:icon`) |
| F8 | 收藏的文件夹不在了: 菜单只留不需要文件夹的行 | menu.rs:561 | 缺 | **已补** (`gone` 时过滤, 行变淡) |
| F9 | 收藏列表行可展开文件夹树, 与此电脑下同一文件夹各开各的 | tree.rs:159 (#424) | 缺 | **已补** (`m_openFav`/`m_openPc` 两套) |
| F10 | 全部以列表显示 / 再点回磁贴 (前 N 个回磁贴) | settings/favorites.rs:353 | 缺 | **已补** |
| F11 | 加回默认文件夹 | sections.rs:297 | 缺 | **已补** (取消 xbel IsHidden 或补回书签) |
| F12 | 收藏可以是文件 (#348) | menu.rs:613 `file_menu` | 缺 | **不做**: KDE 位置文件只收文件夹; Dolphin 也不把文件放进位置。后续如需要再单独存 |
| F13 | 收藏行点击打开、中键新标签页 | favorites.rs:41 | 点击有 | **有/已补** 中键在 `canOpenTabs` 时 (待 s9) |
| F14 | 磁贴/行 Tooltip "路径（中键在新标签页中打开）" | workspace.yml sidebar.tile_tooltip | 磁贴 Tooltip=路径 | **有** (中键提示待 s9) |
| F15 | 属性窗口的 添加到收藏夹 / 从收藏夹移除 (文件夹) | properties/commands.rs:216 `toggle_favorite`, :233 `is_favorite`; settings/favorites.rs:57 `is_pinned` | #65 PropertiesDialog 有按钮, `canFavorite` 恒 false | **已补**: `SidebarModel.favoritePaths` (磁贴+列表, 不含主目录) / `setFavorite(path, on)` (可撤销); FileUi 的 PropertiesDialog `canFavorite: true` 接上 (tst_sidebar `favoriteFromProperties`) |

### T 磁贴 (tiles.rs)

| # | Arke | 出处 | 之前 | 本 PR |
|---|---|---|---|---|
| T1 | 每行个数: 名字至少 56px, 最多 4 最少 2, 4 和 3 都行时取末行更满的 | tiles.rs:624 `split_tiles` | 有 (FavoriteTiles.qml) | **有** |
| T2 | 磁贴 56/48 高, 图标 20/18, 静止无底色, 当前/悬停填色 | tiles.rs:65-70, :186 | 有 | **有** |
| T3 | 拖动磁贴重排 (像手机桌面) | tiles.rs:376 `tile_drag_shell`, pin_drag.rs:361 | 缺 | **已补** (DragHandler → `moveTile`) |
| T4 | 拖出侧栏即移除, toast 撤销 | pin_drag.rs:315/489 | 缺 | **已补** (`takenOff` → `takeOff`) |
| T5 | 外部拖文件夹到磁贴间隙/"添加到收藏夹" 虚线槽插入 | tiles.rs:491, pindrop.rs | 缺 | **已补**: 拖到"收藏夹"标题或分组=添加 (D2); 文件拖到磁贴上时最后一块后面出现"添加到收藏夹"槽 (自成一行, tiles.rs:487/534), 放下=加到磁贴末尾 (`tiles:gap`); 磁贴边缘的插入细线见 D4 |
| T6 | 磁贴自定义图标 | favorites.rs:450 | 缺 | **已补** (xbel 图标, 主题名→`image://erabu-icon`, 路径→file://) |

### G 分组 (groups.rs, settings/groups.rs)

| # | Arke | 出处 | 之前 | 本 PR |
|---|---|---|---|---|
| G1 | 移到分组 › (各组打勾当前, 不分组, 新建分组…) | groups.rs:619 | 缺 | **已补** |
| G2 | 新建分组 = 名为"新分组" (重名加数字), 标题立即可改名 | groups.rs:570, workspace.yml sidebar.new_group_name | 缺 | **已补** (`newGroup` → `renameRequested`) |
| G3 | 分组标题: 点击折叠 (记住), 折叠时显示数量 | groups.rs:307/448 | 缺 | **已补** GroupTitle.qml |
| G4 | 分组菜单: 重命名、删除分组 (收藏留在列表, 提示) | groups.rs:83 | 缺 | **已补** |
| G5 | 空分组提示 "将收藏拖到此处" | groups.rs:418 | 缺 | **已补** |
| G6 | 拖收藏进分组框 | groups.rs:9-12 | 缺 | **已补** (行拖到分组标题/空提示) |
| G7 | 拖动分组标题重排分组 | groups.rs:460-510 | 缺 | **已补**: Shift+Alt+↑↓ 移动分组 (groups.rs:518); 鼠标拖标题放到另一分组 (标题或其中的行) 上 = 占它的位置 (groups.rs:480 `move_group`, `moveGroupOnto`) |
| G8 | 分组框外框/点亮 | groups.rs:208 | 缺 | **部分**: 标题有框线与放入时高亮, 整组框未画 |

### B 回收站与底部条 (favorites.rs:501-668, foot.rs)

| # | Arke | 出处 | 之前 | 本 PR |
|---|---|---|---|---|
| B1 | 回收站默认在底部条 (图标), 可"移到上面的列表"成为一个区 | foot.rs:5-9, arrange.rs:252 `foot_row`, settings.rs:121 | 缺 | **已补** (SidebarFoot + `recyclePinned`) |
| B2 | 回收站菜单: 在新标签页中打开、全部还原、清空回收站 (先确认) + 区菜单 | favorites.rs:646 | 缺 | **已补** (确认用 ConfirmDialog; 还原/清空在 C++ 按 freedesktop Trash 规范) |
| B3 | 底部条: 设置、已保存工作区、+、暂存架 | foot.rs:254 | — | **不做**: 设置在工具栏 (s16), 工作区/暂存架属 window (s9)/无此功能 |
| B4 | 文件拖到回收站 = 移到回收站, Shift = 永久删除 | favorites.rs:810 | 缺 | **已补**: 走 #60 的 DropPolicy (`FileActions.dropDecision` target trash → recycle / Shift 永久删除 (先问) / Alt 或右键弹放下菜单), `fileUi.dropInto` 执行 |
| B5 | 回收站点击打开回收站页 | favorites.rs:521 | 缺 | **已补**: 回收站行 (列表、底部条、图标列) 发 `trashRequested` → Main `fileUi.openTrash()` (#60 的 TrashPage); 之前 (无回收站页时) 打开 `~/.local/share/Trash/files` |

### P 此电脑 / 驱动器 (tree.rs, platform/linux)

| # | Arke | 出处 | 之前 | 本 PR |
|---|---|---|---|---|
| P1 | 此电脑: 用户文件夹 (以自身名), 然后驱动器, 根在前叫 "文件系统" | shell.rs:94/134, drive.root | 有 | **有** |
| P2 | 列哪些挂载: 根、/media、/run/media、/mnt、家里的、x-gvfs-show; 不要系统的/隐藏目录 | platform/linux/mounts.rs:39 `is_listed` | 有 (`Mount::isListed`) | **自有(扩)**: 用户要求 "全部真实存储挂载" → `Mount::isStorage` (Mounts.cpp): 也列 /data/*、/srv/p8、/boot、/home、mergerfs; 排除 /proc /sys /dev /run(除 /run/media)、tmpfs/overlay/nsfs 等、AppImage/portal FUSE、隐藏目录; Arke 规则保留 (`listedDrives`) 并在测试里对照 |
| P3 | 同一挂载点挂两次取最后的 | shell.rs:141 | 有 | **有** |
| P4 | 同一文件系统的重复/绑定挂载只列一次 | disks.rs:82 (全局搜索里的同规则) | 缺 | **自有(扩)**: `storageDrives` 按 major:minor+root 去重, 绑定子目录只在 Arke 规则本来就列时保留 (/home/hx/Storage 留, /var/cache/pacman 去); btrfs 子卷算完整挂载 |
| P5 | 驱动器名: 卷标 (/dev/disk/by-label), 否则挂载点名, 否则 "本地磁盘"; 网络的用来源 | shell.rs:146-160 | 有 | **有** (アニメ専門、お大事に、OS、games 由 by-label 得) |
| P6 | 右侧可用空间小字 + 名字下 2px 使用条, >90% 用危险色 | tree.rs:1303/2070, ui theme.rs:2000 | 有 (DriveRow) | **有** (合入 PlaceRow) |
| P7 | 弹出 (可弹出的: removable/USB/光驱): 卸载所有分区→锁加密卷→弹出或断电; 成功 "现在可以安全地移除 X 了"/光盘 "已弹出 X"; 忙时列出占用程序 | udisks.rs:235/371/491, actions.rs:22, eject.* | 缺 | **已补** (`diskClass` + `UdModel::plan` + Disks 异步 + /proc 占用进程) |
| P8 | 热插拔: mountinfo POLLPRI 立即刷新 | mount_watch.rs:5-62 | 有 | **有** (迁入 SidebarModel), 另加 UDisks InterfacesAdded/Removed/PropertiesChanged |
| P9 | 驱动器图标种类 (U 盘/光盘/外接) | drive_looks.rs, platform/drive_look.rs | 统一硬盘 | **有**: Arke Linux `drive_look` 返回 Fixed (shell.rs:2069), 统一硬盘图标一致 |
| P10 | 驱动器可展开为文件夹树, 后台列子文件夹, 本地盘预查有无子文件夹 (无则无箭头) | tree.rs:619/1438 | 缺 (下方独立 "文件夹" TreeList, PlacesPane.qml:109-120) | **已补** (`list`/`listFolder` QtConcurrent; 删掉独立树) |
| P11 | 树跟随当前文件夹 ("展开到当前文件夹", 默认关) | tree.rs:580/1848, settings.rs:1551 | 之前的树总是 reveal | **已补** (`followCurrent`, 只开不关) |
| P12 | 树按文件列表的规则排序与隐藏 (点开头/显示隐藏文件) | tree.rs:128/2302/2338 | QFileSystemModel | **已补** (`naturalCompare`, 跟 `Picker.showHidden`) |
| P13 | 树里的文件夹变动即时跟随 | tree.rs:1715 | — | **已补** (QFileSystemWatcher 监视已列的文件夹) |
| P14 | 从侧边栏隐藏某个地点, "显示隐藏的项目" 恢复 | menu.rs:831, sections.rs:167 | 缺 | **已补**; Dolphin 列出的设备同时写它的 `<separator>` IsHidden |
| P15 | 当前文件夹标记: 收藏优先, 否则树里那行 | tree.rs:580 (#1486) | 路径相等的行都高亮 | **已补** (`marked` 只一行) |
| P16 | 格式化… / 磁盘清理 | menu.rs:863-874 | — | **Linux**: Arke Linux `format_drive`/`disk_cleanup` 返回 Unsupported (shell.rs:2055-2066), 不做 |
| P17 | 未挂载但可挂载的分区列出, 点击挂载后打开 | — (Dolphin 行为) | 缺 | **自有**: UDisks2 `unmounted()` (不含 HintIgnore/swap/分区表), 名: HintName→卷标→"N GB 卷"; 菜单 "挂载"、"从侧边栏隐藏"; UDisks 挂在 /run/media 的可 "卸载" |
| P18 | 手机 (MTP) / WSL / 云盘 作为此电脑的地点 | tree.rs:1487 `in_this_pc` | — | **不做**: WSL/云盘 Windows 专有; MTP 需 Arke remote 虚拟文件系统 (见 gvfs_devices 行) |

### N 网络 (tree.rs:1257, net_dialog.rs, smb.rs)

| # | Arke | 出处 | 之前 | 本 PR |
|---|---|---|---|---|
| N1 | 网络标题旁 "+" → 添加网络位置对话框 | tree.rs:1580, sidebar.add_location | 缺 (网络只能折叠, 用户: "网络又点不了") | **已补** AddNetworkDialog.qml |
| N2 | 连接类型: 共享文件夹 (仅能挂 SMB 时)、SFTP、WebDAV、FTP | net_dialog.rs:86-101 | 缺 | **已补**; SMB 照 Arke Linux 用 `gio mount` (smb.rs:120); SFTP/WebDAV/FTP 在 Arke 是自带客户端 (remote crate), Linux 上 HX-Erabu 没有, **用 gvfs `gio mount` 实现** (NetMounts.cpp), 浏览 gvfsd-fuse 目录 |
| N3 | 表单: SMB 文件夹 `\\server\share`; 其他: 服务器 (可填完整网址, 优先于端口/文件夹)、端口、服务器上的文件夹 (可选)、用户名 (SFTP 必填)、密码 | net_dialog.rs:383/411/1164/1258 | 缺 | **已补** `netTarget` (core, 测试覆盖) |
| N4 | 错误文案: 请输入共享文件夹… / 请输入服务器名称或地址 / 请输入用户名 / 请检查服务器名称和端口; 连接失败显示原因可重试; 正在连接… | net.* | 缺 | **已补**; 失败原因按 smb.rs:161 `reason` 截 gio 的输出 |
| N5 | 密码只在输入框和一次调用里, 不存不记; 经 gio 标准输入不进命令行; SMB 应答顺序 用户/域/密码 | net_dialog.rs:16-20, smb.rs:108/133 | 缺 | **已补** (`gioAnswers`; SFTP/DAV/FTP 用户放 URL, 只答密码) |
| N6 | gvfs 挂的 SMB 共享列在网络下, 名 "server 上的 share", MountTracker 任何信号即重列 | shell.rs:170, gvfs_devices.rs:323 | 有 | **有** (迁入 SidebarModel, 测试迁入 tst_sidebar) |
| N7 | 网络盘不读空间 (会卡), 异步另读 | shell.rs:158, net_space.rs | 不读 | **有** (不读); net_space 异步读 **不做** (Windows 映射盘用; 后续可加) |
| N8 | 保存的位置列在网络下, 点开才连接; 连接中显示忙 | place_names.rs:143, tree.rs:1255 | 缺 | **已补** (xbel 远程书签 = Dolphin "添加网络文件夹" 的格式, Dolphin 同步) |
| N9 | 需要登录时弹登录对话框 (登录共享文件夹/登录服务器) | net_dialog.rs:9/13 | 缺 | **已补** (`signInRequested` → 对话框 login 模式) |
| N10 | 保存的位置菜单: 重命名、从列表中移除; 已挂的共享: 断开 | menu.rs:877-905, actions.rs:132/153 | 缺 | **已补** (`forget` 删 xbel 书签; `disconnect` = `gio mount -u`) |
| N11 | 网络位置默认名 "share（server）"/"folder（host:port）" | place_names.rs:110/154 | 部分 | **已补** `netLabel` |
| N12 | 映射盘 (盘符)、Windows 网络位置、"改用 Windows 对话框"、记住凭据到凭据管理器 | net_dialog.rs:929-1160 | — | **Linux**: 无盘符/凭据管理器 (Arke Linux `add_network_location` 空实现 shell.rs:507), 不做 |
| N13 | SFTP 主机密钥首次确认/变更警告、明文 http/FTP 许可、旧 ssh-rsa 许可、重定向许可、"改回只用加密连接" | net_dialog.rs:140-190/1335-1420 | — | **不做**: 这些是 Arke 自带客户端的流程; gvfs 自己处理主机密钥 (非交互时拒绝未知密钥并报原因, 原因会显示在对话框) |
| N14 | SFTP 用密钥文件登录 (浏览…) | net_dialog.rs:1186/1217 | — | **不做**: `gio mount` 不收密钥文件参数; gvfs 用 ~/.ssh 与 ssh-agent (对话框提示 "密码（留空则使用 SSH 代理）") |
| N15 | 加入/从整台电脑搜索排除 | menu.rs:877 | — | **不做**: 全局搜索不在 HX-Erabu |
| N16 | 网络分区本身 "点进去" | — | 缺 | **说明**: Arke 的网络标题只折叠; Dolphin 的 `remote:/` 是 KIO 虚拟目录, HX-Erabu/Arke 都不浏览 (Arke 把 `network:///` 交给别的文件管理器, shell.rs:234)。本 PR 让网络区有内容可点: 挂载的网络盘、gvfs 共享、保存的位置 (点即连接并打开) + "+" 添加 |

### M 右键菜单 (menu.rs:730 `folder_menu`)

| # | 行 | 出处 | 之前 | 本 PR |
|---|---|---|---|---|
| M1 | 在新标签页中打开 / 在新窗口中打开 / 在拆分窗格中打开 | menu.rs:755-771 | 缺 | **已补 (待接)**: 行在 `canOpenTabs/Windows/Split` 为真时出现, 发 `openInNewTab/NewWindow/Split` 信号; 标签页/拆分由 s9 提供后在 Main 设属性并接信号 |
| M2 | 添加到收藏夹 / 从收藏夹中移除 (同一位置) | menu.rs:774 | 缺 | **已补** |
| M3 | 移到下面的列表 / 移到磁贴 | menu.rs:782 | 缺 | **已补** |
| M4 | 移到分组 › | menu.rs:600 | 缺 | **已补** (HX-UI Menu 子菜单) |
| M5 | 收藏: 重命名、更改图标…、还原默认图标 | menu.rs:577 | 缺 | **已补** |
| M6 | 网络地点: 重命名 (Arke 自己的名) | menu.rs:817, place_rename.rs:34 | 缺 | **已补** (书签写 title, 其余存 `placeNames`) |
| M7 | 从侧边栏隐藏 | menu.rs:827 | 缺 | **已补** |
| M8 | 断开网络驱动器 / 弹出 | menu.rs:840-857 | 缺 | **已补** (+ 自有: UDisks 挂载的非可弹出盘 "卸载") |
| M9 | 从列表中移除 | menu.rs:883-904 | 缺 | **已补** |
| M10 | 在终端中打开 | menu.rs:912 | 缺 | **已补** (FileActions.openTerminal) |
| M11 | 在文件管理器中打开 (别的文件管理器) | menu.rs:918, explorer/menu.rs:152, shell.rs:238 | 缺 | **已补** (`MimeApps.appsFor("inode/directory")` 跳过 hx-erabu) |
| M12 | 粘贴 (剪贴板有文件时, 驱动器/文件夹都行) | menu.rs:925-934 | 缺 | **已补** (`canPaste` ← FileActions.clipboardHasFiles) |
| M13 | 复制 (文件夹本身; 整盘/共享不给) | menu.rs:937 | 缺 | **已补** |
| M14 | 复制路径 | menu.rs:940 | 缺 | **已补** |
| M15 | 属性 | menu.rs:945 | 缺 | **已补** (FileActions.run("properties")) |
| M16 | 更多选项 (系统菜单) | menu.rs:950-962 | — | **不做**: Windows shell 菜单; Linux 上是文件列表菜单, 属 s13 菜单区域, 后续可接 |
| M17 | 树文件夹: 剪切/复制/重命名 (行内)/删除 (Shift 永久) | menu.rs:965-978, place_rename.rs:59/134 | 缺 | **已补** (删除走 FileActions.trash; 行内改名 → FileActions.rename) |
| M18 | 菜单行图标、分组分隔线、勾选项、删除类红色 | menu.rs:121/367/458/472 | — | **已补** (HX-UI Menu 的 icon/separator/checkable/danger) |
| M19 | 菜单访问键 (下划线字母) | menu.rs:244/343 | — | **不做**: HX-UI Menu 用 `_` 记号, 中文菜单无字母; 后续统一由 s13 处理 |
| M20 | 菜单行的开关/顺序在设置›右键菜单里可调 | menu.rs:82 `place_entry` | — | **不做**: 属设置 (s16)/菜单 (s13) |

### R 行绘制与改名 (tree.rs, place_rename.rs)

| # | Arke | 出处 | 之前 | 本 PR |
|---|---|---|---|---|
| R1 | 行: 缩进 14/级、箭头 (无子项时留空位对齐)、图标、名 | tree.rs:41/619/1143 | SidebarItem 无箭头 | **已补** PlaceRow.qml |
| R2 | 名字被截断时 Tooltip 全名 | tree.rs:504/1596 | SidebarItem 有 | **有** |
| R3 | 列表中的 "正在加载…" 占位 | tree.rs:1609 | — | **已补** |
| R4 | 箭头转动、子项淡入的提示动画 | tree.rs:162/212 | — | **部分**: 箭头转动有; 子项淡入 **不做** (纯动画) |
| R5 | 文件夹图标用主题 (文件夹自定义图标 desktop.ini) | tree.rs:68/520 | 主题文件夹图标 (Picker.folderIcon) | **有** (Linux 无 desktop.ini, 用主题) |
| R6 | 原地改名 (Enter 提交, Esc 取消, F2 起的回到侧栏) | place_rename.rs:77-171, favorites.rs:934 | 缺 | **已补** (HX-UI InlineRename 叠在行上) |

### D 拖放 (pindrop.rs, pin_drag.rs, explorer/drop_policy.rs)

| # | Arke | 出处 | 之前 | 本 PR |
|---|---|---|---|---|
| D1 | 文件拖到磁贴/收藏行/驱动器/文件夹行 = 放进那个文件夹 (同盘移动, 跨盘复制; Ctrl 复制 Shift 移动) | pindrop.rs:9-12, drop_policy.rs | 缺 | **已补**: `SidebarModel.dropTarget(key)` 给出目标 (folder+路径 / trash / add), 按键判断交给 #60 的 DropPolicy (`FileActions.dropDecision`, drop_policy.rs decide: 同盘移动跨盘复制、Ctrl 复制、Shift 移动、Ctrl+Shift 链接、Alt/右键问), `fileUi.dropInto` 执行 (与文件列表同一路径); 组件单独加载时 (无 dropPolicy) 退回模型自带的 `dropAction`; 放入目标行高亮 (tst_sidebar `dropTargetsForThePolicy`) |
| D2 | 文件夹拖到收藏夹标题/分组 = 加入收藏 | pindrop.rs:10-12, favorites.rs:791 | 缺 | **已补** |
| D3 | 收藏行拖动重排/进分组/到磁贴, 拖出侧栏 = 移除+撤销 | pin_drag.rs:333-518 | 缺 | **已补** (DragHandler 命中检测) |
| D4 | 插入标记 (行上/下边缘的细线)、拖动中的磁贴副本跟随指针 | pindrop.rs:466, pin_drag.rs:30-69 | — | **不做**: 纯视觉; 行为已有 |
| D5 | 标签页拖到收藏 = 固定其文件夹 | pindrop.rs:449 | — | **不做**: 标签页属 s9 |
| D6 | 拖动停在树行上自动展开 (spring) | tree.rs:1637 | — | **已补**: 拖动停在可展开的行上 800 ms (drop_policy.rs:244 SPRING_DELAY) 展开 (`springExpand`); 没放下就离开侧栏, 展开的按倒序收回 (spring.rs:292 `settle`, `springSettle`)。差别: Arke 在拖动结束时才判定, 这里以离开侧栏行 300 ms 判定 (QML 拿不到全局拖动结束) |

### K 键盘 (sidebar_keys.rs:87-105)

| # | 键 | 之前 | 本 PR |
|---|---|---|---|
| K1 | ↑ ↓ Home End 移动光标 (跳过提示行), 行有焦点环 | 缺 | **已补** |
| K2 | → 展开/进入, ← 折叠/回父行; 磁贴行 ← → 在磁贴间走 | 缺 | **已补** |
| K3 | Enter 打开 (焦点回文件列表), Space 展开/折叠 | 缺 | **已补** (`left()` → Main 把焦点给视图) |
| K4 | Shift+F10 / 菜单键 开菜单 | 缺 | **已补** |
| K5 | F2 改名, Delete 移除收藏, Esc 回列表 | 缺 | **已补** |
| K6 | Shift+Alt+↑↓ 移动区/收藏/分组/磁贴 | 缺 | **已补** `moveByKey` |
| K7 | Shift+↑↓、Ctrl+A (暂存架多选) | — | **不做**: 暂存架 |
| K8 | F6 / Shift+F6 在列表、侧栏、路径栏、按钮行、搜索框间轮转; 收起成图标列时侧栏不接键盘 | sidebar_keys.rs:569 `step_region`, :354 `sidebar_takes_keys` | #59 的 `RegionFocus.qml` + `PaneBarState::nextRegion` ("F6 → sidebar" 只 `forceActiveFocus` 整个 pane) | **已补**: `RegionFocus.focus("sidebar")` 调 `places.focusSidebar()` (光标落在标记行), 侧栏里 Esc/Enter 的 `leaveRequested()` 回文件列表; `sidebarShown: !Sidebar.railed`, 图标列时 F6 跳过侧栏 (tst_toolbar F6 轮转沿用) |
| K9 | 屏幕阅读器: 行的角色/展开状态 | sidebar_keys.rs:19 | — | **部分**: ListView Accessible.Tree, 行 ListItem |

### E 边缘与收起 (sidebar_edge.rs, rail.rs)

| # | Arke | 之前 | 本 PR |
|---|---|---|---|
| E1 | 拖右边改宽, 记住; 双击复位默认宽 | 固定 240 (Main.qml) | **已补** (`width` 160-480, sidebar.json) |
| E2 | 拖得比最小还窄收成图标列, 从图标列拖出再展开 (#772) | 缺 | **已补** |
| E3 | Ctrl+B 收起/展开; 图标列: 主页、磁贴、收藏、回收站、驱动器、网络地点, 悬停名, 右键菜单 | 缺 | **已补** SidebarRail.qml |
| E6 | Ctrl+B 与标题行侧栏按钮是同一个开关: 收成图标列/展开 (从不整个隐藏侧栏); 收起时键盘在侧栏里就交给文件夹 | commands.rs:297-301 `toggle_sidebar` → rail.rs:242 `toggle_sidebar` (→ :311 `collapse_sidebar`, :322-336 `had_keys` → `focus_active`); 按钮 rail.rs:438-441 同调 `toggle_sidebar` | #59: 按钮与 Ctrl+B 切 `win.sidebarShown` 把 PlacesPane 整个隐藏 (Main.qml Shortcut), 与本 PR 的 SidebarPane Ctrl+B (收成图标列) 冲突 (同键两个 Shortcut 互相抵消) | **已补 (统一)**: 唯一状态 `SidebarModel.railed` (存 sidebar.json); Ctrl+B 只留 SidebarPane 一个 Shortcut; `TitleRow.sidebarShown: !Sidebar.railed`, `onSidebarToggled` → `places.toggleRail()` (与 Ctrl+B 同一函数, 先看键盘在不在侧栏再切); 删掉 `win.sidebarShown` 和 PlacesPane 的引用; 收起时 `leaveRequested()` (tst_sidebar `ctrlBCollapsesAndHandsTheKeys`) |
| E4 | 图标列悬停时展开成浮层 (peek, 设置可关) | 缺 | **已补**: 图标列悬停 250 ms 展开为覆盖内容的完整侧栏, 指针离开 200 ms 后收回 (rail.rs:455/480/508, PEEK_OPEN/PEEK_CLOSE); 开关在图标列右键菜单 (rail.rs:817 `peek_menu`, 文案 workspace.yml sidebar.peek_on/off), 默认关 (settings.rs:1549), 存 sidebar.json `peek`。"只在左边缘" (sidebar_peek_edge) 属设置 s16, 不做 |
| E5 | 驱动器在图标列显示盘符/网络名前两字 (place_names.rs:171 `short_name`) | 缺 | **不做**: Linux 无盘符, 用图标+悬停名 |

### X Dolphin 同步 (用户自有特性, BRIEF 例外)

| # | 内容 | 实现 |
|---|---|---|
| X1 | 读 `~/.local/share/user-places.xbel`: 本地文件夹书签 = 收藏 (尊重 IsHidden、顺序、OnlyInApp、自定义标题与图标); 家目录归此电脑; `trash:/` 对应回收站, `remote:/`、`recentlyused:/` 不列 (HX-Erabu 不浏览 KIO 虚拟目录) | `UserPlaces` + `favoriteEntries` |
| X2 | 侧栏的增删改名改图标排序隐藏写回 xbel (QSaveFile 原子写, 只改相关元素, 其余原样) ; Dolphin 监视该文件, 立即同步 | `pin/unpin/rename/setFavoriteIcon/moveByKey/moveListRow/hidePlace/addNetworkPlace/forget` |
| X3 | Dolphin 侧改了 xbel → 侧栏即时刷新 (监视文件与目录, 因 KDE 用 rename 保存) | `m_watch` |
| X4 | Dolphin 设备 `<separator>` 的 IsHidden: 隐藏的设备这里也隐藏, 这里隐藏也写回 | `hiddenUdi`、`hidePlace` |
| X5 | 没有 xbel (非 KDE): 回到 Arke 的规则 (已知文件夹 + GTK 书签), 第一次修改时以当前显示生成 xbel | `ensurePlacesFile` |
| X6 | KDE 系统项 (Desktop 等) 的英文默认名按 Arke 中文名显示; 改回默认时写回 KDE 原名 | `favoriteLabel`、`rename` |
| X7 | 全部存储挂载 + 未挂载分区 (UDisks2) + 点击挂载 + 热插拔 | P2/P4/P17 |

## 计数

(脚本按每行最后一格的状态数, 2027-01-01 重数)

- 行数: L7 S10 F15 T6 G8 B5 P18 N16 M20 R6 D6 K9 E6 = 132 行 Arke 对照 + X7 Dolphin 同步 (自有) = 139
- 有 (之前已一致): 19 — L5 S1-S4 F2 F14 T1 T2 P1 P3 P5 P6 P8 P9 N6 N7 R2 R5
- 已补: 90 (含 rebase 到 #59/#65 后补上的 K8 F6 轮转、E6 Ctrl+B/侧栏按钮统一、F15 属性窗口收藏按钮; "已补 (Linux)/(待接)" 与本轮补上的 T5 添加槽、G7 拖动分组标题、D6 拖动悬停展开、E4 图标列悬停展开)
- 自有扩展 (挂载盘/未挂载分区, BRIEF 例外, 对应 Arke 行的 Linux 做法): 3 — P2 P4 P17
- 部分: 3 — G8 (整组外框未画) R4 (子项淡入动画) K9 (无障碍展开状态)
- Linux (Arke 在 Linux 上本身 Unsupported/空实现): 2 — P16 N12
- 不做: 15 — 属其他区域或无此功能 (L6 B3 D5 K7 M16 M20 → s9/s13/s16); Windows 专有或需 Arke 自带远程客户端 (P18 N13 N14 N15); 纯视觉 (L4 D4); KDE 位置文件只收文件夹 (F12); 中文菜单无访问键 (M19); Linux 无盘符 (E5)
- X 自有: 7
