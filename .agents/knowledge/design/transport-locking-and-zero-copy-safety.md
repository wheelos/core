# 传输层锁安全性、零拷贝竞争分析与优化方案

本文基于当前 `wheelos/core` 源码核查进程内（INTRA）、进程间（SHM）与跨主机（RTPS）三条传输链路的锁安全性与进程内零拷贝竞争边界，并对照业界主流中间件实践给出简洁、低侵入的优化建议。

## 1. 结论总览

| 传输层级 | 核心同步机制 | 安全性结论 | 关键风险点 |
|---|---|---|---|
| **进程内（INTRA）** | `base::AtomicRWLock` 保护 `ChannelChain`；`AtomicHashMap` 保护 `msg_listeners_` | 常规只读安全，**存在回调重入风险** | 持有 `ReadLockGuard` 期间直接调用用户回调；回调内动态增删同通道 listener 会死锁 |
| **进程间（SHM）** | 共享内存 `std::atomic<int32_t> lock_num_`；`ConditionNotifier` 无锁环形缓冲；`Segment` 管理映射 | 常规路径可用，**异常与扩容路径有隐患** | 进程崩溃导致 block 锁永久泄漏；`Recreate()`/`Remap()` 无跨进程互斥；`ConditionNotifier` 结构体非原子拷贝 |
| **跨主机（RTPS / Fast DDS）** | 序列化报文 + Fast DDS 内部同步 | **安全（无跨主机锁）** | 无共享内存与跨主机锁，收发双方通过序列化完全隔离 |

---

## 2. 分层源码核查

### 2.1 进程内（INTRA）

相关文件：
- `cyber/transport/transmitter/intra_transmitter.h`
- `cyber/transport/dispatcher/intra_dispatcher.h`
- `cyber/transport/dispatcher/dispatcher.h`

关键行为与风险：
- `IntraTransmitter::Transmit()` 直接将 `const std::shared_ptr<M>&` 传入 `IntraDispatcher::OnMessage()`，不拷贝消息。
- `ChannelChain::Run()` 在持有 `ReadLockGuard<base::AtomicRWLock>` 期间遍历并**直接执行用户回调**：
  - 若回调内部创建/销毁同通道 Reader（触发 `WriteLockGuard`），将导致**死锁**。
  - 若高并发回调持续持有读锁，动态拓扑变更的写锁可能产生**饥饿**。
- `AddListener` / `RemoveListener` 在 `ChannelChain` 与 `Dispatcher` 上分两步操作，存在短暂的视图不一致窗口（不至于崩溃，但需依赖析构前停止投递）。

### 2.2 进程间（SHM）

相关文件：
- `cyber/transport/transmitter/shm_transmitter.h`
- `cyber/transport/dispatcher/shm_dispatcher.h`
- `cyber/transport/dispatcher/shm_dispatcher.cc`
- `cyber/transport/shm/block.h`、`cyber/transport/shm/block.cc`
- `cyber/transport/shm/segment.cc`
- `cyber/transport/shm/condition_notifier.cc`

关键行为与风险：
1. **进程崩溃锁泄漏**：`Block::lock_num_` 是共享内存中的纯用户态 `std::atomic<int32_t>`（`-1` 写独占，`>0` 读计数），无 `PTHREAD_MUTEX_ROBUST` 或 PID/心跳租约回收。Writer 持 `-1` 或 Reader 持 `>0` 时若遭遇 `SIGKILL` / crash，对应 block 槽位会永久占用直至段清理重建。
2. **段扩容/重映射缺乏跨进程互斥**：`Segment::AcquireBlockToWrite()` 检测到 `msg_size > conf_.ceiling_msg_size()` 时调用 `Segment::Recreate()`，原地执行 `set_need_remap(true)` → `Reset()` → `Remove()` → `OpenOrCreate()`；并发读进程可能仍持有旧映射地址或旧 `Block` 指针，存在失效访问风险。
3. **`ConditionNotifier` 严格 C++ 内存模型隐患**：`Notify()` 写 `indicator_->infos[idx] = info` 后 release 写 `seqs[idx]`；`Listen()` 以 seqlock 方式二次校验 `seqs[idx]`。在 x86 TSO 下通常表现正常，但非原子结构体并发读写在严格 C++ 内存模型下仍属未定义行为，且在 ARM64 等弱内存序平台上风险更高。
4. **慢消费者保护已到位**：`Segment::GetNextWritableBlockIndex()` 使用有界重试（`block_num * 4`），槽位全满时返回失败并累加 `write_busy_count`，避免生产者死锁。
5. **零拷贝边界**：通用 SHM 仍是“发送端序列化到 SHM、接收端反序列化到新对象”；仅 `PodMessage` SHM 通过 `BorrowFromArray()` 携带 `release_guard` 直接借用共享内存块。

### 2.3 跨主机（RTPS / Fast DDS）

