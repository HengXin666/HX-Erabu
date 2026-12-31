# 文件管理器的 "含压缩包" 标记 (ArchiveMarker)

`src/core/archive/ArchiveEngine.h`, 实现 `src/core/archive/Marker.cpp`。给文件列表/网格在图标上加一个小角标:
"这个视频/图片/改名文件里其实是压缩包"。界面只订阅信号, 列表永远不等它。

## 用法

```cpp
auto *marker = new erabu::archive::ArchiveMarker(this);      // 一个视图一个, 或全局一个
connect(marker, &ArchiveMarker::marked, this, [&](const QList<ArchiveMark> &marks) {
    for (const ArchiveMark &m : marks)
        model->setArchiveBadge(m.path, m);                    // m.format / m.disguise / m.carrierMime / m.description
});
marker->request(visibleFiles);   // 进入目录或滚动后, 可见的文件 (重复/已缓存的自动跳过)
marker->clearQueue();            // 换目录: 丢掉还没查的
if (auto m = marker->cached(path)) ...   // 同步查缓存 (一次 stat, 不读文件); nullopt = 还没查或文件变了
```

- `marked(QList<ArchiveMark>)`: 分批 (最多约 10 批/秒), 只含 "确实藏了包" 的文件; 已缓存的命中也走这个信号。
- `idle()`: 请求的文件都查完了 (含缓存命中)。
- `pending()`: 队列里剩几个 (含正在查的那个)。
- `setScanBudget(bytes)`: 每个载体区域 (mp4 盒, 视频之后的数据, png 块 ...) 最多扫多少字节, 默认 1 MiB。
  头魔数、Apate 尾巴、zip 尾部目录、容器结构这些检查与文件大小无关, 总是做。

## 规则

- 跳过: 目录、小于 64 字节的文件、名字已经说明是压缩包的 (`guessFromName` 认得: .zip/.7z/.rar/.part1.rar/.001 ...),
  这些的图标按名字来。
- 每个文件做一次有上限的 Quick 探测 (`detectImpl(path, {Quick, volumes=false}, budget)`): 不找兄弟分卷, 不做全文件扫描,
  不做 zip 伪加密校验; 4 GB 视频也只读几十 KiB 到 1 MiB 级。
- 只标 `disguise != None` 的: 改了扩展名、接在视频/图片后、Apate、容器内藏、混淆、头被改过。
  `ArchiveMark::volume` = 名字像分卷的一卷 (完整的卷组要等打开时 `detect()` 才知道)。
- 缓存键: 绝对路径 + 大小 + 修改时间; 最多 2 万条, 满了整体清空。文件变了 `cached()` 返回 nullopt, 下次 `request` 重查。
- 线程: 一个专用线程, `QThread::IdlePriority` + SCHED_IDLE/nice 19; 空闲时阻塞在条件变量上, 0 CPU, 没有定时器。
  析构时丢掉队列并等正在查的文件结束 (一个文件 < 几十 ms)。

## 打开时

标记只说 "有"; 用户打开/右键时照常 `detect(path)` (Quick, 会找兄弟分卷); Quick 没找到而用户坚持时用 `DetectJob`
(先 Quick, 再低优先级全文件流式扫描, `progress(done, total)`, `cancel()` 后 `finished` 的 `Detection::scanEnd < 文件大小`,
可用 `DetectOptions::scanFrom = scanEnd` 续扫)。
