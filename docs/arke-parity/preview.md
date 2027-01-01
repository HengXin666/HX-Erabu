# 预览窗格 / 信息区 / 属性窗口 / Quick Look — Arke 对比表

Arke 源: `/workspace/work/erabu/arke` rev `df73254`。行号均指该版本。截图对照: `.github/assets/hero.webp` 右侧预览,
`.github/assets/quick-look.webp`。HX-Erabu 之前 = `origin/main` 1838139 (v0.4.0)。

结论列: **有** = 之前已有且一致; **缺→已补** = 本 PR 补上; **不一致→已改** = 之前有但与 Arke 不同, 本 PR 改成 Arke 的;
**不做** = 写明原因 (Windows 专属 / 属其它区域 / 依赖 Linux 上没有的东西); **保留** = 用户自有特性。

新文件 (逻辑与 UI 分开):

| 层 | 文件 | 说明 |
|---|---|---|
| 逻辑 (Qt Core, 单测) | `src/core/PreviewData.{h,cpp}` | 每种文件读什么、编码识别、EXIF、ffprobe / pdfinfo 解析、.gz、文件夹/压缩包列表、信息行、Quick Look 细节行、多选摘要、空间统计、SHA-256、只读 |
| 控制器 (QObject, 单测) | `src/app/PreviewController.{h,cpp}` | 选中项 → 80 ms 防抖 → 线程读 → 丢弃过期结果; 250 ms 后才显示骨架; 文件夹大小; PDF 翻页; 长文本续读 |
| 控制器 (QObject, 单测) | `src/app/PropertiesController.{h,cpp}` | 属性窗口: 事实、统计文件夹、停止、重命名、只读、SHA-256 |
| UI (QML, 可单独加载) | `qml/components/preview/PreviewPane.qml` | 预览窗格, 只接收 `path` / `selection` / `shown`, 以信号请求打开等 |
| | `qml/components/preview/PreviewBody.qml` | 各类型的内容绘制 (窗格与 Quick Look 共用) |
| | `qml/components/preview/InfoTable.qml` | 信息表 (标签+图标 / 值, 窄时上下排) |
| | `qml/components/preview/SelectionSummary.qml` | 多选摘要 |
| | `qml/components/preview/QuickLookWindow.qml` | Quick Look 卡片与按键 |
| | `qml/components/preview/PropertiesDialog.qml` | 属性窗口 (独立 Window, 可开多个) |
| 测试 | `src/app/tests/tst_preview.cpp` | 纯函数 (对照 Arke 自己的测试期望)、两个控制器、组件 offscreen 实例化与按键; `ERABU_SHOT_DIR` 出亮/暗截图 |