相关文件：
- `cyber/transport/transmitter/rtps_transmitter.h`
- `cyber/transport/dispatcher/rtps_dispatcher.h`

关键行为：
- 发送端执行 `SerializeToString()` 并通过 `publisher_->write()` 发送；接收端反序列化到各自独立对象/Arena。
- 不存在跨主机共享内存与跨主机锁竞争，并发安全完全由 Fast DDS 内部实现与用户回调自身保证。

---

## 3. 进程内零拷贝是否会触发数据竞争

`ChannelChain::Run()` 对**同消息类型**订阅者直接透传同一个 `std::shared_ptr<MessageT>`（仅异类型时才序列化为 `std::string` 再反序列化）。

**不会触发竞争的前提（安全契约）**：
- `std::shared_ptr` 引用计数本身是原子的，多线程并发拷贝/析构指针安全。
- Writer 调用 `Write(msg)` 后**不再修改 `*msg`**，且所有 Reader **严格只读**访问 `*msg`（不可变共享）。

**以下 3 类场景必然触发数据竞争 / UB**：
1. **Writer “写后复用”**：发送 `std::shared_ptr<M>` 后立即复用同一对象写入下一帧，与同进程 Reader 回调中的读取形成并发读写竞争。
2. **Reader 就地修改**：任一 Reader 通过 `const_cast`、`mutable_*()` 或改写 `PodMessage` 底层 buffer 原地修改数据，既引发竞争又污染同进程其他订阅者。
3. **消息对象挂载可变非线程安全状态**：业务侧在消息内部附带可变缓存/指针并在多线程回调中写入。

### 3.1 为什么“读时加锁”仍挡不住读后修改？

- `ChannelChain::rw_lock_` 保护的是**订阅者列表（handlers map）**，**并不保护消息对象本身（`*msg`）**。
- C++ 中 `const std::shared_ptr<M>&` 只保证指针引用本身不被重绑，**不阻止修改 `*msg`**（仍可调用 `set_*()`、`mutable_*()`、`Clear()` 等非 `const` 方法）。

防护分 3 层（成本由低到高）：
1. **编译期阻断（零运行时开销）**：新增 `Write(std::unique_ptr<M>)` 与 `std::shared_ptr<const M>` 回调重载，让发布端交出写权限、订阅端无法调用写方法。
2. **运行时兜底（不破既有接口）**：复用前强制检查 `msg.use_count() == 1`（否则 Copy-on-Write）；CI 运行 **TSan**；对 `PodMessage` / 共享内存只读端使用 **`mmap(..., PROT_READ)`** 硬件页保护。
3. **物理隔离（防 `const_cast` / 不可信插件）**：独立进程 + Iceoryx / `PROT_READ` 只读共享内存，或同进程按订阅者深拷贝副本。

### 3.2 API 兼容性影响：不要直接破坏现有公共签名

- 直接把现有 `const std::shared_ptr<M>&` 改为 `const std::shared_ptr<const M>&` 属于 **breaking change**：`cyber/component/component.h` 与 `Reader` 回调属于 `BUILD` 中 `wheelos_cyber_headers` 公开 SDK 契约，直接改动会导致所有现有 `Component::Proc` 与 `CreateReader` 回调编译失败（`std::function` 参数不匹配）。
- **零影响演进策略**：保留现有公共签名不变；先靠规范 + Code Review + TSan 守住只读契约；仅以**新增重载**形式引入 `Write(std::unique_ptr<M>)` 与可选的 `std::shared_ptr<const M>` 接口，让新模块与关键路径渐进迁移。

### 3.3 仅 1W1R 时 Reader“读完之后写”是否可行？

**技术上勉强可行，但工程上强烈不推荐依赖“1W1R 假设”：**
1. **1W1R 随时被打破**：只要线上或调试挂载 `cyber_recorder`、`cyber_monitor`、`cyber_channel echo` 或任意新节点，拓扑立刻变成 **1WNR**，原本看似正常的原地修改会瞬间退化为静默数据污染与并发竞争。
2. **Writer 可能仍持有引用**：若 Writer 保留了 `last_msg`、日志快照或异步发送队列，即便只有 1 个 Reader 仍会冲突。
3. **Reader 内部可能存在并发**：异步协程/`pending_queue` 或缓存 `shared_ptr` 给内部工作线程会引发自竞争。
4. **违背 SHM / Iceoryx 只读契约**：跨进程借用块规范上应只读，原地写可能触发只读页故障或破坏内存池语义。

**推荐决策矩阵**：

