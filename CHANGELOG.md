## 1.0.4

- 修改 cjpm.toml target 链接选项，完全开启 relro

## 1.0.3

- 安全与稳定性修复（对应 issues #76~#85 与 PR #19 评审意见）：
  - **release 包闪退**（issue #84）：Release 链接期符号裁剪导致 FFI 入口（lottiePlay/lottiePause/lottieStop/lottieTogglePause/lottieDestroy/lottieResizeFileCache/lottieResizeCache/LottieSetVisible/lottieContainsCache/lottieInitFileCache/LottieClearTmpResource 等）在发布 .so 中缺失，release 模式加载即闪退；已修复并对 arm64-v8a/x86_64 双架构导出表逐符号复核（`nm -D --defined-only` 全部在表）。
  - **dangling refId 崩溃**（issue #85）：图层引用不存在的资产 id 时，画刷未初始化即进入渲染；VBrush 默认零初始化 + ImageLayer 资源判空兜底。
  - **precomp 深链栈溢出**（PR #19 复审）：环检测 DFS 原为无深度上限的递归实现，恶意 JSON 构造数万级无环资产链即可爆栈；改为显式帧栈的迭代 DFS（与 processRepeaterObjects/updateStats 的 MAX_TRAVERSAL_DEPTH=256 防护口径统一收口），新增「深链非环 20000 级 + 深链入环」fuzz 用例（resfile/cuowu/33、34）。
  - **reload 播放崩溃**（issue #83）：渲染任务执行点补 `dataManager_/player` 判空（修复 SIGSEGV 空指针崩溃）；player 跨线程读写（Reload 写于 TaskPoolLocal 线程、渲染/控制读）统一改为 `GetPlayer()/SetPlayer()` 原子快照接口（`std::atomic_load/store`），消除判空-解引用窗口（TOCTOU）与 shared_ptr 并发读写的数据竞争（UB）。
  - **FileCache 并发删除竞态**：`Contain→Get` 两步非原子，窗口期内条目被 `RemoveFile`/淘汰删除时 `Get` 返回空，`GetFileData`/`RemoveFile` 补 `info` 判空，消除空指针解引用。
  - **zip 炸弹防护补多条目总预算**：预扫描除单条目 128MB 上限外，新增条目数上限（1024）与总解压预算（128MB），阻断大量中等条目写满磁盘的攻击面。
  - **renderToImage**：宽高统一整数化并限制单维度 [1, 8192]，位图分配、渲染 imageinfo、行跨度与返回 size 全部由同一组整数推导，修复非整数宽高（如 100.5×100）末行堆越界写与极值组合（1e10×1e-6）浮点转整 UB；拒绝负帧号；位图上限 256MiB（64M 像素）与仓颉侧一致。
  - **解析与缓存**（issue #79）：JSON/缓存读取统一 128MB 分配上限 + `new(std::nothrow)`，覆盖 FileCache::GetFileData、MemoryCache::ReadMemoryFromFileCache 与沙箱/网络路径；zip 条目在落盘解压前预扫描声明尺寸，超大条目（zip 炸弹）写盘前拒绝。
  - **文件句柄**：LoadJsonFromSandbox 分配失败路径补 `fclose`，修复反复触发导致 fd 耗尽。
  - **浮点入口防护**（issue #78）：`lottieSetSpeed`、`lottieSetFrameRate`、`lottieSetDirection`（并归一化为 ±1，消除大值 double→int UB）入口拒绝 NaN/Inf；`GoToAndPlay`/`SetFrameRate`/`SetSpeed` handler 层兜底。
  - **FFI 内存安全**（issue #77/#78）：仓颉侧 `renderToImage` 用 try/finally 保证任何退出路径释放原生位图；`toLottieDataConfig` 构造中途失败统一释放已分配 CString 后重抛。
  - **并发加固**（issue #81）：LottieManager/LottieManagerMap/controllerMap 全操作点互斥，锁外派发回调、锁外析构，Dispose 双重销毁窗口消除。
  - **缓存键白名单**（issue #82）：RemoveFile 仅放行 64 位小写十六进制缓存键，阻断 `../` 路径穿越。
- API 可见性收窄（破坏性变更说明详见 `lottie/CHANGELOG.md` Unreleased 段）：`animator`/`visible`/`runOnce`/`getPtr()`/`getAnimatorPtr()`/`lottieIdIsUpdate` 收窄为 internal；`AnimationConfig` 公共构造移除 `animator` 参数。

## 1.0.2

- 适配 DevEco Studio 6.1.1。
  - DevEco Studio 6.1.1 Release (6.1.1.280)
  - Cangjie Support Plugin 6.1.1.280
  - Cangjie Compiler: 1.1.3 (cjnative)
  - compatibility-sdk-6.1.1.280

## 1.0.1

- 适配仓颉 1.1.0。
  - DevEco Studio 6.0.0 Release(6.0.0.879)
  - Cangjie Support Plugin 6.0.0.879
  - Cangjie Compiler: 1.1.0 (cjnative)

## 1.0.0

- 支持通过沙箱路径方式加载动画
- 支持加载网络资源以URI路径方式加载动画
- 支持动画播放、暂停、销毁等功能