外观参数都在各组件顶部 `// looks` 的 property 里 (尺寸/颜色走 HX-UI Theme)。窗格的开关与位置归窗口骨架 (#47 window 区域),
`Main.qml` 只挂载组件并把信号接到已有动作 (`Picker.navigate/accept`, `FileActions.run("openWith/other" | "copyPath" | "properties")`)。

## 1. Arke 本区域文件逐个过

| Arke 文件 | 内容 | 结论 |
|---|---|---|
| crates/app/src/explorer/preview.rs (1375) | 常量、PreviewBody 各类型、翻页、saved_since、preview_target、Quick Look 开关、窗格边缘、多选摘要 | 逐项见 §2-§6 |
| explorer/preview/load.rs (1811) | 每种文件读什么 (load 734-827)、文件夹 198-215、压缩包 623-674、.gz 376-424、SVG、Markdown 图片、图片、PDF、视频帧、文本 849-895 | §3 |
| explorer/preview/pane.rs (2228) | 窗格标题/按钮 556-682、Info 684-981、内容 1085-1176、锁定 1178-1233、文件夹/压缩包列表 1235-1441、上下分界 1476-1563、信息折叠 1828-1922、图标 1997-2030 | §2 §4 |
| explorer/preview/quick_look.rs (1479) | 卡片 40-201、标题栏 450-548、细节行 551-605、底栏 609-718、打开 720-748、边缘调大小 752-835、提示 1432-1470 | §6 |
| explorer/preview/zoom.rs (1019) | Quick Look 图片缩放/平移、适应/实际大小、文档 Ctrl+滚轮缩放 | §6 |
| explorer/preview/text.rs (1400) | 虚拟化代码视图、行号、语法高亮、续读 | §3 |
| explorer/preview/select.rs (755) | 鼠标选文本、Ctrl+C / 右键复制、Ctrl+A | §3 §6 |
| explorer/preview/markdown.rs + markdown_view.rs (1133+729) | GitHub 式 Markdown 排版、同目录图片、链接 Ctrl+点击 | §3 |
| explorer/preview/office.rs (1749) + formats/src/office.rs (4176) | docx 文本 / xlsx 表格 / pptx 幻灯片 | §3 3.23 已补 (文字与表格; 样式/数字格式/列宽/合并单元格/幻灯片图形未做), §4 4.12, §6 6.21 |
| explorer/preview/pdf_pane.rs (521) | 窗格里多页 PDF 连续滚动 | §3 |
| explorer/preview/heights.rs (368) | 长文本/Markdown 只排屏幕上的行 | §3 |
| explorer/preview/folder_total.rs (174) | 文件夹总大小: 自动或点 "计算" | §4 |
| explorer/preview/video.rs (1328) | Quick Look 视频播放器 (K/F/←→/音量) | §6 不做 (见原因) |
| crates/app/src/video_host.rs (1107), crates/video/*, crates/video-host/* | 视频在独立进程 (Linux: GStreamer) 解码, 帧走共享内存环 | §6 不做; `--details`/`--thumbnail` 的 Linux 替身已用 ffprobe/ffmpeg 做 |
| crates/app/src/platform/linux/video.rs (170) | Linux 下读视频宿主共享的 NV12 帧环 | 不做 (同上) |
| crates/platform/src/linux/ffprobe.rs | 媒体细节 | §4 已移植 |
| crates/platform/src/linux/pdf.rs | pdfinfo / pdftoppm 渲染 PDF 页 | §3 已移植 |
| crates/platform/src/linux/thumbnailer.rs | 桌面缩略图缓存/缩略器 | 复用 HX-Erabu `ThumbnailCache` (读缓存); 调桌面缩略器生成属列表区域 (#46), 这里用 ffmpeg 出帧 |
| crates/platform/src/linux/file_details.rs | 访问时间、磁盘大小、只读=写权限 | §7 已移植 |
| crates/formats/src/text.rs | 编码识别 | §3 已移植 |
| crates/formats/src/exif.rs | 拍摄信息 | §4 已移植 (JPEG/TIFF; RAW 机内预览不做) |
| crates/core/src/media_info.rs | 时长/比特率/帧率格式 | §4 已移植 |
| crates/core/src/dirsize.rs | 空间分类 Category | §7 已移植 (按 MIME 近似扩展名表) |
| crates/app/src/properties.rs + properties/*.rs (4366) | 属性窗口 | §7 |
| crates/app/src/media.rs (3422), media_budget.rs (666), media/chosen.rs, media/cloud.rs | 全应用缩略图/图标缓存、预算、收藏夹自选图标、云文件缩略图 | 不做: 属列表/侧栏区域 (HX-Erabu 已有 `ThumbProvider`/`ThemeIconProvider`), 云占位文件是 Windows |
| crates/app/src/caption.rs (198) | Windows 最大化时标题栏按钮贴边 | 不做: Windows 专属, 也不属本区域 |
| crates/app/src/quick_access.rs (293) | Windows 资源管理器 "快速访问" 同步到收藏 | 不做: Windows 专属, 属侧栏 (与 Quick Look 无关, 仅名字相近) |
| crates/app/src/commands.rs 453-458, 520-525, 612-617 | toggle_preview_details (无默认键)、properties Alt+Enter、quick_look Space / Shift+Space | §2 §6 §7 |
| crates/app/src/explorer/selection.rs 259-305, 414-421, 489-510, 558-611 | Quick Look 下的方向键、Ctrl+A、Space、Esc | §6 |
| crates/app/locales/browse.yml | preview.* / props.* 文案 (zh-CN 照搬) | 全部标签用 Arke 的 zh-CN |

## 2. 预览窗格

| # | Arke 元素 / 交互 | Arke 文件:行号 | HX-Erabu 之前 | 本 PR |
|---|---|---|---|---|
| 2.1 | 预览哪个: 光标项若已选中则它, 否则唯一选中项; 什么都没选 → 不预览 | explorer/preview.rs:446-477 preview_target | 不一致: 一律 `currentEntry` (Main.qml:20, 313-318) | 已改: Main.qml `PreviewPane.path` 按此规则 |
| 2.2 | 什么都没选: "选择要预览的项目" | pane.rs:1565-1580 | 不一致: "选中文件查看预览" (Preview.qml:51-57) | 已改 (PreviewPane.qml) |
| 2.3 | 光标停 80 ms 再读 (按住方向键不逐行读) | preview.rs:105 PREVIEW_DELAY | 缺 (同步读) | 已补 PreviewController m_timer |
| 2.4 | 250 ms 内读完不画骨架; 之后骨架脉动 1200 ms | preview.rs:109-111, pane.rs:2102 | 缺 | 已补 (m_grace, PreviewBody 脉动) |
| 2.5 | 过期结果丢弃 (快速移动) | preview.rs 文件头 38-40, load.rs 980 show | 缺 | 已补 (generation + cancel, 单测 controllerReadsAndDropsStaleReads) |
| 2.6 | 同名文件被再次保存 → 重新读 (只比大小/修改时间) | preview.rs:379-387 saved_since, load.rs:980-1000 | 缺 | 已补 (setPath 同路径时比较) |
| 2.7 | 窗格隐藏时不读, 关掉即释放图片 | pane.rs:239-256 clear/forget | 缺 (隐藏的 Preview 仍绑定) | 已补 (`active` / `shown`) |
| 2.8 | 上方内容框 + 下方标题与 Info | pane.rs:1565-1826 preview_column | 有 (简化) | 已改为 Arke 结构 |
| 2.9 | 内容框与详情之间的分界可拖动, 双击复位, 保存比例 | pane.rs:1476-1563 | 缺 | 已补拖动/双击; **保存到设置未做** (HX-Erabu 无设置存储接口, 归 window/settings 区域) |
| 2.10 | 标题行: 图标 (快捷方式/链接用它自己的) + 名称 (粗, 可换行) | pane.rs:556-612 | 有 (无图标) | 已补图标 |
| 2.11 | 安静按钮: 打开 / 打开方式… (非文件夹) / 复制路径 / 属性 | pane.rs:615-682 | 缺 | 已补 (pane-open / pane-open-with / pane-copy-path / pane-properties) |
| 2.12 | "信息" 标题 + 显示/隐藏详细信息 (#180) | pane.rs:1828-1922, commands.rs:453-458 (无默认键) | 缺 | 已补折叠; 折叠状态**不持久化** (同 2.9) |
| 2.13 | 多选 → 摘要 | preview.rs:1141-1150 side_preview | 缺 | 已补 SelectionSummary |
| 2.14 | 窗格宽度拖动/双击自动宽、保存 | preview.rs:971-1090 | 缺 | 不做: 窗格摆放与宽度归窗口骨架 agent (#47 window) |
| 2.15 | Quick Look 打开时窗格留位不重排 | preview.rs:1124-1139 | — | 随组件: Quick Look 是覆盖层, 列表不重排 |
| 2.16 | 分屏共享预览 | preview.rs:179-206 hosts_shared_preview | — | 不做: 分屏归 window 区域; 本组件可被任一侧复用 |
| 2.17 | 外部预览程序 (QuickLook.exe 等) | preview.rs:402-440, 792-895 external | 缺 | 不做: Windows 的 QuickLook/Seer 集成 (external.rs), Linux 无对应 |

## 3. 各类型预览

| # | 类型 | Arke 文件:行号 | HX-Erabu 之前 | 本 PR |
|---|---|---|---|---|
| 3.1 | 图片: 后台解码, 长边 ≤1600, EXIF 方向 | preview.rs:113, load.rs:775-788 | 部分 (sourceSize 按框, Preview.qml:23-31) | 已改: PreviewBody `sourceSize` 封顶 1600, autoTransform; 尺寸经 QImageReader (转向后) |
| 3.2 | SVG 用自带渲染, 无像素尺寸 | load.rs:227-371, 573-583 | 有 (Qt svg) | 已补: SVG 不显示 "尺寸" |
| 3.3 | Arke 解不了的图片 → 系统缩略图 | load.rs:503-545 | 缺 | 已补: Qt 不能解码时用 freedesktop 缩略图缓存 |
| 3.4 | 相机 RAW 机内预览 / 设计文件缩略图 | load.rs:763-778 | 缺 | 不做: RAW/PSD 解析器需新依赖; 有缓存缩略图时走 3.3 |
| 3.5 | 文本/代码: 头 64 KB, 编码识别 (BOM, 无 BOM UTF-16, UTF-8, 残尾, 少量坏字节仍 UTF-8, 旧代码页), 二进制不显示 | preview.rs:115, load.rs:849-895, formats/src/text.rs:37-181 | 不一致: 仅 Quick Look, UTF-8/本地码 (ArchiveBrowser::readText) | 已移植 `decodeText` (单测 decodesText 用 Arke 测试的同类输入); 旧代码页用 HX-Erabu 的 CP932/GB18030/BIG5 统计猜测 (Arke 在 Linux 上的 "系统 ANSI" 即 UTF-8, 会乱码) |
| 3.6 | 未知类型须整段像文本才当文本 | load.rs:863-870 | 缺 | 已补 |
| 3.7 | 行号 | text.rs code_view | 缺 | 已补 (HX-UI CodeEditor 只读) |
| 3.8 | 语法高亮 | text.rs, arke_core::highlight | 缺 | **不做**: HX-UI CodeEditor 不着色, 需在 HX-UI-Qt 先加高亮组件 (AGENTS.md: 缺的组件先进 HX-UI-Qt) |
| 3.9 | 滚到头后续读余下部分 | text.rs, load.rs:877-885 | 缺 | 已补 `readMore` (滚近末尾每次多读 4 MB) |
| 3.10 | 只排屏幕上的行 (百万行日志) | heights.rs, text.rs | 缺 | 不做: QML TextArea 整段排版; 续读按块加, 上限随滚动增长 |
| 3.11 | 文本可选中、Ctrl+C、右键复制; Quick Look 里 Ctrl+A 全选文本 | select.rs, selection.rs:489-510 | 缺 | 已补 (TextArea/TextEdit 自带选择+复制; QL Ctrl+A) |
| 3.12 | Markdown: GitHub 式排版 (标题线、任务列表、表格、引用), 同目录图片, 链接 Ctrl+点击 | markdown.rs, markdown_view.rs, load.rs:426-472 | 缺 | 已补: Qt `MarkdownText` + `baseUrl` (同目录图片), 链接点击打开; 标题下划线等细节样式随 Qt 默认 |
| 3.13 | 大 Markdown 超 64 KB 走文本 | load.rs:877 | 缺 | 已补 |
| 3.14 | PDF: 渲染首页, 页数; Linux 用 pdfinfo + pdftoppm | load.rs:789-796, platform/src/linux/pdf.rs:28-187 | 缺 | 已移植 `parsePdfInfo` / `fitPage` / `renderPdfPage` (单测 readsPdfInfo); 没装 poppler → 说明原因 |
| 3.15 | 窗格里多页 PDF 连续滚动 | pdf_pane.rs | 缺 | **不做**(本 PR): 需按需渲染各页的列表; 窗格显示首页, Quick Look 可翻页 |
| 3.16 | 纯 .gz: 内含文件名、原始大小, 小文本则显示内容 | load.rs:373-424 | 缺 | 已补 `inspectGzip` (头 FNAME、尾 ISIZE、最多 64 KB 解压) 单测 readsGzip |
| 3.17 | 压缩包: 不解压列目录 (≤300 项), 树序, "N 个文件、M 个文件夹 · 解压后 X", "(仅读取了开头部分)" | preview.rs:119, load.rs:217-225, 623-674, pane.rs:1338-1441, 2052-2064 | 缺 | 已补 (archive engine `detect`+`list`, 补出隐含目录) 单测 listsArchives |
| 3.18 | 读不出的压缩包显示原因 | pane.rs:1153-1165 | 缺 | 已补 Unreadable |
| 3.19 | 需要密码: "需要密码才能查看此文件" + "输入密码" 按钮, 看文件不会自动弹问 | preview.rs:250-252, pane.rs:1178-1224 | 缺 | 已补 Locked; 按钮打开该压缩包 (HX-Erabu 的输入密码流程在打开时问) |
| 3.20 | 压缩包内文件的预览: 需要时解到缓存 (≤512 MB) | load.rs:676-731 | 有 (Quick Look: ArchiveBrowser::preview ≤64 MB) | Quick Look 沿用; 窗格对包内项显示列表行的信息 (fallback) |
| 3.21 | 文件夹: 文件夹在前、自然序, 不含隐藏 (随 Ctrl+H), ≤500 项, "还有 N 项", 空文件夹 "此文件夹为空", 点一行进入 | preview.rs:117, load.rs:196-215, pane.rs:1235-1336 | 缺 | 已补 (单测 listsFolders) |
| 3.22 | 视频/音频: 一帧 / 封面 (桌面缩略器, 十分之一处) | load.rs:800-807, video-host/src/thumbnail.rs | 部分 (缓存缩略图) | 已补: 缓存缩略图, 否则 `ffmpeg` 取十分之一处一帧 / 封面 |
| 3.23 | Office (docx/xlsx/pptx) | app/preview/office.rs; formats/src/office.rs:770 read_document, :2357 read_workbook, :2653 read_presentation | 缺 | **缺→已补**: `src/core/OfficePreview.{h,cpp}` 读 docx 段落/标题/列表/表格/分页/图片占位, xlsx 工作表单元格 (共享字符串/内联/布尔, 隐藏表跳过) + 表签切换, pptx 按 sldIdLst 顺序的幻灯片标题与分级文字 (有缩略图则首张用它); UI `qml/components/preview/OfficeView.qml` (窗格 + Quick Look, 幻灯片 PgUp/PgDn 翻页)。**未做**: 段落/单元格样式 (颜色、字体、填充)、数字格式 (formats/office.rs:1239-1510 builtin/自定义格式, 单元格按原值显示)、列宽 (按最宽文字估算, 不读 `<cols>`)、合并单元格 (:1062 parse_merges)、幻灯片只画文字 (不画形状/图片/版式) |
| 3.24 | 程序自己的图标 (exe/快捷方式) | pane.rs:1049-1083 own_icon | — | 不做: Windows 的 PE 图标; Linux 用 MIME 图标 |
| 3.25 | 云端占位文件不下载 | preview.rs:246 Cloud, pane.rs:1136-1152 | — | 不做: OneDrive 占位是 Windows |
| 3.26 | 其它: 大图标 + 信息 | pane.rs:1169-1174 | 有 (Preview.qml:32) | 已改尺寸 (nothing_icon_size) |

## 4. 信息字段 (窗格 Info, 顺序照 Arke)

| # | 行 | Arke 文件:行号 | HX-Erabu 之前 | 本 PR |
|---|---|---|---|---|
| 4.1 | 类型 (type_label) | pane.rs:904 | 有 (显示 MIME 名) | 已改: MIME 的说明文字, 文件夹 "文件夹" |
| 4.2 | 标签 | pane.rs:905-907 | — | 不做: HX-Erabu 没有标签功能 (tags 另一区域) |
| 4.3 | 大小; 文件夹: 计算中… / "计算" 链接 / 总大小 | pane.rs:875-896, 860-873, folder_total.rs | 部分 (仅文件) | 已补; `totalsOnRequest` 默认 true (Arke "计算文件夹大小" 关时的行为; HX-Erabu 没有该设置) |
| 4.4 | 尺寸 (只对图片本身的像素, SVG/视频帧不算) | pane.rs:913-923, load.rs:573-583 | 缺 | 已补 |
| 4.5 | 拍摄时间 / 相机 / 镜头 / 曝光 | pane.rs:924-934, formats/src/exif.rs:293-345 | 缺 | 已移植 EXIF (单测 readsExif) |
| 4.6 | 视频/音频: 尺寸 / 时长 / 比特率 / 帧速率 (ffprobe, 转向后的尺寸) | pane.rs:1964-1979, platform/src/linux/ffprobe.rs:24-151, core/src/media_info.rs:79-109 | 缺 | 已移植 (单测 readsMedia, 期望值取自 Arke 测试) |
| 4.7 | 文件说明 / 版本 / 公司 | pane.rs:1983-1995 | — | 不做: Windows PE 版本资源 |
| 4.8 | 内含文件 / 原始大小 (.gz) | pane.rs:941-951 | 缺 | 已补 |
| 4.9 | 编码 | pane.rs:952-959 | 缺 | 已补 |
| 4.10 | 创建日期 / 修改日期 (长格式) | pane.rs:961-966 | 部分 (仅修改时间) | 已补创建日期 (statx birth) |
| 4.11 | 页数 (PDF) | pane.rs:967-972 | 缺 | 已补 |
| 4.12 | 工作表 / 幻灯片数 | app/preview/office.rs:217 details | 缺 | **缺→已补**: 信息区 "工作表" / "幻灯片" 行与 Quick Look 细节 (PreviewData.cpp infoRows / lookDetails) |
| 4.13 | 位置 (文件夹路径, 在分隔符处换行; 搜索结果里可点 "打开文件所在的位置") | pane.rs:973-979, 744-756, 1959-1962 | 有 (Preview.qml:48) | 已改: 值为所在文件夹、可换行、`searchMode` 时可点 |
| 4.14 | 每行前的小图标 (一行一个, 不重复) | pane.rs:1997-2030 | 缺 | 已补 (Lucide 最近似图标, detailIcon) |
| 4.15 | 窄时标签换到值上方 | pane.rs:813-858 detail_columns | 缺 | 已补 InfoTable.stacked |
| 4.16 | 用户特性: 伪装压缩包说明行 | — (HX-Erabu 自有) | 有 (归档引擎) | 保留并加入: "伪装" 行显示 Detection::description |

## 5. 多选摘要

| # | 元素 | Arke 文件:行号 | 之前 | 本 PR |
|---|---|---|---|---|
| 5.1 | "已选择 N 项" 标题 | preview.rs:1179-1184 | 缺 | 已补 |
| 5.2 | "N 个文件、M 个文件夹" (只有一种时不写 0) | preview.rs:1209-1218 | 缺 | 已补 |
| 5.3 | 总大小 (+ "（不含 N 个文件夹）") | preview.rs:1197-1204 | 缺 | 已补 (文件夹不递归统计, 同 Arke 未知时) |
| 5.4 | 修改日期范围 "A 至 B", 同分钟只一个 | preview.rs:1155-1168 | 缺 | 已补 |
| 5.5 | 按类型 (前 6 种, 其余 "其他类型 N 项") | preview.rs:1219-1262, 1265 | 缺 | 已补 (单测 summarizesSelections) |
| 5.6 | 长列表后台统计 "正在计算…" | preview.rs:1186-1194 | — | 不需要: stat 只做选中项 |

## 6. Quick Look

| # | 元素 / 键 | Arke 文件:行号 | HX-Erabu 之前 | 本 PR |
|---|---|---|---|---|
| 6.1 | Space / Shift+Space 打开与关闭 (按住连发不算) | commands.rs:612-617, selection.rs:558-582, preview.rs:896-928 | 部分 (Space 开, HX-UI PreviewOverlay) | 已改: QuickLookWindow; 卡片里 Space 关 |
| 6.2 | Esc 关 (先退出视频全屏) | selection.rs:584-611 | 有 | 有 |
| 6.3 | 卡片盖在变暗的窗口上, 占窗口 0.88, 点暗处关 | quick_look.rs:40-201, 1472 LOOK_SHARE | 部分 (固定 880×620) | 已改 |
| 6.4 | 拖四边调大小 (居中, 两倍位移), 双击复位, 保存 | quick_look.rs:752-835 | 缺 | 已补拖动/双击; **不保存** (同 2.9) |
| 6.5 | 淡出 | preview.rs:896-928 (motion::Leaving) | 有 (HX-UI) | 有 |
| 6.6 | 标题栏: 图标 / 名称 (悬停全名) / 细节行 | quick_look.rs:450-489 | 部分 (名称+大小) | 已改 |
| 6.7 | 细节行: 类型 · 大小 · 尺寸/时长 · 页数/编码 · 修改时间; 文件夹: N 个项目 · 总大小; 压缩包摘要 | quick_look.rs:551-605 | 缺 | 已移植 `lookMeta` |
| 6.8 | 打开按钮 (文件夹进入, 文件默认程序), Quick Look 随之关 | quick_look.rs:496-500, 734-748 | 有 (PreviewOverlay 打开) | 已改 (文件夹也可) |
| 6.9 | 打开方式… (Ctrl+Shift+Enter), 非文件夹 | quick_look.rs:501-517, 720-732 | 缺 | 已补 |
| 6.10 | 搜索结果里 "打开文件所在的位置" | quick_look.rs:518-531 | 缺 | 已补 (`searchMode`) |
| 6.11 | 分隔线 + 关闭 (Esc) | quick_look.rs:532-546 | 有 | 有 |
| 6.12 | 底栏提示: ←→↑↓ 上一个/下一个; PgUp PgDn (PDF 多页时, 纵向列表里 ←→ 也翻页) 翻页; Enter 打开; Esc 关闭; 窄于 640 隐藏 | quick_look.rs:609-672, 1432-1470 | 缺 | 已补 (K 播放/← → 快进/F 全屏 三项随视频不做) |
| 6.13 | 位置 "14 / 16" + 上一个 (↑) / 下一个 (↓) 按钮, 两端禁用 | quick_look.rs:673-716 | 部分 (PreviewOverlay 前后, 无位置) | 已改 |
| 6.14 | ← →: 纵向列表里先翻 PDF 页, 再到上/下一个; 图标视图里逐个 | selection.rs:259-305 | 缺 | 已补 |
| 6.15 | ↑ ↓: Quick Look 开着时在图标视图也逐个 (不跳行) | selection.rs:405-421 vertical_step | 缺 | 已补 |
| 6.16 | PgUp/PgDn/Home/End 翻 PDF 页, 否则移动光标 | selection.rs (page step), preview.rs:740-744 | 缺 | 已补 (`jumpRequested`) |
| 6.17 | Enter 打开 | quick_look.rs:1459 | 缺 | 已补 |
| 6.18 | 卡片跟随光标 | pane.rs:8 PreviewEvent::Step, preview.rs:660-676 | 缺 | 已补 (Main.qml lookFollow) |
| 6.19 | 图片: 适应窗口, 滚轮缩放, 拖动平移, 单击/芯片切换适应↔实际大小, 缩放芯片 "适应窗口 · 45%" | zoom.rs, quick_look.rs:398-447 | 部分 (仅适应) | 已补 (HX-UI ZoomPanView + 芯片) |
| 6.20 | Ctrl+= / Ctrl+- / Ctrl+0 | preview.rs:745-758 look_zoom_key | 缺 | 已补 (图片) |
| 6.21 | 文档缩放 Ctrl+滚轮, 100% 芯片 | quick_look.rs:230-270; zoom.rs:217-218 DOC_ZOOMS | 缺 | **缺→已补** (Office 部分): Quick Look 中 Office 文档 Ctrl+滚轮 / Ctrl+= Ctrl+- Ctrl+0 按 DOC_ZOOMS 缩放, 非 100% 时显示百分比芯片, 点回 100%。Markdown 部分仍随 Markdown 排版 (未做) |
| 6.22 | PDF 页药丸 "第 %1 页，共 %2 页" + 上一页/下一页, 滚轮到页边翻页 | quick_look.rs:272-396, 837-860 | 缺 | 已补药丸与按键; 滚轮翻页未做 |
| 6.23 | 最近渲染页缓存 (24 页 / 96 MB) | load.rs:34-133 | — | 不做: 每次翻页 pdftoppm 现渲, 老的 scratch 目录即删 |
| 6.24 | 视频播放 (K 播放暂停, ←→ ±5 s, F 全屏, 音量/静音, 进度条, 控件自动隐藏) | video.rs, video_host.rs, crates/video*, platform/linux/video.rs | 缺 | **不做**: CI 与 AppImage 的 Qt (install-qt-action 默认) 无 QtMultimedia, 又不能把 GStreamer 宿主带进来; 照 Arke Linux 无宿主时的行为显示首帧 + "无法在此播放该视频" |
| 6.25 | Ctrl+A 选 Quick Look 里的文本 | selection.rs:489-510 (#2450) | 缺 | 已补 |

## 7. 属性窗口

Arke 没有 "标签页", 是一页卡片; 照搬。

| # | 元素 | Arke 文件:行号 | HX-Erabu 之前 | 本 PR |
|---|---|---|---|---|
| 7.1 | Alt+Enter / 菜单 "属性" 打开; 独立窗口, 可开多个 | commands.rs:520-525, properties/window.rs:33-102 | 不一致: 窗口内 Dialog, 一次一个 (FileUi.qml:265-300) | 已改 PropertiesDialog (Window, 每次新建) |
| 7.2 | 标题 "X 属性" / "N 个项目 属性" | properties/window.rs:194-203 | 缺 | 已补 |
| 7.3 | Esc / Ctrl+W 关; Tab / Shift+Tab 走控件 | properties.rs:88-96 | 部分 (Esc) | 已补 (Tab 为 Qt 默认) |
| 7.4 | 头部: 照片本身的图 (其它图标) 96 px | properties/view.rs:94-231, read.rs:134-175 | 部分 (图标名) | 已补 |
| 7.5 | 名称框: 就地重命名, Enter/离开生效, Esc 复原; 失败在框下 | properties/rename.rs, properties.rs:525-536 | 缺 | 已补 (扩展名变更确认与提权重命名不做: 归文件操作区域 #49 的 rename 流程) |
| 7.6 | 名称下的一两行: 类型 · 大小 (计数中 " …") · 尺寸 · 相机 · 包含; 多项 "N 个项目 · 大小"; 驱动器 "文件系统 · 已用 X，共 Y" | properties/facts.rs:77-128 | 缺 | 已补 |
| 7.7 | 快捷操作: 打开 / 在新标签页中打开 (文件夹) / 打开方式… (文件) / 复制路径 / 添加到收藏夹|从收藏夹移除 (文件夹) / 在文件夹中显示 (文件) | properties/view.rs:233-311 | 缺 | 已补; 收藏按钮由侧栏 #61 接上: `canFavorite: true`, `Sidebar.favoritePaths` / `Sidebar.setFavorite` (sidebar.md F15) |
| 7.8 | 常规: 位置 (可点, 打开所在文件夹并选中) | facts.rs:130-143, cards.rs:270-287 | 有 (不可点) | 已改 |
| 7.9 | 大小 "X（N 字节）", 计数中 " …" + 停止; 停止后 "X，至少" | facts.rs:46-57, 158-181, cards.rs:291-306 | 部分 (大小+字节) | 已补停止与 "至少" |
| 7.10 | 磁盘大小 | facts.rs:182-191, read.rs:177 on_disk_of, linux file_details.rs | 缺 | 已补 (st_blocks×512) |
| 7.11 | 包含 "N 个文件、M 个文件夹" | facts.rs:192-198 | 部分 (在大小行里) | 已改为独立行 |
| 7.12 | 尺寸 (图片) | facts.rs:199-206 | 缺 | 已补 |
| 7.13 | 文件说明/版本/公司 | facts.rs:207-213 | — | 不做: Windows |
| 7.14 | 驱动器: 已用 / 可用 / 容量 / 文件系统 | cards.rs:374-420 | 缺 | 已补 (挂载点根) |
| 7.15 | 打开方式 + "更改…" | cards.rs:422-463 | 缺 | 已补 (默认程序名; 更改 = 打开方式选择器) |
| 7.16 | 网络共享 | cards.rs:465-487 | — | 不做: Windows 共享 |
| 7.17 | 快捷方式目标 / 链接目标 | cards.rs:326-341 | 有 ("指向") | 已改文案 "链接目标" |
| 7.18 | 时间卡: 拍摄日期 / 创建日期 / 修改日期 / 访问日期 | facts.rs:214-233, cards.rs:489-497 | 有 (三项) | 已补拍摄日期、改为 Arke 顺序与文案 |
| 7.19 | 属性与安全: 只读 (三态), 隐藏, 应用到包含的项目 | cards.rs:578-612, linux file_details.rs:96-118 | 缺 (只显示权限串) | 已补; 只读 = 去掉全部写位 / 还给所有者写位 (照 Arke Linux); **隐藏在 Linux 上是名字前的点**, Arke Linux 的 set_attributes 对它不做事, 这里显示状态但禁用并提示 |
| 7.20 | 来自互联网 + 解除锁定 | cards.rs:613-628 | — | 不做: Windows Zone.Identifier |
| 7.21 | SHA-256: 计算 → 百分比 + 取消 → 两行十六进制 + 复制; 失败显示原因 | cards.rs:515-576, properties/hash.rs | 缺 | 已补 (单测 walksAndHashes / propertiesController) |
| 7.22 | 空间用在哪里: 分类条 + 图例 (代码与构建/视频/图片/文档/音频/压缩包/其他) + 最大的 3 个 | cards.rs:640-839, facts.rs:245-268, core/src/dirsize.rs:284-323 | 缺 | 已补; 分类按 MIME 近似 Arke 扩展名表 |
| 7.23 | 统计走搜索索引/文件表 | properties/count.rs | — | 不做: Windows MFT / Arke 索引; 这里是遍历 |
| 7.24 | 压缩包内项目的属性 (只读索引信息) | properties/archived.rs | 缺 | 不做(本 PR): 归压缩包区域 (#50), 包内项目此窗口显示 "不存在" 的路径 |
| 7.25 | 权限串 / 所有者 (HX-Erabu 原有) | — | 有 (FileUi.qml 旧 Dialog) | Arke 无此行, 按规矩不自创 → 去掉 |
| 7.26 | 页脚: 关闭 ("Windows 属性…" 仅 Windows) | properties/view.rs:352-404 | 有 | 有 |

## 8. 用户自有特性 (保留)

| # | 特性 | 做法 |
|---|---|---|
| 8.1 | 无视后缀 | `sniffMime`: 先按内容判 MIME, 只有内容说不出 (octet-stream / 泛 text) 时才看扩展名。改名成 .txt 的 PNG 按图片预览 (单测 ignoresTheName) |
| 8.2 | 伪装视频/图片里的压缩包 (图种、Apate、改名、容器盒) | `load()` 对非文本先做一次 Quick `archive::detect`, `disguise != None` 就按压缩包列目录, 并加 "伪装" 行 (单测 listsArchives 的 mp4+zip) |
| 8.3 | 压缩包内文件 Quick Look | 沿用 `Picker.archive.preview` 解到缓存后再看 |

## 9. 数字

- 行数: 143 = §1 Arke 文件逐个过 24 行 + §2-§8 元素/交互/键 119 行
- 之前已有且一致: 4 · 缺→已补 / 不一致→已改: 92 (其中 2.9 2.12 6.4 的持久化、6.22 的滚轮翻页、3.12 的细节样式、3.23 的 Office 样式/数字格式/列宽/合并单元格/幻灯片图形只做了一部分, 已在行内写明)
  · 不做 (写明原因): 18 · 去掉 (Arke 没有, 不自创): 1 (7.25) · 用户自有特性保留: 4
- 最大的缺口 (后续 PR): Office 样式/数字格式/列宽/合并单元格/幻灯片图形 (3.23 余下)、语法高亮 (3.8, 先进 HX-UI-Qt)、窗格多页 PDF (3.15)、视频播放 (6.24, 需
  QtMultimedia 或 GStreamer 宿主)、分界/卡片大小/折叠的持久化 (2.9 2.12 6.4, 需设置存储)
