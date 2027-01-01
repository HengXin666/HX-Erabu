# 对照表 — 图标去重、设置页可用、启动显示家目录 (#69, Refs #11)

Arke rev df73254。用户原话 (2027-01-02): "你的图标不要用重啊! 像这个设置图标都用了两个地方了, 那谁知道点了这个和那个有什么区别? 而且, 下面那个设置页面进去根本就用不了。" "主页不要显示这种东西行不行? … 直接显示用户的家目录, 你可以在侧边栏搞这个, 但是默认不要是这个。"

状态: **已改** = 本 PR 改了; **保留** = 同图标但同一个动作 (或 Arke 也如此且有文字), 附理由; **用户自有** = 用户偏好, 覆盖 Arke 默认。
图标只能用 HX-UI-Qt 现有的 Lucide 集 (`Icons.names`); Arke 自画的 open-with / copy-path / tab-open 没有对应时取最接近且全仓没有别的用途的一个。

## 1. 设置入口 (一个, 在侧栏底部)

| # | 元素 | Arke | 之前 | #69 |
|---|---|---|---|---|
| S1 | 设置按钮, 侧栏底行第一个 | workspace/sidebar/foot.rs:373 `glyph(Icon::Settings, open)`; Icon::Settings = `crates/ui/assets/icons/settings.svg` (两条滑杆, hero.webp 底栏) | SidebarFoot.qml 齿轮 `settings` | **已改**: `sliders-horizontal` (SidebarFoot.qml) |
| S2 | 路径栏右侧工具栏的齿轮菜单 (#66) | Arke 工具栏没有设置按钮 (explorer/view/context_bar.rs 全部按钮: 473-1351) | PaneExtras.qml 齿轮 + 菜单 | **已改**: 删掉; 菜单两项搬进设置页 (S3, S4) |
| S3 | "把压缩文件作为文件夹打开 / 即使默认由其他程序打开" | 设置 › 浏览 › 点击与导航: settings_panel/registry.rs:866, files.rs:164-171, 读: explorer/enter.rs:91 `prefs::archives_as_folders()` | 工具栏菜单, 存 views.json `archivesAsFolders` | **已改**: 设置行 `archives-as-folders` 接 `Picker.archivesAsFolders` (src/app/SettingsLinks.cpp, main.cpp); views.json 里已开的值首次启动搬进 settings.json |
| S4 | "自定义命令…" | 设置 › 右键菜单 › 自定义命令: registry.rs:1476 | 工具栏菜单 | **已改**: 设置行 `own-commands` 的按钮打开命令对话框 (Main.qml settingsAction "ownCommands", 之前这个按钮没接) |
| S5 | 设置页左侧 "常规" 页图标 | registry.rs:66 `Icon::Settings` | 齿轮 | **已改**: `sliders-horizontal`, 与 S1 同一个意思 (设置) |
| S6 | 设置行的图标列 | rows.rs:33-36 icon_col (每行自己的图标) | 注册表没有每行图标, 每行都画同一颗齿轮 | **已改**: 没有图标就不画这一列 (SettingRowItem.qml), 不再满页同一图标 |

## 2. 全仓同一图标用于不同动作 (qml/**/*.qml 的 iconName/icon/name, src/**/MenuEntries.cpp、SidebarModel.cpp 菜单)

| # | 图标 | 用处 (文件) | Arke | #69 |
|---|---|---|---|---|
| I1 | `settings` | 侧栏设置页 (SidebarFoot) / 工具栏设置菜单 (PaneExtras) | foot.rs:373 | **已改**: 见 S1, S2 |
| I2 | `layout-grid` | 视图按钮 (PaneRow.qml 视图选项) / "打开方式" (PreviewPane pane-open-with, QuickLookWindow ql-open-with, PropertiesDialog props-act-with, 右键菜单 MenuEntries open_with) | 视图 Icon::ViewGrid (context_bar.rs:497) ≠ 打开方式 Icon::OpenWith (preview/pane.rs:640, properties/view.rs:256) | **已改**: 打开方式 → `app-window` (四处一致); 视图按钮留 `layout-grid` |
| I3 | `arrow-right` | 前进 (TitleRow forwardButton) / 选中项 "打开" (PaneRow action-open) | Arke 两处都是 ArrowRight (bar_layout.rs:147, context_bar.rs:633) — Arke 自己重了 | **已改**: 打开 → `folder-open` = Arke Icon::Open 的字形 (crates/ui/assets/icons/open.svg, properties/view.rs:242 的 "打开"), 与右键菜单 open、属性窗 "打开" 一致; 前进留 `arrow-right` |
| I4 | `external-link` | 预览窗格 "打开" (pane-open) / 右键 "在新窗口中打开" (MenuEntries new_window) / 属性窗 "在文件夹中显示" / 侧栏菜单 "在新标签页中打开" | preview/pane.rs:624 External; properties/view.rs:285 External; menu_entries new_window | **已改**: 预览 "打开" → `folder-open` (同 I3); "在文件夹中显示" → `map-pin` (与右键 reveal 一致, 见 I6); 侧栏 "在新标签页中打开" → `plus` (与右键 new_tab 一致); `external-link` 只剩 "在新窗口中打开" (右键 + 侧栏) 与 "粘贴快捷方式" (见 K4) |
| I5 | `copy` | 复制文件 (PaneRow action-copy, 右键 copy) / 复制路径 (PreviewPane pane-copy-path, PropertiesDialog props-act-copy) | Icon::Copy (context_bar.rs:653) ≠ Icon::CopyPath (pane.rs:652, properties/view.rs:264) | **已改**: 复制路径 → `clipboard`, 与路径栏菜单 "复制为路径" (PathBox) 同; 右键 copy_path / relative_path 与侧栏 "复制路径" 由 `link` 也改成 `clipboard` (见 I7) |
| I6 | `app-window` | 右键 "在文件管理器中显示" (MenuEntries reveal) / 侧栏 "在新窗口中打开" / 设置页 "标签页与窗口" | — | **已改**: reveal → `map-pin`; 侧栏新窗口 → `external-link` (= 右键 new_window); 设置页 "标签页与窗口" → `picture-in-picture-2`; `app-window` 只表示 "打开方式" (I2) |
| I7 | `link` | 同步浏览 (SplitTools syncToggle) / 复制路径 (右键 copy_path, relative_path, 侧栏 copyPath) | 同步 Icon::Link (menu_entries.rs:415) ≠ Icon::CopyPath | **已改**: 复制路径类 → `clipboard`; `link` 只表示同步浏览 |
| I8 | `clipboard` | 侧栏菜单 "粘贴" / 复制为路径 | Icon::Paste | **已改**: 侧栏 "粘贴" → `clipboard-paste` (= 工具栏与右键 paste) |
| I9 | `panel-right` | 预览窗格开关 (PaneRow previewToggle) / 属性窗 "在新标签页中打开" | Icon::Preview (context_bar.rs:1322) ≠ Icon::TabOpen (properties/view.rs:249) | **已改**: 属性窗新标签页 → `plus` (= 右键 new_tab) |
| I10 | `layers` | 比较文件夹 (SplitTools compareToggle) / 搜索筛选 "类型" 子菜单 (SearchBox) | Icon::Compare; 类型 Icon::FileExt (preview/pane.rs:2001) | **已改**: 类型 → `file` |
| K1 | `trash` / `trash-2` (HX-UI 里 trash-2 是 trash 的别名) | 删除 (PaneRow action-delete, 右键 delete) / 回收站 (侧栏底、折叠栏) / 密码库删除条目 | Arke 两处同是 Icon::Trash: 删除 context_bar.rs:673, 回收站 recycle_bin/held.rs:27-31 | **保留**: 删除就是 "放进回收站", Arke 同图标; 删除按钮是红色危险样式且只在有选中时出现 |
| K2 | `arrow-up` | 上一级 (PaneRow upButton, SidePathBar) / 排序菜单 "递增" | 上一级 top_bar.rs:642/724 ArrowUp; 递增 sort_flyout.rs:327 ArrowUp | **保留**: 两个上一级是同一动作; 递增是带文字的勾选菜单项, 与 Arke 同 |
| K3 | `ellipsis` | PaneRow 两个 "更多操作" | context_bar.rs:1230 `more_button` | **保留**: 同一动作, 两个按钮互斥 (有选中 / 无选中) 只显示一个 |
| K4 | `external-link` | "粘贴快捷方式" (右键 paste_shortcut) / "在新窗口中打开" | — | **保留 (待定)**: 都是带文字的右键菜单项, 且 paste_shortcut 只在剪贴板有文件时出现; Lucide 集里没有更贴切的 "快捷方式" 图标 |
| K5 | `panel-left` | 折叠侧栏 (TitleRow sidebarButton, SidebarRail) | rail.rs:242 toggle_sidebar | **保留**: 同一动作 (Ctrl+B) |
| K6 | `pencil` | 重命名 (工具栏、右键、标签页菜单、侧栏) / 路径栏菜单 "编辑地址" | Icon::Rename | **保留**: 路径栏菜单项带文字; 编辑地址也是 "改这个名字/路径" |
| K7 | `plus` | 新标签页 / 添加收藏 / 添加按键 / 添加命令 / 添加密码 | — | **保留**: 都是 "新增" 一个东西, 各在自己的列表旁 |
| K8 | `key`, `lock`, `funnel`, `pin`, `package` | 都是同一主题 (密码/加密状态/筛选/固定/压缩包) | — | **保留**; `package` 原来也是工具栏设置菜单项, 随 S2 删掉 |
| K9 | 右键菜单里其余同图标项 (MenuEntries: `list` move_place/view, `x` forget/remove_recent, `folder-plus` new_folder/move_new_folder, `folder` move_group/open_as_folder/target, `search` search_folder/search_network, `package` archive/extract, `trash-2` cleanup/delete) | 都是带文字的菜单项, 多数不同时出现 | menu_entries.rs | **未改, 待后续**: 需要的图标 (压缩/解压、网络搜索) 不在 HX-UI-Qt 的 Lucide 集, 要先加进 HX-UI-Qt 再钉版本 (AGENTS.md) |

## 3. 设置页 "进去根本就用不了" — 复现与根因

复现 (容器 offscreen, 新测试 `tst_homesettings::settingsPageIsUsable` 与 `--shot browse-settings`):

1. **大部分行是空开关 (主因)**: #63 的设置页按 Arke registry.rs 列出全部行, 其中 51 行的 `owner` 是别的区域 (listview / window / menu-ops / pathbar / preview / sidebar / archive), 说好由那些区域接上读取; 那些区域合入后**没有一个接**。结果: 这些行以 55% 透明度画着 "由 listview 区域接入", 开关能拨、settings.json 也写了, 但没有任何代码读 (例: `show_extensions`、`single_click`、`folder_sizes`、`confirm_recycle`、`archives_as_folders`)。用户拨了没反应 = "用不了"。
2. **按钮没接**: "自定义命令" (`action:ownCommands`) 与 "反馈问题与建议" (`action:report`) 的按钮点了什么都不做 (Main.qml `settingsAction` 没有这两个分支)。
3. **键盘进不去 / Esc 关不掉**: 打开设置后焦点还在后面的文件列表; `Keys.onEscapePressed` 永远收不到, Tab 走的是文件列表, 打字会落到列表的类型跳转。唯一的 "返回" 是再点侧栏那颗按钮, 或去一个*别的*文件夹 (点当前文件夹不关)。
4. **开关点一下就和设置脱钩**: ToggleSwitch 自己翻 `checked` 打断了绑定, 之后 "↺ 恢复默认" 或别处改了设置, 开关不跟。
5. 每一行都画同一颗齿轮 (注册表没有行图标, 回落到 "settings")。

修法:

| # | 问题 | #69 |
|---|---|---|
| F1 | 空开关 | 能接到现有行为的接上 (src/app/SettingsLinks.{h,cpp} + main.cpp: `archives_as_folders`→Picker.archivesAsFolders, `folder_sizes`→两侧 FolderModel.folderSizes, `confirm_recycle`→FileActions.confirmRecycle, `warn_extension_change`→FileActions.warnExtensionChange; Main.qml: `status_chip`→SideView.statusShown, `new_tab`/`new_tab_folder`→newTabAsSet 与标签栏 "+"); 其余**没有任何代码读的行不再显示** (`SettingsRegistry::shown`), 空页 (集成) 不列; 哪一区接上读取, 把行 key 加进 SettingsRegistry.cpp `inEffectElsewhere` 就回来 |
| F2 | 按钮没接 | Main.qml settingsAction: ownCommands → 命令对话框; report → https://github.com/HengXin666/HX-Erabu/issues/new (Arke about.rs report) |
| F3 | 键盘 / 返回 | 设置页显示时取焦点 (Arke settings_panel.rs:103 escape → CloseSettings 在 SettingsPage 上下文): Esc 关闭并把焦点还给列表; 页面吃掉没打到控件的点击与滚轮; 侧栏点任何位置 (含当前文件夹) 都离开主页/设置页 |
| F4 | 开关脱钩 | 点击后重新绑定到设置值 (SettingRowItem.qml 的 toggle 与 homePart) |
| F5 | 满页齿轮 | 没有行图标就不画图标列 |

### 设置行状态 (生成自 src/core/SettingsRegistryData.cpp + SettingsRegistry.cpp; Linux 上本来就不显示的行不列)

| 行 key | 页 | 设置 | Arke | 读它的区域 | #69 |
|---|---|---|---|---|---|
| `backup` | General › Data | `-` | registry.rs:596 | 设置区 | 显示 (本区接好) |
| `reset-all` | General › Data | `-` | registry.rs:603 | 设置区 | 显示 (本区接好) |
| `theme` | Appearance › Colors | `theme` | registry.rs:611 | 设置区 | 显示 (本区接好) |
| `dark-style` | Appearance › Colors | `dark_shade` | registry.rs:620 | 设置区 | 显示 (本区接好) |
| `accent` | Appearance › Colors | `accent` | registry.rs:632 | 设置区 | 显示 (本区接好) |
| `tint` | Appearance › Colors | `tint` | registry.rs:656 | 设置区 | 显示 (本区接好) |
| `background` | Appearance › Colors | `background_image` | registry.rs:665 | 设置区 | 显示 (本区接好) |
| `font` | Appearance › Type | `font` | registry.rs:702 | 设置区 | 显示 (本区接好) |
| `font-weight` | Appearance › Type | `font_weight` | registry.rs:713 | 设置区 | 显示 (本区接好) |
| `text-size` | Appearance › Type | `text_size` | registry.rs:725 | 设置区 | 显示 (本区接好) |
| `ui-scale` | Appearance › Type | `ui_scale` | registry.rs:740 | 设置区 | 显示 (本区接好) |
| `density` | Appearance › Type | `density` | registry.rs:748 | 设置区 | 显示 (本区接好) |
| `show-hidden` | Browsing › Shown | `show_hidden` | registry.rs:776 | 设置区 | 显示 (本区接好) |
| `hide-dotfiles` | Browsing › Shown | `hide_dotfiles` | registry.rs:783 | listview | 隐藏: 没有代码读它 |
| `show-extensions` | Browsing › Shown | `show_extensions` | registry.rs:800 | listview | 隐藏: 没有代码读它 |
| `show-thumbnails` | Browsing › Shown | `show_thumbnails` | registry.rs:807 | listview | 隐藏: 没有代码读它 |
| `network-thumbnails` | Browsing › Shown | `network_thumbnails` | registry.rs:815 | listview | 隐藏: 没有代码读它 |
| `status-marks` | Browsing › Shown | `status_marks` | registry.rs:824 | listview | 隐藏: 没有代码读它 |
| `folder-sizes` | Browsing › Shown | `folder_sizes` | registry.rs:843 | listview | **已接**, 显示 |
| `single-click` | Browsing › Clicking | `single_click` | registry.rs:850 | listview | 隐藏: 没有代码读它 |
| `point-to-select` | Browsing › Clicking | `point_to_select` | registry.rs:857 | listview | 隐藏: 没有代码读它 |
| `archives-as-folders` | Browsing › Clicking | `archives_as_folders` | registry.rs:866 | archive | **已接**, 显示 |
| `show-checkboxes` | Browsing › Clicking | `show_checkboxes` | registry.rs:881 | listview | 隐藏: 没有代码读它 |
| `status-chip` | Browsing › Clicking | `status_chip` | registry.rs:888 | listview | **已接**, 显示 |
| `double-click-up` | Browsing › Clicking | `double_click_up` | registry.rs:895 | listview | 隐藏: 没有代码读它 |
| `nav-scope` | Browsing › Clicking | `nav_scope` | registry.rs:902 | window | 隐藏: 没有代码读它 |
| `swipe-nav` | Browsing › Clicking | `swipe_nav` | registry.rs:913 | window | 隐藏: 没有代码读它 |
| `preview` | Browsing › Clicking | `preview_pane` | registry.rs:922 | 设置区 | 显示 (本区接好) |
| `default-view` | Browsing › ViewSort | `default_view` | registry.rs:929 | listview | 隐藏: 没有代码读它 |
| `sort-by` | Browsing › ViewSort | `sort_by` | registry.rs:972 | listview | 隐藏: 没有代码读它 |
| `sort-direction` | Browsing › ViewSort | `sort_descending` | registry.rs:982 | listview | 隐藏: 没有代码读它 |
| `folders` | Browsing › ViewSort | `folders` | registry.rs:993 | listview | 隐藏: 没有代码读它 |
| `folder-views` | Browsing › ViewSort | `remember_folder_views` | registry.rs:1004 | listview | 隐藏: 没有代码读它 |
| `columns` | Browsing › Details | `-` | registry.rs:1011 | listview | 隐藏: 没有代码读它 |
| `dates` | Browsing › Details | `full_dates` | registry.rs:1053 | listview | 隐藏: 没有代码读它 |
| `size-units` | Browsing › Details | `decimal_sizes` | registry.rs:1063 | listview | 隐藏: 没有代码读它 |
| `kb-sizes` | Browsing › Details | `kb_sizes` | registry.rs:1074 | listview | 隐藏: 没有代码读它 |
| `group-rows` | Browsing › Details | `-` | registry.rs:1082 | listview | 隐藏: 没有代码读它 |
| `details-tree` | Browsing › Details | `details_tree` | registry.rs:1118 | listview | 隐藏: 没有代码读它 |
| `tabs` | TabsWindows › Tabs | `tab_layout` | registry.rs:1127 | window | 隐藏: 没有代码读它 |
| `double-click-closes-tab` | TabsWindows › Tabs | `double_click_closes_tab` | registry.rs:1139 | window | 隐藏: 没有代码读它 |
| `one-tab-per-folder` | TabsWindows › Tabs | `one_tab_per_folder` | registry.rs:1148 | window | 隐藏: 没有代码读它 |
| `new-tab` | TabsWindows › Tabs | `new_tab` | registry.rs:1155 | window | **已接**, 显示 |
| `new-tab-folder` | TabsWindows › Tabs | `new_tab_folder` | registry.rs:1166 | window | **已接**, 显示 |
| `last-tab` | TabsWindows › Tabs | `last_tab` | registry.rs:1175 | window | 隐藏: 没有代码读它 |
| `start` | TabsWindows › Windows | `start_location` | registry.rs:1185 | window | 隐藏: 没有代码读它 |
| `start-folder` | TabsWindows › Windows | `start_folder` | registry.rs:1196 | window | 隐藏: 没有代码读它 |
| `single-window` | TabsWindows › Windows | `single_window` | registry.rs:1204 | window | 隐藏: 没有代码读它 |
| `sidebar-peek` | SidebarHome › Sidebar | `-` | registry.rs:1212 | sidebar | 隐藏: 没有代码读它 |
| `sidebar-follow` | SidebarHome › Sidebar | `sidebar_follow` | registry.rs:1225 | sidebar | 隐藏: 没有代码读它 |
| `recycle-pinned` | SidebarHome › Sidebar | `recycle_pinned` | registry.rs:1235 | sidebar | 隐藏: 没有代码读它 |
| `home-shown` | SidebarHome › Sidebar | `home_hidden` | registry.rs:1246 | 设置区 | 显示 (本区接好) |
| `home-favorites` | SidebarHome › Sidebar | `home_hidden` | registry.rs:1253 | 设置区 | 显示 (本区接好) |
| `home-drives` | SidebarHome › Sidebar | `home_hidden` | registry.rs:1262 | 设置区 | 显示 (本区接好) |
| `home-network` | SidebarHome › Sidebar | `home_hidden` | registry.rs:1271 | 设置区 | 显示 (本区接好) |
| `home-recent-files` | SidebarHome › Sidebar | `home_recent_files` | registry.rs:1280 | 设置区 | 显示 (本区接好) |
| `drag-default` | FileOps › Copy | `drag_default` | registry.rs:1290 | menu-ops | 隐藏: 没有代码读它 |
| `queue-same-drive` | FileOps › Copy | `queue_same_drive` | registry.rs:1310 | menu-ops | 隐藏: 没有代码读它 |
| `verify-copies` | FileOps › Copy | `verify_copies` | registry.rs:1317 | menu-ops | 隐藏: 没有代码读它 |
| `confirm-recycle` | FileOps › Delete | `confirm_recycle` | registry.rs:1334 | menu-ops | **已接**, 显示 |
| `warn-extension` | FileOps › Delete | `warn_extension_change` | registry.rs:1342 | menu-ops | **已接**, 显示 |
| `search-default` | Search › SearchTop | `search_default` | registry.rs:1359 | pathbar | 隐藏: 没有代码读它 |
| `search-history` | Search › Ranking | `search_history` | registry.rs:1418 | pathbar | 隐藏: 没有代码读它 |
| `remember-folders` | Search › Ranking | `remember_folders` | registry.rs:1426 | 设置区 | 显示 (本区接好) |
| `remember-commands` | Search › Ranking | `remember_commands` | registry.rs:1435 | 设置区 | 显示 (本区接好) |
| `expand-more-options` | ContextMenu › Menu | `expand_more_options` | registry.rs:1445 | menu-ops | 隐藏: 没有代码读它 |
| `copy-path-style` | ContextMenu › Menu | `copy_path_style` | registry.rs:1455 | menu-ops | 隐藏: 没有代码读它 |
| `menu-order` | ContextMenu › Menu | `menu_layout` | registry.rs:1468 | menu-ops | 隐藏: 没有代码读它 |
| `own-commands` | ContextMenu › OwnCommands | `commands` | registry.rs:1476 | 设置区 | 显示 (本区接好) |
| `context-menu` | ContextMenu › OpenWith | `open_with_extra` | registry.rs:1484 | menu-ops | 隐藏: 没有代码读它 |
| `shortcuts` | Shortcuts › Keys | `shortcuts` | registry.rs:1491 | 设置区 | 显示 (本区接好) |
| `takeover` | Integration › WindowsShell | `open_folders_in_arke` | registry.rs:1506 | menu-ops | 隐藏: 没有代码读它 |
| `external-preview` | Integration › Programs | `external_preview` | registry.rs:1536 | preview | 隐藏: 没有代码读它 |
| `external-copy` | Integration › Programs | `external_copy` | registry.rs:1558 | menu-ops | 隐藏: 没有代码读它 |
| `about-header` | About › AboutHead | `-` | registry.rs:1566 | 设置区 | 显示 (本区接好) |
| `setup-guide` | About › AboutRows | `-` | registry.rs:1593 | 设置区 | 显示 (本区接好) |
| `report` | About › AboutRows | `-` | registry.rs:1599 | 设置区 | 显示 (本区接好) |
| `settings-file` | About › AboutAdvanced | `-` | registry.rs:1613 | 设置区 | 显示 (本区接好) |

## 4. 启动与新标签页 (用户自有)

| # | 行为 | Arke | 之前 | #69 |
|---|---|---|---|---|
| H1 | 没指定文件夹、没有可恢复的会话时第一个标签 | settings.rs:1573 start_location 默认 `home` (用户文件夹) | C++ 已是家目录 (PickerFlow.cpp Picker::start → QDir::homePath) | 不变; 截图 browse-start 证明 |
| H2 | 首次运行欢迎页关闭后 | welcome.rs:5-12: 那个标签变成主页 | `win.page = "home"` (Main.qml) | **用户自有**: 留在那个标签的文件夹 = 家目录 (Main.qml WelcomeDialog.onClosed) |
| H3 | 新标签页 (Ctrl+T、标签栏 "+") | settings.rs:1511 new_tab 默认 `go_to_folder` (转到文件夹框); "+" 与 Ctrl+T 同 (palette_overlay.rs:57-77) | Ctrl+T 开 "转到文件夹" 框; "+" 开当前文件夹 | **用户自有**: new_tab 默认 `folder`, `new_tab_folder` 为空 = 家目录 (SettingsStore.cpp, Main.qml newTabAsSet); "+" 也按这个设置走 (WindowFrame.newTabOn); 设置 › 标签页与窗口 仍可改回 Arke 的 "转到文件夹" 等 |
| H4 | 欢迎页的 "Windows 文件资源管理器" / "Finder" 预设 | onboarding.rs:81-97, :129-145 设 new_tab = home, start_location = home_page | 照搬 | **用户自有**: 两项从预设里去掉, 预设不会把新标签或新窗口变成主页 (Prefs.cpp presetTable) |
| H5 | 主页从哪进 | 侧栏 "主页" 行 → events.rs:263 OpenHome → home_page.rs:238 | 侧栏 "主页" 接到 `recent:///` (docs/arke-parity/sidebar.md S9 的临时做法) | **已改**: 侧栏 "主页" 打开主页页面 (Main.qml onHomeRequested); go_home 命令不变 |
| H6 | 已有 settings.json 里 `new_tab: "home"` (旧欢迎页预设写入) | onboarding.rs:81-97 (预设写 new_tab = home) | 新标签页打开主页 | **用户自有**: 启动时一次性迁移为 `folder` + `new_tab_folder` 空 (= 家目录) 并写回; 文件分不出是预设还是本人选的, 一律迁移, 设置里可再改 (Prefs.cpp Prefs::Prefs; tst_homesettings newTabHomeMigrates) |
| H7 | 会话恢复到旧的 "主页" 标签 (`recent:///`, #61 侧栏主页的临时做法) | — | 恢复为最近文件标签 | **用户自有**: 恢复为家目录 (PanesController.cpp restore) |