| 场景 | 推荐做法 |
|---|---|
| **常规消息（控制/定位/规划/状态）** | Reader **严格只读**；需修改再转发时直接 **Copy-then-Write**（`auto out = std::make_shared<M>(*in);`） |
| **大载荷（图像/点云/Tensor）** | 不要靠赌 1W1R 原地改输入，改为**输出端独占申请新块**（`Loan()` 输出 buffer → 计算写入 → `Publish()`），兼顾零拷贝高性能、不可变与 1WNR 安全 |
| **必须复用输入对象的极端场景** | 显式以 `if (msg.use_count() == 1)` 做 **Copy-on-Write** 守卫；一旦挂上监控/录制工具导致 `use_count() != 1`，自动回退为拷贝新对象再改 |

---

## 4. 业界成熟实践

| 机制/框架 | 业界做法 | 解决的核心问题 |
|---|---|---|
| **RCU / 不可变快照**（Linux / Abseil / 高并发总线） | 写端复制并原子替换只读 `shared_ptr<const HandlerList>`，读端取快照后**无锁执行回调** | 消除回调重入死锁、写锁饥饿与读路径锁竞争 |
| **所有权转移语义**（ROS 2 `std::unique_ptr` / `LoanedMessage`） | 发布接口接收 `std::unique_ptr<T>` 或借出句柄，发布后调用方不再持有可写指针 | 在**编译期**杜绝“写后复用”数据竞争 |
| **Broker/Daemon 托管共享内存**（Eclipse Iceoryx / RouDi） | 由独立守护进程 RouDi 集中管理 mempool、chunk 引用计数与进程存活监控，进程崩溃自动回收 chunk | 彻底解决用户态 SHM 进程崩溃锁泄漏与槽位卡死 |
| **代际不可变段（Epoch/Generation Segment）** | 扩容时新建 `segment_v{N+1}` 并通过原子元数据通知切换，旧段在引用计数归零后延迟回收，绝不原地 `Remove()` | 消除段扩容/重映射与并发读进程的竞态与悬垂地址 |
| **原子字打包 / `io_uring`/futex 通知** | 将通知槽位压缩为单/双字原子整型或使用 `std::atomic` 字段 + 显式 memory order（或 eventfd/futex） | 消除 seqlock 非原子结构体读写 UB，兼顾 ARM64 与低 CPU 占用的唤醒 |
| **跨主机 Zero-Copy 边界清晰化**（Zenoh / Fast DDS Data-Sharing） | 仅同机启用共享内存 Data-Sharing；跨主机始终走序列化传输；API 层对借用与拷贝显式区分 | 避免隐藏拷贝与跨进程/跨主机心智混淆 |

---

## 5. 适合本仓库的高效简洁优化方案（避免过度设计）

按投入产出比与侵入度排序：

### P0（极低成本、立竿见影）
1. **INTRA `ChannelChain` 改为快照无锁回调（RCU 风格）**
   - 在 `ChannelChain::Run()` 中持 `ReadLockGuard` 仅拷贝 `ListenerHandlerBasePtr`（或持 `std::shared_ptr<const HandlerMap>` 快照），**解锁后再执行 `handler->Run(...)`**。
   - 改动极小（几十行），彻底消除回调重入死锁与读锁长持有导致的写锁饥饿，且多核读扩展性更好。
2. **约定并守卫“发布后不可变”契约**
   - 在调试构建/单测中对 `IntraTransmitter::Transmit` 或对象池回收前断言 `msg.use_count() == 1`（或明确推荐 `LoanedMessage` / 每次 `make_shared`）。
3. **SHM 规避运行期扩容**
   - 通过配置按最大传感器帧预留 `ceiling_msg_size()`，避免运行期频繁触发 `Segment::Recreate()`；配合 `cyber_diag --check ipc` 巡检 `/dev/shm` 与 `write_busy_count`。

### P1（架构级收敛，不重复造轮子）
1. **大载荷 / 高可靠同机 IPC 优先收敛到仓库已接入的 Iceoryx（`PodMessage`）**
   - 仓库已内置 Iceoryx + RouDi 生命周期与 `PodMessage` 零拷贝路径，直接利用 RouDi 的进程崩溃回收能力，无需在自研 POSIX/SysV SHM 上重做一套复杂 robust-mutex/租约恢复系统。
2. **若需继续维护自研 SHM**
   - 将 `Segment::Recreate()` 改为 **generation-stamped 新段名**（旧段靠 `reference_counts` 自然释放，不原地 `Remove()`）。
   - 将 `ConditionNotifier` 的 `ReadableInfo` 写入/读取改为按 `uint64_t` 原子字（`memory_order_relaxed`/`release`/`acquire`）操作，消除严格内存模型与 ARM64 下的非原子结构体读写风险。

### P2（按需演进）
- 为 `IntraDispatcher` / `ShmDispatcher` 补充 **TSan/Clang CI** 下的高并发“回调内动态增删 listener + 多进程 SHM 异常退出恢复”回归用例。
- 在公共 API 层逐步推广只读回调签名（`std::shared_ptr<const M>`）或 `unique_ptr` 发布重载，从类型系统层面进一步杜绝写后复用与就地修改竞争。
