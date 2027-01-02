# Arke 对照表 — 主页 / 设置 / 命令面板 / 按键 (s16, Refs #48)

Arke rev df73254。每行 = Arke 一个可见元素/交互/快捷键/状态。设置表由 `scripts/arke/gen_parity_home_settings.py` 从 `scripts/arke/registry.json` 生成 (registry.rs 行号、中文、状态), HX-Erabu 侧文件:行号在生成时查找。主题 (Look) 见 #62。

#69 之后的设置行状态 (哪些接上、哪些因没有代码读而隐藏) 见 [ui-settings.md](ui-settings.md) 第 3 节。

状态: **已补** = 本 PR 做了; **其它区域** = 设置行与存储在本 PR, 读它的行为由该区域 PR 接 (行上注明); **不做** = 附原因 (Linux 上 Arke 也没有, 或 Windows 专属)。

## 1. 设置行 (crates/app/src/workspace/settings_panel/registry.rs)

| # | 行 key | 页 › 组 | Arke | 标题 | HX-Erabu | 本 PR |
|---|---|---|---|---|---|---|
| 1 | `portable-general` | General › GeneralNote | registry.rs:549, settings_panel/general.rs:48 | 便携模式：所有文件都放在 arke.exe 旁的 data 文件夹，所以会写入 … | 不做 | HX-Erabu 没有便携模式 (Arke 只在 arke.exe 旁有 data 时显示) |
| 2 | `language` | General › GeneralTop | registry.rs:556, settings_panel/general.rs:31 | 语言 | 不做 | HX-Erabu 只有中文界面, 没有 Arke 的多语言 (arke_lang) |
| 3 | `autostart` | General › Startup | registry.rs:571, settings_panel/startup.rs:38 | 开机时启动 | 不做 | Linux: hx-erabu.service (systemd 用户服务) 随会话常驻, 不另设开机启动 |
| 4 | `tray-icon` | General › Startup | registry.rs:579, settings_panel/startup.rs:49 | 在通知区域显示图标 | 不做 | Linux: HX-Erabu 常驻时零 CPU, 不放托盘图标 (AGENTS.md idle 规则) |
| 5 | `keep-running` | General › Startup | registry.rs:587, settings_panel/startup.rs:61 | 关闭窗口后继续在后台运行 | 不做 | Linux: 门户服务本来就常驻 (hx-erabu.service) |
| 6 | `backup` | General › Data | registry.rs:596, settings_panel/general.rs:58 | 备份设置 | 已补 | src/core/SettingsRegistryData.cpp:78; 控件 qml/Main.qml:677 |
| 7 | `reset-all` | General › Data | registry.rs:603, settings_panel/reset.rs:248 | 全部重置为默认值 | 已补 | src/core/SettingsRegistryData.cpp:79; 控件 qml/Main.qml:676 |
| 8 | `theme` | Appearance › Colors | registry.rs:611, settings_panel/appearance.rs:55 | 主题 | 已补 | src/core/SettingsRegistryData.cpp:80; 控件 qml/components/settings/SettingRowItem.qml |
| 9 | `dark-style` | Appearance › Colors | registry.rs:620, settings_panel/appearance.rs:77 | 深色样式 | 已补 | src/core/SettingsRegistryData.cpp:81; 控件 qml/components/settings/SettingRowItem.qml:100 |
| 10 | `accent` | Appearance › Colors | registry.rs:632, settings_panel/appearance.rs:201 | 强调色 | 已补 | src/core/SettingsRegistryData.cpp:82; 控件 qml/components/settings/SettingRowItem.qml |
| 11 | `material` | Appearance › Colors | registry.rs:644, settings_panel/appearance.rs:136 | 背景材质 | 不做 | Mica/Acrylic 是 Windows 11 的材质; Arke 在 Linux 也不显示 (material_shown = mica_available) |
| 12 | `tint` | Appearance › Colors | registry.rs:656, settings_panel/appearance.rs:153 | 背景色调 | 已补 | src/core/SettingsRegistryData.cpp:84; 控件 qml/components/settings/SettingRowItem.qml:100 |
| 13 | `background` | Appearance › Colors | registry.rs:665, settings_panel/appearance.rs:211 | 背景图片 | 已补 | src/core/SettingsRegistryData.cpp:77; 控件 qml/components/settings/SettingRowItem.qml |
| 14 | `file-icons` | Appearance › Colors | registry.rs:691, settings_panel/appearance.rs:104 | 文件图标 | 不做 | HX-Erabu 只用系统图标主题 (IconTheme.cpp); Arke 自绘的图标集没有迁移 |
| 15 | `font` | Appearance › Type | registry.rs:702, settings_panel/appearance.rs:225 | 字体 | 已补 | src/core/SettingsRegistryData.cpp:87; 控件 qml/components/settings/SettingRowItem.qml:108 |
| 16 | `font-weight` | Appearance › Type | registry.rs:713, settings_panel/appearance.rs:253 | 字体粗细 | 已补 | src/core/SettingsRegistryData.cpp:88; 控件 qml/components/settings/SettingRowItem.qml:100 |
| 17 | `text-size` | Appearance › Type | registry.rs:725, settings_panel/appearance.rs:274 | 文字大小 | 已补 | src/core/SettingsRegistryData.cpp:89; 控件 qml/components/settings/SettingRowItem.qml:100 |
| 18 | `ui-scale` | Appearance › Type | registry.rs:740, settings_panel/appearance.rs:294 | 界面缩放 | 已补 | src/core/SettingsRegistryData.cpp:90; 控件 qml/components/settings/SettingRowItem.qml:100 |
| 19 | `density` | Appearance › Type | registry.rs:748, settings_panel/appearance.rs:318 | 列表密度 | 已补 | src/core/SettingsRegistryData.cpp:91; 控件 qml/components/settings/SettingRowItem.qml:100 |
| 20 | `layout` | Appearance › Type | registry.rs:761, settings_panel/arrangement.rs:25 | 布局 | 不做 | 布局编辑器 (layout.rs) 归窗口/工具栏区域 |
| 21 | `show-hidden` | Browsing › Shown | registry.rs:776 | 显示隐藏的项目 | 已补 | src/core/SettingsRegistryData.cpp:93; 控件 qml/components/settings/SettingRowItem.qml:96 |
| 22 | `hide-dotfiles` | Browsing › Shown | registry.rs:783 | 将以点开头的项目视为隐藏 | 其它区域 | 行与设置 `hide_dotfiles` 在 src/core/SettingsRegistryData.cpp:94; 行为归 **listview** 区域 |
| 23 | `show-protected` | Browsing › Shown | registry.rs:791 | 显示受保护的系统文件 | 不做 | “受保护的系统文件” 是 Windows 属性, Linux 没有 |
| 24 | `show-extensions` | Browsing › Shown | registry.rs:800 | 显示文件扩展名 | 其它区域 | 行与设置 `show_extensions` 在 src/core/SettingsRegistryData.cpp:96; 行为归 **listview** 区域 |
| 25 | `show-thumbnails` | Browsing › Shown | registry.rs:807, settings_panel/files.rs:114 | 显示缩略图 | 其它区域 | 行与设置 `show_thumbnails` 在 src/core/SettingsRegistryData.cpp:97; 行为归 **listview** 区域 |
| 26 | `network-thumbnails` | Browsing › Shown | registry.rs:815 | 网络位置也显示缩略图 | 其它区域 | 行与设置 `network_thumbnails` 在 src/core/SettingsRegistryData.cpp:98; 行为归 **listview** 区域 |
| 27 | `status-marks` | Browsing › Shown | registry.rs:824 | 显示状态标记 | 其它区域 | 行与设置 `status_marks` 在 src/core/SettingsRegistryData.cpp:99; 行为归 **listview** 区域 |
| 28 | `tags` | Browsing › Shown | registry.rs:840 | 标签 | 不做 | Arke 的标签 (tags.rs) 没有迁移到 HX-Erabu |
| 29 | `folder-sizes` | Browsing › Shown | registry.rs:843 | 计算文件夹大小 | 其它区域 | 行与设置 `folder_sizes` 在 src/core/SettingsRegistryData.cpp:101; 行为归 **listview** 区域 |
| 30 | `single-click` | Browsing › Clicking | registry.rs:850 | 单击即可打开 | 其它区域 | 行与设置 `single_click` 在 src/core/SettingsRegistryData.cpp:102; 行为归 **listview** 区域 |
| 31 | `point-to-select` | Browsing › Clicking | registry.rs:857, settings_panel/files.rs:155 | 鼠标停在项目上时选择 | 其它区域 | 行与设置 `point_to_select` 在 src/core/SettingsRegistryData.cpp:103; 行为归 **listview** 区域 |
| 32 | `archives-as-folders` | Browsing › Clicking | registry.rs:866 | 把压缩文件作为文件夹打开 | 其它区域 | 行与设置 `archives_as_folders` 在 src/core/SettingsRegistryData.cpp:104; 行为归 **archive** 区域 |
| 33 | `show-checkboxes` | Browsing › Clicking | registry.rs:881 | 显示复选框 | 其它区域 | 行与设置 `show_checkboxes` 在 src/core/SettingsRegistryData.cpp:105; 行为归 **listview** 区域 |
| 34 | `status-chip` | Browsing › Clicking | registry.rs:888 | 在列表下方显示状态栏 | 其它区域 | 行与设置 `status_chip` 在 src/core/SettingsRegistryData.cpp:106; 行为归 **listview** 区域 |
| 35 | `double-click-up` | Browsing › Clicking | registry.rs:895 | 双击空白处返回上一级 | 其它区域 | 行与设置 `double_click_up` 在 src/core/SettingsRegistryData.cpp:107; 行为归 **listview** 区域 |
| 36 | `nav-scope` | Browsing › Clicking | registry.rs:902, settings_panel/files.rs:209 | 上一页／下一页 | 其它区域 | 行与设置 `nav_scope` 在 src/core/SettingsRegistryData.cpp:108; 行为归 **window** 区域 |
| 37 | `swipe-nav` | Browsing › Clicking | registry.rs:913 | 滑动切换上一页／下一页 | 其它区域 | 行与设置 `swipe_nav` 在 src/core/SettingsRegistryData.cpp:109; 行为归 **window** 区域 |
| 38 | `preview` | Browsing › Clicking | registry.rs:922 | 预览窗格 | 已补 | 行与设置 `preview_pane` 在 src/core/SettingsRegistryData.cpp:110; 行为 qml/Main.qml:242 (与 PanesController.previewOn 互相跟随) |
| 39 | `default-view` | Browsing › ViewSort | registry.rs:929, settings_panel/sorting.rs:92 | 默认视图 | 其它区域 | 行与设置 `default_view` 在 src/core/SettingsRegistryData.cpp:111; 行为归 **listview** 区域 |
| 40 | `sort-by` | Browsing › ViewSort | registry.rs:972, settings_panel/sorting.rs:196 | 排序方式 | 其它区域 | 行与设置 `sort_by` 在 src/core/SettingsRegistryData.cpp:112; 行为归 **listview** 区域 |
| 41 | `sort-direction` | Browsing › ViewSort | registry.rs:982, settings_panel/sorting.rs:225 | 排序方向 | 其它区域 | 行与设置 `sort_descending` 在 src/core/SettingsRegistryData.cpp:113; 行为归 **listview** 区域 |
| 42 | `folders` | Browsing › ViewSort | registry.rs:993, settings_panel/sorting.rs:250 | 文件夹 | 其它区域 | 行与设置 `folders` 在 src/core/SettingsRegistryData.cpp:114; 行为归 **listview** 区域 |
| 43 | `folder-views` | Browsing › ViewSort | registry.rs:1004, settings_panel/sorting.rs:265 | 记住每个文件夹的视图 | 其它区域 | 行与设置 `remember_folder_views` 在 src/core/SettingsRegistryData.cpp:115; 行为归 **listview** 区域 |
| 44 | `columns` | Browsing › Details | registry.rs:1011, settings_panel/sorting.rs:299 | 显示的列 | 其它区域 | 行与设置 `-` 在 src/core/SettingsRegistryData.cpp:111; 行为归 **listview** 区域 |
| 45 | `dates` | Browsing › Details | registry.rs:1053, settings_panel/sorting.rs:319 | 日期格式 | 其它区域 | 行与设置 `full_dates` 在 src/core/SettingsRegistryData.cpp:117; 行为归 **listview** 区域 |
| 46 | `size-units` | Browsing › Details | registry.rs:1063, settings_panel/sorting.rs:342 | 文件大小单位 | 其它区域 | 行与设置 `decimal_sizes` 在 src/core/SettingsRegistryData.cpp:118; 行为归 **listview** 区域 |
| 47 | `kb-sizes` | Browsing › Details | registry.rs:1074, settings_panel/sorting.rs:357 | 大小一律以 KB 显示 | 其它区域 | 行与设置 `kb_sizes` 在 src/core/SettingsRegistryData.cpp:119; 行为归 **listview** 区域 |
| 48 | `group-rows` | Browsing › Details | registry.rs:1082, settings_panel/sorting.rs:410 | 分组显示 | 其它区域 | 行与设置 `-` 在 src/core/SettingsRegistryData.cpp:120; 行为归 **listview** 区域 |
| 49 | `details-tree` | Browsing › Details | registry.rs:1118, settings_panel/sorting.rs:432 | 在列表中展开文件夹 | 其它区域 | 行与设置 `details_tree` 在 src/core/SettingsRegistryData.cpp:121; 行为归 **listview** 区域 |
| 50 | `tabs` | TabsWindows › Tabs | registry.rs:1127, settings_panel/tabs_sidebar.rs:31 | 标签页位置 | 其它区域 | 行与设置 `tab_layout` 在 src/core/SettingsRegistryData.cpp:122; 行为归 **window** 区域 |
| 51 | `double-click-closes-tab` | TabsWindows › Tabs | registry.rs:1139, settings_panel/tabs_sidebar.rs:48 | 双击标签页即可关闭 | 其它区域 | 行与设置 `double_click_closes_tab` 在 src/core/SettingsRegistryData.cpp:123; 行为归 **window** 区域 |
| 52 | `one-tab-per-folder` | TabsWindows › Tabs | registry.rs:1148, settings_panel/tabs_sidebar.rs:61 | 每个文件夹只开一个标签页 | 其它区域 | 行与设置 `one_tab_per_folder` 在 src/core/SettingsRegistryData.cpp:124; 行为归 **window** 区域 |
| 53 | `new-tab` | TabsWindows › Tabs | registry.rs:1155, settings_panel/tabs_sidebar.rs:94 | 打开新标签页时 | 已补 | 行与设置 `new_tab` 在 src/core/SettingsRegistryData.cpp:125; 行为 qml/Main.qml:690 (Ctrl+T / go_to_folder, palette_overlay.rs:57-77) (在 **window** 区域的控制器上) |
| 54 | `new-tab-folder` | TabsWindows › Tabs | registry.rs:1166, settings_panel/tabs_sidebar.rs:115 | 要打开的文件夹 | 已补 | 行与设置 `new_tab_folder` 在 src/core/SettingsRegistryData.cpp:126; 行为 qml/Main.qml:690 (在 **window** 区域的控制器上) |
| 55 | `last-tab` | TabsWindows › Tabs | registry.rs:1175, settings_panel/tabs_sidebar.rs:135 | 关闭最后一个标签页时 | 其它区域 | 行与设置 `last_tab` 在 src/core/SettingsRegistryData.cpp:127; 行为归 **window** 区域 |
| 56 | `start` | TabsWindows › Windows | registry.rs:1185, settings_panel/startup.rs:107 | 新窗口打开位置 | 其它区域 | 行与设置 `start_location` 在 src/core/SettingsRegistryData.cpp:128; 行为归 **window** 区域 |
| 57 | `start-folder` | TabsWindows › Windows | registry.rs:1196, settings_panel/startup.rs:170 | 要打开的文件夹 | 其它区域 | 行与设置 `start_folder` 在 src/core/SettingsRegistryData.cpp:129; 行为归 **window** 区域 |
| 58 | `single-window` | TabsWindows › Windows | registry.rs:1204, settings_panel/startup.rs:179 | 单一窗口 | 其它区域 | 行与设置 `single_window` 在 src/core/SettingsRegistryData.cpp:130; 行为归 **window** 区域 |
| 59 | `sidebar-peek` | SidebarHome › Sidebar | registry.rs:1212, settings_panel/tabs_sidebar.rs:160 | 鼠标停住时展开收起的侧边栏 | 其它区域 | 行与设置 `-` 在 src/core/SettingsRegistryData.cpp:131; 行为归 **sidebar** 区域 |
| 60 | `sidebar-follow` | SidebarHome › Sidebar | registry.rs:1225, settings_panel/tabs_sidebar.rs:175 | 此电脑随当前文件夹展开 | 其它区域 | 行与设置 `sidebar_follow` 在 src/core/SettingsRegistryData.cpp:132; 行为归 **sidebar** 区域 |
| 61 | `recycle-pinned` | SidebarHome › Sidebar | registry.rs:1235, settings_panel/tabs_sidebar.rs:244 | 回收站放在侧边栏 | 其它区域 | 行与设置 `recycle_pinned` 在 src/core/SettingsRegistryData.cpp:133; 行为归 **sidebar** 区域 |
| 62 | `home-shown` | SidebarHome › Sidebar | registry.rs:1246, settings_panel/tabs_sidebar.rs:189 | 主页 | 已补 | src/core/SettingsRegistryData.cpp:134; 控件 qml/components/settings/SettingRowItem.qml:118 |
| 63 | `home-favorites` | SidebarHome › Sidebar | registry.rs:1253, settings_panel/tabs_sidebar.rs:220 | 收藏夹 | 已补 | src/core/SettingsRegistryData.cpp:135; 控件 qml/components/settings/SettingRowItem.qml:118 |
| 64 | `home-drives` | SidebarHome › Sidebar | registry.rs:1262, settings_panel/tabs_sidebar.rs:229 | 驱动器 | 已补 | src/core/SettingsRegistryData.cpp:136; 控件 qml/components/settings/SettingRowItem.qml:118 |
| 65 | `home-network` | SidebarHome › Sidebar | registry.rs:1271, settings_panel/tabs_sidebar.rs:233 | 网络位置 | 已补 | src/core/SettingsRegistryData.cpp:137; 控件 qml/components/settings/SettingRowItem.qml:118 |
| 66 | `home-recent-files` | SidebarHome › Sidebar | registry.rs:1280, settings_panel/tabs_sidebar.rs:238 | 最近使用的文件 | 已补 | src/core/SettingsRegistryData.cpp:138; 控件 qml/components/settings/SettingRowItem.qml:96 |
| 67 | `drag-default` | FileOps › Copy | registry.rs:1290, settings_panel/files.rs:252 | 不按任何键拖动文件时 | 其它区域 | 行与设置 `drag_default` 在 src/core/SettingsRegistryData.cpp:139; 行为归 **menu-ops** 区域 |
| 68 | `fast-copy` | FileOps › Copy | registry.rs:1301 | 快速复制 | 不做 | Arke 只在 Windows 显示 (cfg!(windows)) |
| 69 | `queue-same-drive` | FileOps › Copy | registry.rs:1310 | 同一个磁盘一次只做一项任务 | 其它区域 | 行与设置 `queue_same_drive` 在 src/core/SettingsRegistryData.cpp:141; 行为归 **menu-ops** 区域 |
| 70 | `verify-copies` | FileOps › Copy | registry.rs:1317 | 复制后验证 | 其它区域 | 行与设置 `verify_copies` 在 src/core/SettingsRegistryData.cpp:142; 行为归 **menu-ops** 区域 |
| 71 | `fast-recycle` | FileOps › Delete | registry.rs:1324 | 快速丢回收站 | 不做 | Arke 只在 Windows 显示 (cfg!(windows)) |
| 72 | `confirm-recycle` | FileOps › Delete | registry.rs:1334 | 移到回收站前先确认 | 其它区域 | 行与设置 `confirm_recycle` 在 src/core/SettingsRegistryData.cpp:144; 行为归 **menu-ops** 区域 |
| 73 | `warn-extension` | FileOps › Delete | registry.rs:1342 | 更改扩展名时先提醒 | 其它区域 | 行与设置 `warn_extension_change` 在 src/core/SettingsRegistryData.cpp:145; 行为归 **menu-ops** 区域 |
| 74 | `global-search` | Search › SearchTop | registry.rs:1351, settings_panel/search_page.rs:30 | 搜索整台电脑 | 不做 | Arke 的索引服务 (crates/indexd) 没有迁移 |
| 75 | `search-default` | Search › SearchTop | registry.rs:1359, settings_panel/search_page.rs:42 | 搜索框默认范围 | 其它区域 | 行与设置 `search_default` 在 src/core/SettingsRegistryData.cpp:147; 行为归 **pathbar** 区域 |
| 76 | `index-status` | Search › Index | registry.rs:1368, settings_panel/search_page.rs:80 | 索引状态 | 不做 | Arke 的索引服务 (crates/indexd) 没有迁移 |
| 77 | `search-skip-build` | Search › Index | registry.rs:1375, settings_panel/search_page.rs:61 | 跳过构建文件夹 | 不做 | Arke 的索引服务 (crates/indexd) 没有迁移 |
| 78 | `search-service` | Search › Index | registry.rs:1383, settings_panel/search_page.rs:390 | 实时更新（后台服务） | 不做 | Arke 的索引服务 (crates/indexd) 没有迁移 |
| 79 | `search-drives` | Search › Scope | registry.rs:1392, settings_panel/search_page.rs:404 | 要搜索的驱动器 | 不做 | Arke 的索引服务 (crates/indexd) 没有迁移 |
| 80 | `search-net-auto` | Search › Network | registry.rs:1404, settings_panel/search_page.rs:527 | 自动添加网络驱动器和最近打开的共享文件夹 | 不做 | Arke 的索引服务 (crates/indexd) 没有迁移 |
| 81 | `search-net-places` | Search › Network | registry.rs:1411, settings_panel/search_page.rs:540 | 网络位置 | 不做 | Arke 的索引服务 (crates/indexd) 没有迁移 |
| 82 | `search-history` | Search › Ranking | registry.rs:1418, settings_panel/search_page.rs:544 | 常用的排前面 | 其它区域 | 行与设置 `search_history` 在 src/core/SettingsRegistryData.cpp:154; 行为归 **pathbar** 区域 |
| 83 | `remember-folders` | Search › Ranking | registry.rs:1426, settings_panel/search_page.rs:550 | 记住访问过的文件夹 | 已补 | src/core/SettingsRegistryData.cpp:155; 控件 qml/components/settings/SettingRowItem.qml:96 |
| 84 | `remember-commands` | Search › Ranking | registry.rs:1435, settings_panel/search_page.rs:561 | 记住运行过的命令 | 已补 | src/core/SettingsRegistryData.cpp:156; 控件 qml/components/settings/SettingRowItem.qml:96 |
| 85 | `expand-more-options` | ContextMenu › Menu | registry.rs:1445, settings_panel/context_menu.rs:22 | 直接在菜单中显示“更多选项”的项目 | 其它区域 | 行与设置 `expand_more_options` 在 src/core/SettingsRegistryData.cpp:157; 行为归 **menu-ops** 区域 |
| 86 | `copy-path-style` | ContextMenu › Menu | registry.rs:1455, settings_panel/context_menu.rs:43 | 复制路径的格式 | 其它区域 | 行与设置 `copy_path_style` 在 src/core/SettingsRegistryData.cpp:158; 行为归 **menu-ops** 区域 |
| 87 | `menu-order` | ContextMenu › Menu | registry.rs:1468, settings_panel/context_menu.rs:59 | 自定义菜单顺序 | 其它区域 | 行与设置 `menu_layout` 在 src/core/SettingsRegistryData.cpp:159; 行为归 **menu-ops** 区域 |
| 88 | `own-commands` | ContextMenu › OwnCommands | registry.rs:1476, settings_panel/own_commands.rs:133 | 自定义命令 | 已补 | src/core/SettingsRegistryData.cpp:160; 控件 qml/components/settings/SettingRowItem.qml:126 |
| 89 | `context-menu` | ContextMenu › OpenWith | registry.rs:1484, settings_panel/context_menu.rs:75 | 右键菜单 | 其它区域 | 行与设置 `open_with_extra` 在 src/core/SettingsRegistryData.cpp:161; 行为归 **menu-ops** 区域 |
| 90 | `shortcuts` | Shortcuts › Keys | registry.rs:1491, settings_panel/shortcuts.rs:103 | 键盘快捷键 | 已补 | src/core/SettingsRegistryData.cpp:162; 控件 qml/components/settings/SettingRowItem.qml |
| 91 | `portable-integration` | Integration › IntegrationNote | registry.rs:1499, settings_panel/general.rs:48 | 便携模式：所有文件都放在 arke.exe 旁的 data 文件夹，所以会写入 … | 不做 | HX-Erabu 没有便携模式 |
| 92 | `takeover` | Integration › WindowsShell | registry.rs:1506, settings_panel/startup.rs:193 | 用 HX-Erabu 打开文件夹 | 其它区域 | 行与设置 `open_folders_in_arke` 在 src/core/SettingsRegistryData.cpp:164; 行为归 **menu-ops** 区域 |
| 93 | `win-e` | Integration › WindowsShell | registry.rs:1515, settings_panel/startup.rs:267 | Win+E 也打开 HX-Erabu | 不做 | Windows 专属 (Win+E) |
| 94 | `start-menu` | Integration › WindowsShell | registry.rs:1526, settings_panel/startup.rs:293 | 在应用程序菜单中显示 HX-Erabu | 不做 | Linux: 桌面文件与图标由 hx-erabu --install-integration 总是装上 (Integration.cpp) |
| 95 | `external-preview` | Integration › Programs | registry.rs:1536, settings_panel/files.rs:334 | 快速预览用的预览程序 | 其它区域 | 行与设置 `external_preview` 在 src/core/SettingsRegistryData.cpp:167; 行为归 **preview** 区域 |
| 96 | `external-preview-switch` | Integration › Programs | registry.rs:1546, settings_panel/files.rs:351 | 选择改变时发送的消息 | 不做 | Arke 只在 Windows 显示 |
| 97 | `external-copy` | Integration › Programs | registry.rs:1558, settings_panel/files.rs:362 | 外部复制程序 | 其它区域 | 行与设置 `external_copy` 在 src/core/SettingsRegistryData.cpp:169; 行为归 **menu-ops** 区域 |
| 98 | `about-header` | About › AboutHead | registry.rs:1566, settings_panel/about.rs:26 | 关于与更新 | 已补 | src/core/SettingsRegistryData.cpp:170; 控件 qml/components/settings/SettingsPanel.qml:110 |
| 99 | `update` | About › AboutRows | registry.rs:1572, settings_panel/about.rs:47 | 更新 | 不做 | 更新走 hx-erabu-setup update (AGENTS.md), 不在应用内 |
| 100 | `whats-new` | About › AboutRows | registry.rs:1578, settings_panel/about.rs:79 | 此版新功能 | 不做 | HX-Erabu 没有应用内的版本说明页 (docs/releases/*.md) |
| 101 | `whats-new-auto` | About › AboutRows | registry.rs:1585, settings_panel/about.rs:116 | 更新后显示新功能 | 不做 | HX-Erabu 没有应用内的版本说明页 |
| 102 | `setup-guide` | About › AboutRows | registry.rs:1593, settings_panel/about.rs:100 | 欢迎页 | 已补 | src/core/SettingsRegistryData.cpp:174; 控件 qml/Main.qml:675 |
| 103 | `report` | About › AboutRows | registry.rs:1599, settings_panel/about.rs:127 | 反馈问题与建议 | 已补 | src/core/SettingsRegistryData.cpp:175; 控件 qml/components/settings/SettingRowItem.qml:126 |
| 104 | `update-route` | About › AboutAdvanced | registry.rs:1605, settings_panel/about.rs:62 | 下载线路 | 不做 | 更新走 hx-erabu-setup update (AGENTS.md) |
| 105 | `settings-file` | About › AboutAdvanced | registry.rs:1613, settings_panel/about.rs:30 | 设置文件 | 已补 | src/core/SettingsRegistryData.cpp:177; 控件 qml/Main.qml:674 |
| 106 | `uninstall` | About › AboutAdvanced | registry.rs:1619, settings_panel/about.rs:139 | 从这台电脑卸载 HX-Erabu | 不做 | Windows 专属; Linux 用 hx-erabu-setup 卸载 |

小计: 106 行 — 已补 29, 其它区域 49, 不做 28。

## 2. 命令与默认按键 (crates/app/src/commands.rs)

| # | 命令 | Arke | 默认键 | 上下文 | HX-Erabu | 本 PR |
|---|---|---|---|---|---|---|
| 1 | `command_palette` 显示所有命令 | commands.rs:219 | ctrl-shift-p | WORKSPACE | 已补 | 绑定 qml/Main.qml:286 (CommandKeys, 键可在设置改) |
| 2 | `go_to_folder` 新建标签页：前往文件夹 | commands.rs:225 | ctrl-t | WORKSPACE | 已补 | 绑定 qml/Main.qml:289 (CommandKeys, 键可在设置改) |
| 3 | `new_tab` 在当前文件夹打开新标签页 | commands.rs:231 | — | WORKSPACE | 已补 | 绑定 qml/Main.qml:290 (CommandKeys, 键可在设置改) |
| 4 | `duplicate_tab` 复制标签页 | commands.rs:232 | — | WORKSPACE | 列表已补 | 在命令列表/面板/快捷键设置 (src/core/CommandListData.cpp:13); 执行由所属区域在 CommandKeys.handlers 接 |
| 5 | `open_terminal` 在终端中打开 | commands.rs:238 | — | WORKSPACE | 列表已补 | 在命令列表/面板/快捷键设置 (src/core/CommandListData.cpp:14); 执行由所属区域在 CommandKeys.handlers 接 |
| 6 | `new_window` 新建窗口 | commands.rs:244 | ctrl-n | WORKSPACE | 列表已补 | 在命令列表/面板/快捷键设置 (src/core/CommandListData.cpp:15); 执行由所属区域在 CommandKeys.handlers 接 |
| 7 | `close_tab` 关闭标签页 | commands.rs:250 | ctrl-w, ctrl-f4 | WORKSPACE | 列表已补 | 在命令列表/面板/快捷键设置 (src/core/CommandListData.cpp:16); 执行由所属区域在 CommandKeys.handlers 接 |
| 8 | `reopen_closed_tab` 重新打开已关闭的标签页 | commands.rs:256 | ctrl-shift-t | WORKSPACE | 列表已补 | 在命令列表/面板/快捷键设置 (src/core/CommandListData.cpp:17); 执行由所属区域在 CommandKeys.handlers 接 |
| 9 | `next_tab` 下一个标签页 | commands.rs:262 | ctrl-tab, ctrl-pagedown | WORKSPACE | 列表已补 | 在命令列表/面板/快捷键设置 (src/core/CommandListData.cpp:18); 执行由所属区域在 CommandKeys.handlers 接 |
| 10 | `prev_tab` 上一个标签页 | commands.rs:268 | ctrl-shift-tab, ctrl-pageup | WORKSPACE | 列表已补 | 在命令列表/面板/快捷键设置 (src/core/CommandListData.cpp:19); 执行由所属区域在 CommandKeys.handlers 接 |
| 11 | `toggle_split` 拆分为两个窗格／取消拆分 | commands.rs:276 | — | WORKSPACE | 列表已补 | 在命令列表/面板/快捷键设置 (src/core/CommandListData.cpp:20); 执行由所属区域在 CommandKeys.handlers 接 |
| 12 | `swap_panes` 交换两侧窗格 | commands.rs:277 | — | WORKSPACE | 列表已补 | 在命令列表/面板/快捷键设置 (src/core/CommandListData.cpp:21); 执行由所属区域在 CommandKeys.handlers 接 |
| 13 | `same_folder_in_other_pane` 在另一侧窗格打开当前文件夹 | commands.rs:278 | — | WORKSPACE | 列表已补 | 在命令列表/面板/快捷键设置 (src/core/CommandListData.cpp:22); 执行由所属区域在 CommandKeys.handlers 接 |
| 14 | `toggle_sync_browsing` 同步浏览 | commands.rs:284 | ctrl-shift-s | WORKSPACE | 列表已补 | 在命令列表/面板/快捷键设置 (src/core/CommandListData.cpp:23); 执行由所属区域在 CommandKeys.handlers 接 |
| 15 | `compare_folders` 比较文件夹 | commands.rs:290 | ctrl-shift-d | WORKSPACE | 列表已补 | 在命令列表/面板/快捷键设置 (src/core/CommandListData.cpp:24); 执行由所属区域在 CommandKeys.handlers 接 |
| 16 | `toggle_sidebar` 折叠或展开侧边栏 | commands.rs:296 | ctrl-b | WORKSPACE | 已补 | 绑定 qml/Main.qml:303 (CommandKeys, 键可在设置改) |
| 17 | `focus_next_region` 移到窗口的下一个区域 | commands.rs:302 | f6 | WORKSPACE | 已补 | 绑定 qml/Main.qml:304 (CommandKeys, 键可在设置改) |
| 18 | `focus_prev_region` 移到窗口的上一个区域 | commands.rs:308 | shift-f6 | WORKSPACE | 已补 | 绑定 qml/Main.qml:305 (CommandKeys, 键可在设置改) |
| 19 | `open_workspaces` 工作区 | commands.rs:314 | — | WORKSPACE | 列表已补 | 在命令列表/面板/快捷键设置 (src/core/CommandListData.cpp:28); 执行由所属区域在 CommandKeys.handlers 接 |
| 20 | `open_settings` 设置 | commands.rs:320 | ctrl-, | WORKSPACE | 已补 | 绑定 qml/Main.qml:291 (CommandKeys, 键可在设置改) |
| 21 | `open_setup_guide` 欢迎页 | commands.rs:326 | — | WORKSPACE | 列表已补 | 在命令列表/面板/快捷键设置 (src/core/CommandListData.cpp:30); 执行由所属区域在 CommandKeys.handlers 接 |
| 22 | `toggle_takeover` 开启或关闭“用 HX-Erabu 打开文件夹” | commands.rs:334 | — | WORKSPACE | 列表已补 | 在命令列表/面板/快捷键设置 (src/core/CommandListData.cpp:31); 执行由所属区域在 CommandKeys.handlers 接 |
| 23 | `quit` 退出 HX-Erabu | commands.rs:340 | — | WORKSPACE | 列表已补 | 在命令列表/面板/快捷键设置 (src/core/CommandListData.cpp:32); 执行由所属区域在 CommandKeys.handlers 接 |
| 24 | `edit_layout` 编辑布局 | commands.rs:341 | — | WORKSPACE | 列表已补 | 在命令列表/面板/快捷键设置 (src/core/CommandListData.cpp:33); 执行由所属区域在 CommandKeys.handlers 接 |
| 25 | `read_status_line` 朗读状态栏 | commands.rs:345 | — | WORKSPACE | 列表已补 | 在命令列表/面板/快捷键设置 (src/core/CommandListData.cpp:34); 执行由所属区域在 CommandKeys.handlers 接 |
| 26 | `show_shelf` 显示暂存架 | commands.rs:352 | — | WORKSPACE | 列表已补 | 在命令列表/面板/快捷键设置 (src/core/CommandListData.cpp:35); 执行由所属区域在 CommandKeys.handlers 接 |
| 27 | `shelf_copy_here` 暂存架：将项目复制到此处 | commands.rs:353 | — | WORKSPACE | 列表已补 | 在命令列表/面板/快捷键设置 (src/core/CommandListData.cpp:36); 执行由所属区域在 CommandKeys.handlers 接 |
| 28 | `shelf_move_here` 暂存架：将项目移动到此处 | commands.rs:359 | — | WORKSPACE | 列表已补 | 在命令列表/面板/快捷键设置 (src/core/CommandListData.cpp:37); 执行由所属区域在 CommandKeys.handlers 接 |
| 29 | `clear_shelf` 清空暂存架 | commands.rs:365 | — | WORKSPACE | 列表已补 | 在命令列表/面板/快捷键设置 (src/core/CommandListData.cpp:38); 执行由所属区域在 CommandKeys.handlers 接 |
| 30 | `go_up` 上一级 | commands.rs:366 | alt-up | EXPLORER_PAGES | 已补 | 绑定 qml/Main.qml:306 (CommandKeys, 键可在设置改) |
| 31 | `go_home` 转到主页 | commands.rs:375 | — | WORKSPACE | 已补 | 绑定 qml/Main.qml:292 (CommandKeys, 键可在设置改) |
| 32 | `go_back` 后退 | commands.rs:376 | alt-left | EXPLORER_PAGES | 已补 | 绑定 qml/Main.qml:307 (CommandKeys, 键可在设置改) |
| 33 | `go_forward` 前进 | commands.rs:384 | alt-right | EXPLORER_PAGES | 已补 | 绑定 qml/Main.qml:308 (CommandKeys, 键可在设置改) |
| 34 | `focus_path_bar` 编辑路径 | commands.rs:391 | ctrl-l, alt-d | EXPLORER_PAGES | 已补 | 绑定 qml/Main.qml:293 (CommandKeys, 键可在设置改) |
| 35 | `focus_filter` 筛选此文件夹 | commands.rs:397 | ctrl-f | EXPLORER_PAGES | 已补 | 绑定 qml/Main.qml:298 (CommandKeys, 键可在设置改) |
| 36 | `focus_search` 搜索子文件夹 | commands.rs:403 | ctrl-shift-f | EXPLORER_PAGES | 已补 | 绑定 qml/Main.qml:299 (CommandKeys, 键可在设置改) |
| 37 | `focus_computer_search` 搜索这台电脑 | commands.rs:409 | ctrl-k | EXPLORER_PAGES | 列表已补 | 在命令列表/面板/快捷键设置 (src/core/CommandListData.cpp:46); 执行由所属区域在 CommandKeys.handlers 接 |
| 38 | `global_search` 调出 HX-Erabu 并搜索这台电脑 | commands.rs:417 | — |  | 不做 | 全局热键: Arke 在 Linux 也不支持 (见 §5); 留在列表, 不绑定 |
| 39 | `refresh` 刷新 | commands.rs:428 | f5, ctrl-r | EXPLORER | 已补 | 绑定 qml/Main.qml:294 (CommandKeys, 键可在设置改) |
| 40 | `toggle_search_mode` 切换搜索模式 | commands.rs:434 | alt-s | EXPLORER | 已补 | 绑定 qml/Main.qml:300 (CommandKeys, 键可在设置改) |
| 41 | `toggle_hidden` 显示或隐藏隐藏文件 | commands.rs:440 | ctrl-h | EXPLORER | 已补 | 绑定 qml/Main.qml:295 (CommandKeys, 键可在设置改) |
| 42 | `toggle_extensions` 显示或隐藏文件扩展名 | commands.rs:447 | — | EXPLORER | 列表已补 | 在命令列表/面板/快捷键设置 (src/core/CommandListData.cpp:51); 执行由所属区域在 CommandKeys.handlers 接 |
| 43 | `toggle_preview_details` 显示或隐藏预览的详细信息 | commands.rs:454 | — | EXPLORER | 列表已补 | 在命令列表/面板/快捷键设置 (src/core/CommandListData.cpp:52); 执行由所属区域在 CommandKeys.handlers 接 |
| 44 | `collapse_all_groups` 折叠所有分组 | commands.rs:461 | — | EXPLORER | 列表已补 | 在命令列表/面板/快捷键设置 (src/core/CommandListData.cpp:53); 执行由所属区域在 CommandKeys.handlers 接 |
| 45 | `expand_all_groups` 展开所有分组 | commands.rs:467 | — | EXPLORER | 列表已补 | 在命令列表/面板/快捷键设置 (src/core/CommandListData.cpp:54); 执行由所属区域在 CommandKeys.handlers 接 |
| 46 | `copy_as_path` 复制为路径 | commands.rs:473 | ctrl-shift-c | EXPLORER | 列表已补 | 在命令列表/面板/快捷键设置 (src/core/CommandListData.cpp:55); 执行由所属区域在 CommandKeys.handlers 接 |
| 47 | `add_to_shelf` 添加到暂存架 | commands.rs:479 | ctrl-shift-a | EXPLORER | 列表已补 | 在命令列表/面板/快捷键设置 (src/core/CommandListData.cpp:56); 执行由所属区域在 CommandKeys.handlers 接 |
| 48 | `copy` 复制 | commands.rs:485 | ctrl-c, ctrl-insert | EXPLORER | 列表已补 | 在命令列表/面板/快捷键设置 (src/core/CommandListData.cpp:57); 执行由所属区域在 CommandKeys.handlers 接 |
| 49 | `cut` 剪切 | commands.rs:493 | ctrl-x | EXPLORER | 列表已补 | 在命令列表/面板/快捷键设置 (src/core/CommandListData.cpp:58); 执行由所属区域在 CommandKeys.handlers 接 |
| 50 | `paste` 粘贴 | commands.rs:494 | ctrl-v, shift-insert | EXPLORER | 列表已补 | 在命令列表/面板/快捷键设置 (src/core/CommandListData.cpp:59); 执行由所属区域在 CommandKeys.handlers 接 |
| 51 | `paste_shortcut` 粘贴快捷方式 | commands.rs:500 | — | EXPLORER | 列表已补 | 在命令列表/面板/快捷键设置 (src/core/CommandListData.cpp:60); 执行由所属区域在 CommandKeys.handlers 接 |
| 52 | `delete` 删除 | commands.rs:506 | delete, ctrl-d | DELETES | 列表已补 | 在命令列表/面板/快捷键设置 (src/core/CommandListData.cpp:61); 执行由所属区域在 CommandKeys.handlers 接 |
| 53 | `delete_permanently` 永久删除 | commands.rs:513 | shift-delete | DELETES | 列表已补 | 在命令列表/面板/快捷键设置 (src/core/CommandListData.cpp:62); 执行由所属区域在 CommandKeys.handlers 接 |
| 54 | `rename` 重命名 | commands.rs:519 | f2 | EXPLORER | 列表已补 | 在命令列表/面板/快捷键设置 (src/core/CommandListData.cpp:63); 执行由所属区域在 CommandKeys.handlers 接 |
| 55 | `properties` 属性 | commands.rs:520 | alt-enter | LIST | 列表已补 | 在命令列表/面板/快捷键设置 (src/core/CommandListData.cpp:64); 执行由所属区域在 CommandKeys.handlers 接 |
| 56 | `new_folder` 新建文件夹 | commands.rs:526 | ctrl-shift-n | EXPLORER | 列表已补 | 在命令列表/面板/快捷键设置 (src/core/CommandListData.cpp:65); 执行由所属区域在 CommandKeys.handlers 接 |
| 57 | `undo` 撤销 | commands.rs:532 | ctrl-z | UNDO_CONTEXTS | 列表已补 | 在命令列表/面板/快捷键设置 (src/core/CommandListData.cpp:66); 执行由所属区域在 CommandKeys.handlers 接 |
| 58 | `redo` 重做 | commands.rs:538 | ctrl-y, ctrl-shift-z | UNDO_CONTEXTS | 列表已补 | 在命令列表/面板/快捷键设置 (src/core/CommandListData.cpp:67); 执行由所属区域在 CommandKeys.handlers 接 |
| 59 | `view_details` 详细信息视图 | commands.rs:548 | ctrl-shift-6 | EXPLORER | 已补 | 绑定 qml/Main.qml:309 (CommandKeys, 键可在设置改) |
| 60 | `view_icons_extra_large` 超大图标视图 | commands.rs:555 | ctrl-shift-1 | EXPLORER | 已补 | 绑定 qml/Main.qml:311 (CommandKeys, 键可在设置改) |
| 61 | `view_icons` 大图标视图 | commands.rs:562 | ctrl-shift-2 | EXPLORER | 已补 | 绑定 qml/Main.qml:312 (CommandKeys, 键可在设置改) |
| 62 | `view_icons_medium` 中图标视图 | commands.rs:569 | ctrl-shift-3 | EXPLORER | 已补 | 绑定 qml/Main.qml:313 (CommandKeys, 键可在设置改) |
| 63 | `view_icons_small` 小图标视图 | commands.rs:576 | ctrl-shift-4 | EXPLORER | 已补 | 绑定 qml/Main.qml:314 (CommandKeys, 键可在设置改) |
| 64 | `view_list` 列表视图 | commands.rs:583 | ctrl-shift-5 | EXPLORER | 已补 | 绑定 qml/Main.qml:310 (CommandKeys, 键可在设置改) |
| 65 | `view_columns` 分栏视图 | commands.rs:589 | — | EXPLORER | 列表已补 | 在命令列表/面板/快捷键设置 (src/core/CommandListData.cpp:74); 执行由所属区域在 CommandKeys.handlers 接 |
| 66 | `view_photos` 照片视图 | commands.rs:590 | ctrl-shift-9 | EXPLORER | 列表已补 | 在命令列表/面板/快捷键设置 (src/core/CommandListData.cpp:75); 执行由所属区域在 CommandKeys.handlers 接 |
| 67 | `toggle_tree` 在列表中展开文件夹 | commands.rs:596 | — | EXPLORER | 列表已补 | 在命令列表/面板/快捷键设置 (src/core/CommandListData.cpp:76); 执行由所属区域在 CommandKeys.handlers 接 |
| 68 | `select_all` 全选 | commands.rs:597 | ctrl-a | LISTS | 列表已补 | 在命令列表/面板/快捷键设置 (src/core/CommandListData.cpp:77); 执行由所属区域在 CommandKeys.handlers 接 |
| 69 | `fit_columns` 调整所有列宽以适应内容 | commands.rs:600 | ctrl-+ | LISTS | 列表已补 | 在命令列表/面板/快捷键设置 (src/core/CommandListData.cpp:78); 执行由所属区域在 CommandKeys.handlers 接 |
| 70 | `invert_selection` 反向选择 | commands.rs:606 | — | LISTS | 列表已补 | 在命令列表/面板/快捷键设置 (src/core/CommandListData.cpp:79); 执行由所属区域在 CommandKeys.handlers 接 |
| 71 | `quick_look` 快速预览 | commands.rs:612 | space, shift-space | LIST | 列表已补 | 在命令列表/面板/快捷键设置 (src/core/CommandListData.cpp:80); 执行由所属区域在 CommandKeys.handlers 接 |
| 72 | `open_in_new_tab` 在新标签页中打开 | commands.rs:618 | ctrl-enter | LIST | 列表已补 | 在命令列表/面板/快捷键设置 (src/core/CommandListData.cpp:81); 执行由所属区域在 CommandKeys.handlers 接 |
| 73 | `open_in_split` 在拆分窗格中打开文件夹 | commands.rs:625 | — | LIST | 列表已补 | 在命令列表/面板/快捷键设置 (src/core/CommandListData.cpp:82); 执行由所属区域在 CommandKeys.handlers 接 |
| 74 | `open_location` 打开文件位置 | commands.rs:626 | shift-enter | LIST | 列表已补 | 在命令列表/面板/快捷键设置 (src/core/CommandListData.cpp:83); 执行由所属区域在 CommandKeys.handlers 接 |
| 75 | `focus_other_pane` 切换到另一侧窗格 | commands.rs:633 | — | LIST | 列表已补 | 在命令列表/面板/快捷键设置 (src/core/CommandListData.cpp:84); 执行由所属区域在 CommandKeys.handlers 接 |
| 76 | `focus_next_stop` 移到下一个控件 | commands.rs:639 | tab | TAB_STOPS | 列表已补 | 在命令列表/面板/快捷键设置 (src/core/CommandListData.cpp:85); 执行由所属区域在 CommandKeys.handlers 接 |
| 77 | `focus_prev_stop` 移到上一个控件 | commands.rs:646 | shift-tab | TAB_STOPS | 列表已补 | 在命令列表/面板/快捷键设置 (src/core/CommandListData.cpp:86); 执行由所属区域在 CommandKeys.handlers 接 |
| 78 | `copy_to_peer` 复制到另一侧窗格 | commands.rs:655 | alt-c | LIST | 列表已补 | 在命令列表/面板/快捷键设置 (src/core/CommandListData.cpp:87); 执行由所属区域在 CommandKeys.handlers 接 |
| 79 | `move_to_peer` 移动到另一侧窗格 | commands.rs:661 | alt-m | LIST | 列表已补 | 在命令列表/面板/快捷键设置 (src/core/CommandListData.cpp:88); 执行由所属区域在 CommandKeys.handlers 接 |

小计: 79 条 — 本 PR 绑定执行 23, 其余列表/改键已补、执行归各区域。

## 3. 主页 (crates/app/src/home.rs)

| # | Arke 元素/交互 | Arke | HX-Erabu | 本 PR |
|---|---|---|---|---|
| 1 | 页标题, 内容列最宽 1000 居中 | home.rs:5, :297-300 | 已补 | qml/components/home/HomePage.qml:131 |
| 2 | 收藏夹大卡片 132×88, 图标 32 | home.rs:301-307, :316-318 | 已补 | qml/components/home/QuickCard.qml:19 |
| 3 | 驱动器卡片 260×72 + 容量条 6px + 可用空间 | home.rs:308-314, :355-369 | 已补 | qml/components/home/PlaceCard.qml:2 |
| 4 | 网络位置卡片 | home.rs:5-6, :374-385 | 已补 | qml/components/home/HomePage.qml:184 |
| 5 | 最近文件 (最多 10, 名字/短文件夹/多久前) | home.rs:295-296, :396-438, :615-680 | 已补 | qml/components/home/RecentRow.qml:1, src/app/HomeModel.cpp (agoText/shortFolder) |
| 6 | 点击标题折叠, 折叠后显示数量 | home.rs:13-14 | 已补 | qml/components/home/HomeSection.qml:42 |
| 7 | 各部分可在设置隐藏 (home_hidden / home_recent_files) | home.rs:11-12 | 已补 | qml/components/home/HomePage.qml:102 |
| 8 | 全部隐藏时提示并给设置入口 | home.rs:11-12 | 已补 | qml/components/home/HomePage.qml:81 |
| 9 | 单击打开设置下手型光标, 否则双击 | home.rs:330-345 | 已补 | qml/components/home/QuickCard.qml:41 |
| 10 | 选中卡片用列表选中色 | home.rs:346-353 | 已补 | qml/components/home/QuickCard.qml:22 |
| 11 | 键盘: Tab 进页, 焦点环, 方向键在卡片间移动 (Left 到标题, 标题上 Left 折叠/Right 展开), Home/End, Enter 打开, Shift+F10/Menu 菜单 | home.rs:16-23, :219-281, :1700-1718, :1928-2020; theme.rs:2158-2171 | 已补 | src/app/HomeModel.cpp:158, qml/components/home/HomePage.qml:73 (标题的 PartMenu 菜单: HX-Erabu 无主页部分菜单, 不做; F2 重命名收藏: 见 #13) |
| 12 | 拖动收藏卡片重排 (含 Shift+Alt+方向键移动) | home.rs:440-495, :1780-1830 | 其它区域 | 不做: Arke 发 MoveFavorite 给侧栏按侧栏磁贴同样保存; HX-Erabu 收藏来自本机 Dolphin user-places.xbel, 重排写入归 sidebar 区域, 它提供后再接 |
| 13 | 驱动器/网络卡片重命名框 (F2 重命名收藏) | home.rs:497-586, :2022-2040; place_names.rs:5-40 | 其它区域 | 不做: 框由 Explorer 的重命名流程驱动 (place_names / favorite_names 设置, 与侧栏共用); HX-Erabu 尚无 place_names, 归 sidebar 区域 |
| 14 | 标题行搜索框搜此电脑 (Ctrl+F) | home.rs:24-26, :587-613 | 其它区域 | search 区域 |

## 4. 命令面板 Ctrl+T / Ctrl+Shift+P (palette.rs, workspace/palette_overlay.rs)

| # | Arke 元素/交互 | Arke | HX-Erabu | 本 PR |
|---|---|---|---|---|
| 1 | Ctrl+T 打开, 候选: 最近文件夹/已知位置/标签页, 路径式模糊匹配 | palette.rs:5-10 | 已补 | qml/Main.qml:289 → qml/Main.qml:690, 标签页候选 qml/Main.qml:680, src/app/PaletteModel.cpp, src/core/FuzzyRank.cpp; #67 WindowFrame 的 Ctrl+T 让给 go_to_folder |
| 2 | 像路径的输入首行 "前往此路径" | palette.rs:8-9, :516-530 | 已补 | src/app/PaletteModel.cpp (looksLikePath) |
| 3 | Enter 新标签 (或切到已开的), Shift+Enter 分屏, Esc 关 | palette.rs:12-13 | 已补 | qml/components/palette/CommandPalette.qml:34; qml/Main.qml:657 (palette_overlay.rs:280-339 → PanesController.activateTab / openFolderTab / openBeside) |
| 4 | Ctrl+Shift+P = 同一框输入 ">", 搜命令, Enter 执行 | palette.rs:18-19 | 已补 | qml/Main.qml:286 |
| 5 | 删掉 ">" 回到文件夹 | palette.rs:19 | 已补 | src/app/PaletteModel.cpp (commandMode) |
| 6 | 最多 8 行 / 命令 10 行 | palette.rs:39-42 | 已补 | src/app/PaletteModel.cpp |
| 7 | 名字加粗 + 暗色父文件夹, 匹配字母高亮 | palette.rs:455-515 | 已补 | qml/components/palette/CommandPalette.qml:43 |
| 8 | 命令行右侧按键 Keycap | palette.rs:77 | 已补 | qml/components/palette/Keycap.qml |
| 9 | 面板宽 560, 遮罩 | workspace/palette_overlay.rs:5-6 | 已补 | qml/components/palette/CommandPalette.qml:18 |

## 5. 全局热键 (global_hotkey.rs)

| # | Arke 元素/交互 | Arke | HX-Erabu | 本 PR |
|---|---|---|---|---|
| 1 | "将 Arke 调到前台并搜索此电脑" 全局键 | global_hotkey.rs:5-12; platform/src/hotkey.rs:147-159, 实现只在 platform/src/windows/hotkey.rs:40 | 不做 | Arke 在 Linux 也不支持 (平台层只有 Windows 实现); 命令保留在列表里标 global |

## 6. 欢迎页 (onboarding.rs, workspace/welcome.rs, welcome/page.rs)

| # | Arke 元素/交互 | Arke | HX-Erabu | 本 PR |
|---|---|---|---|---|
| 1 | "你之前用的是哪个文件管理器" 4 个预设磁贴 | onboarding.rs:21-52 | 已补 | qml/components/welcome/WelcomeDialog.qml:24 |
| 2 | 预设 Explorer | onboarding.rs:81-97 | 已补 | src/app/Prefs.cpp:211 |
| 3 | 预设 Total/Double Commander | onboarding.rs:100-116 | 已补 (扩展名/类型/属性列归 listview) | src/app/Prefs.cpp:218 |
| 4 | 预设 Directory Opus/XYplorer | onboarding.rs:118-126 | 已补 | src/app/Prefs.cpp:224 |
| 5 | 预设 macOS Finder | onboarding.rs:129-145 | 已补 | src/app/Prefs.cpp:228 |
| 6 | 设置 › 关于 › 欢迎页 重新打开 | workspace/welcome.rs:9-12 | 已补 | qml/Main.qml:675 |
| 7 | 首次运行 (没有设置文件) 自动打开欢迎页, 完成后该标签页原地变为主页 | workspace/welcome.rs:5-9 | 已补 | qml/Main.qml:706; 无设置文件 = src/core/SettingsStore.cpp:228; 完成 → onboarding_done + win.page home qml/Main.qml:703 (欢迎页内容在 #67 的标签页之上以对话框呈现, 不是独立标签种类) |
| 8 | 更新后 What's new 提示一次 (onboarding_offered) | workspace/welcome.rs:383-391 | 不做 | HX-Erabu 没有 What's new (update_page); 设置项 onboarding_offered 已在 settings.json |
| 9 | 接管文件夹打开 (Takeover) | onboarding.rs:169-230 | 其它区域 | integration/window 区域 (Linux 仅 Off/Folders) |

## 7. 侧栏底行 (workspace/sidebar/foot.rs)

| # | Arke 元素/交互 | Arke | HX-Erabu | 本 PR |
|---|---|---|---|---|
| 1 | 设置按钮, 打开时高亮 hereFill | foot.rs:5-6, :142-170, :266-308 | 已补 | qml/components/sidebar/SidebarFoot.qml:32; SidebarPane.settingsOpen / settingsClicked → Main.qml win.page |
| 2 | 保存的工作区图标 + "+" | foot.rs:5-6 | 其它区域 | qml/components/sidebar/SidebarFoot.qml:40 (workspaces 槽, HX-Erabu 暂无工作区) |
| 3 | 回收站按钮 | foot.rs:5-9 | 已补 | qml/components/sidebar/SidebarFoot.qml:47 (#61); 打开回收站页 qml/components/sidebar/SidebarPane.qml:536 → FileUi.openTrash() (#60 TrashPage) |
| 4 | Shelf 按钮 | foot.rs:5-9 | 其它区域 | shelf (未排期) |

## 8. 背景图 / 外观绑定

| # | Arke 元素/交互 | Arke | HX-Erabu | 本 PR |
|---|---|---|---|---|
| 1 | 背景图画在文件列表下, 不透明度 5-100% | theme.rs set_backdrop; look.rs:81-86 | 已补 | qml/Main.qml:528 |
| 2 | 图片右键 "设为 Arke 背景" | menu_entries.rs:317-318 | 已补 | src/app/FileActions.cpp:244 |
| 3 | 主题/强调色/色调/密度/缩放/字体 绑设置 | workspace/look.rs:23-92 | 已补 | qml/Main.qml:229 |
| 4 | 显示隐藏文件 (show_hidden) 记住 | settings.rs:1572 | 已补 | qml/Main.qml:239 |
| 5 | 预览窗格 (preview_pane) 记住 | settings.rs:1515 | 已补 | qml/Main.qml:242 |

