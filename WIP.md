# WIP: HX-Erabu#11 e5 列目录挪到工作线程 (perf/async-core)

e5, 2026-12-31 01:2x (机主关机前收尾)。**未完成, 未验收**: 代码写完, erabucore + tst_foldermodel 在容器 (Qt 6.8.2, aarch64) 编译通过, `tst_foldermodel` 14/14 通过 (约 1 s)。其余单测 (tst_request 的 naturalCompare 用例等) 和 hx-erabu 全量构建没跑; 基准没跑。

## 完成到哪
- 数据形状 (`src/core/FolderListing.h` 文件头注释):
  - `Entry`: name, key (预计算自然排序 collation key), size, mtime (qint64 ms, 未 stat 为 kUnknownTime), isDir (d_type, 链接按目标), hidden, noise, statted。mime/图标/缩略图不在 Entry, 由 `FolderModel::data()` 对可见行惰性算并按路径缓存 (上限 4096)。
  - `Store` (某时刻全部条目, 发布后不可变), `View` (Store + 已过滤已排序的 uint32 行下标 + hidden 数), `Step` (Swap/Reset/Insert/Remove/Layout/Changed + 该步之后的 View), `Update` (session 代号, paramsSeq, base View 指针, steps, error, listed/loading/idle)。
  - 所有权: 工作线程 (`FolderWorker`, 每个 FolderModel 一条 QThread) 是唯一写者; GUI 线程只持有当前 `shared_ptr<const View>`, 按 steps 发模型信号; 被替换的 View 送回工作线程释放。session 不符的 Update 整体丢弃 (其 View 也送回工作线程释放)。
- `NaturalSort`: `naturalSortKey()` (逐字符 case fold, 数字段编码为 U+0030 + (去前导零长度+1) + 数字), `naturalCompare` 改为比 key 再比原名。与旧逐字符算法对 ASCII 数字完全一致; 非 ASCII 数字 (全角/阿拉伯数字) 与字母相比时次序可能不同。中文仍按码位, 不是拼音。
- `FolderWorker`: readdir 分块 (每轮 8 ms), 首批 256 条或 16 ms 发出, 之后每 50 ms 一批 (排序只排新块再 merge), 名字读完后 statx (AT_STATX_DONT_SYNC, 相对 dirfd) 填 size/mtime, 每 150 ms 一批; 排序/过滤在工作线程, 多次请求合并为一次; inotify (CREATE/DELETE/MOVED/ATTRIB/CLOSE_WRITE) 50 ms 合并后按名字单条 statx 做增删改, 溢出/目录自身删除/超过 2000 条变化时整目录重读并按名字 diff (重读期间界面保留旧行); recent:/// 监视 recent 文件所在目录。
- `planSteps`: 旧 View -> 新 View: 空->有 = Reset; 幸存行次序不变且 <=32 段 = 精确 remove/insert/dataChanged (inotify 增删改走这里, ListView currentIndex 自动跟随); 否则 = 尾部 insert/remove + `layoutChanged(VerticalSortHint)` (QQmlDelegateModel 对该 hint 只重绑现有委托, 不 reset, 保留滚动位置) —— 分批到达、切排序、切过滤走这里。
- `FolderModel`: API 与旧版兼容 (属性/角色/Q_INVOKABLE 名字都不变); 新增 `settled()` 信号, `isSettled()`, `pathOf(row)`。setter 立即返回, 行随后到。`static list()` 保留 (Bench.cpp 用), 返回新形状的 Entry。
- `tests/tst_foldermodel.cpp` 重写: 自然排序 key 对照旧算法 (固定例 + 3000 随机串, 含中文), 中文/数字排序, 过滤/排序/类型过滤 (glob+mime), 隐藏规则, 首批 = 256 且 loading 中, 过期 session 丢弃, 切排序不阻塞且只有一次 layoutChanged 无 reset, inotify 单行增删改/改名/突发, 目录被删, not-found/denied, reload 不 reset, planSteps 纯函数回放校验; 挂 QAbstractItemModelTester。

## 下一步
1. 全量构建并跑全部单测 (尤其 tst_request 的 naturalCompare, 以及 app 链接) (cmake 见 /workspace/work/erabu/BUILD-ENV.md; 在负载高的容器里用 `setsid nohup ninja ... &` 后台编译, 否则 110 s 超时会杀掉编译), 修编译错误与失败用例。
2. 跑 `hx-erabu bench --list` (e2 的基准) 1k/10k/100k 各 5 次, 与 e2-perf.md 基线对比; 注意新模型 sortBy 立即返回, 基准里 sort_*_ms 只是主线程阻塞, 要另测 "新顺序到位" (等 settled)。验收: 100k 首行 <=50 ms, 全量 <=800 ms, 打开/切排序主线程阻塞 <=16 ms, 离开 <=5 ms。
3. 在虚拟机里用真实 DetailList/ThumbnailGrid 验证 VerticalSortHint 路径不 reset、滚动位置保留。

## 已知问题 / 取舍
- 只跑过 tst_foldermodel; 有一条 QWARN "Trying to construct an instance of an invalid type, type id: 4097" (listsFiltersAndSorts, 疑为 QAbstractItemModelTester 打印 Role 枚举, 未查)。
- 每次发布复制一份 `std::vector<Entry>` (100k 约 7 MB, QString 只加引用计数); 加载期发布次数按 50/150 ms 节流。
- statx 单线程; 若 100k 全量 > 800 ms, 下一步是把 stat 分给 N 个线程。
- 重读 (reload/inotify 溢出) 期间, 排序/过滤作用在旧 Store 上, 新内容到齐后一次 diff。
- bulk 路径不迁移 QPersistentModelIndex (QML 视图不用); QML 侧 DetailList 的选中按行号, 切排序后要靠 indexOfName 按名字恢复 (QML 改动不在本任务范围)。
- FolderModel 析构会等工作线程处理完当前块 (<=8 ms); 网络盘上卡死的 statx 会让析构卡住 (远程挂载隔离是 P2)。
- `CompactRole`/`ThumbRole` 的缩略图存在性探测改到 data() 里对可见行做 (GUI 线程, 每行一次 MD5 + 最多 4 次 access, 有缓存)。
