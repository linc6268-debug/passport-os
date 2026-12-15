# BLE 技术参考（技术储备，不实现）

> 状态：资料归档，P5 阶段启用。本文不引入任何依赖、不写 BLE 代码。
> 目的：把"官方 demo 只支持不可连接广播"这一事实，转化为可执行的候选方案清单。
> 标注：【事实】已核实源码/文档；【评估】本项目判断；【待验证】需实测。

---

## 1. 现状与结论

【事实】FoloToy `main` @ `c1edee1` 的 `main/demo_ble.c`：

- 广播参数 `params.conn_mode = BLE_GAP_CONN_MODE_NON`（第 58 行），即**不可连接**；
- 仅调用 `ble_svc_gap_init()` / `ble_svc_gatt_init()`，**没有注册任何自定义 service/characteristic**；
- 无 SMP、无绑定、无 MTU 处理、无 notify。

【结论】"不可连接广播"只说明**官方基线**没有双向链路，不说明 ESP32-C3 或 NimBLE 不支持。
双向 GATT 通信是 ESP-IDF 原生能力，也有多个可参考的成熟实现（下文）。

【评估】Passport OS 的 BLE 层应按"新组件"设计，参考而不照搬下列任一实现。

---

## 2. 固件端候选

### 2.1 首选：ESP-IDF 5.5.3 自带 NimBLE 示例

【事实】ESP-IDF v5.5.3 源码内（本地安装后路径 `<IDF_PATH>/examples/bluetooth/nimble/`）提供：

| 示例 | 覆盖能力 | 与本项目相关性 |
| --- | --- | --- |
| `bleprph` | 可连接 peripheral、GATT 读写、notify、MTU | **最接近**，作为骨架首选 |
| `bleprph_wifi_prov`（如存在） | BLE 配网 | 未来 Wi-Fi 配网可参考 |
| `ble_cts` / `ble_hr` 等 | 标准 SIG 服务 | 设备信息服务可参考 |
| `ble_throughput` | 吞吐测试 | 未来音频/大数据量评估 |

【事实】官方文档入口（用户指定）：

- https://docs.espressif.com/projects/esp-idf/en/v5.5/esp32c3/api-guides/ble/get-started/ble-data-exchange.html
- https://github.com/espressif/esp-idf

【事实】NimBLE 关键 API（`host/ble_gatts.h`、`host/ble_gap.h`、`host/ble_store.h`）：

- 服务注册：`ble_gatts_count_cfg()` + `ble_gatts_add_svcs()`
- 特征访问：`BLE_GATT_CHR_F_READ/WRITE/WRITE_NO_RSP/NOTIFY/INDICATE`
- 访问回调：`.access_cb`，通过 `ble_gatt_access_ctxt` 区分读/写
- 通知：`ble_gatts_notify_custom(conn, attr, om)` / `ble_gatts_notify()`
- MTU：`ble_att_mtu(conn)`，对端交换后由 `BLE_GAP_EVENT_MTU` 通知
- 安全：`ble_hs_cfg.sm_io_cap`、`sm_sc`、`sm_bonding`、`sm_mitm`；`BLE_GAP_EVENT_ENC_CHANGE` / `BLE_GAP_EVENT_PASSKEY_ACTION`
- 绑定存储：`ble_store_config_init()` 默认持久化到 NVS（需 `CONFIG_BT_NIMBLE_NVS_PERSIST=y`）

### 2.2 参考实现 A：FoloToy `demo/claude-buddy-port`

【事实】该分支（`9f5e2a4`）在官方仓库内，MIT 许可，实现了完整的加密 BLE + 协议解析：

| 文件 | 内容 |
| --- | --- |
| `main/buddy_ble.c/.h` | NUS 服务、连接/加密/绑定、MTU 分片、TX 通知、绑定删除 |
| `main/buddy_ble_store.c/.h` | 绑定信息存储与清理 |
| `main/buddy_protocol.c/.h` | JSON 协议解析与生成（**cJSON**） |
| `main/buddy_ble_lifecycle.c` | 生命周期/重连/清理 |
| `tools/windows_buddy_controller/ble_client.py` | 桌面端 BLE 客户端（bleak） |

【事实】关键设计点（可直接借鉴，不必照抄代码）：

| 项 | 做法 |
| --- | --- |
| 服务 | Nordic UART Service（NUS）128 位 UUID：service `…6e400001…`、RX `…0002`、TX `…0003` |
| 传输 | 行分隔文本；单包上限 `BUDDY_BLE_TX_CHUNK_MAX = 244` |
| 分片 | `tx_fragment_size(mtu) = mtu - 3`（ATT 头 3 B） |
| 安全判定 | `encrypted && authenticated && bonded && key_size == 16` 才视为安全链路 |
| 配置 | `CONFIG_BT_NIMBLE_SM_SC=y`、`SM_LEGACY=n`、`NVS_PERSIST=y`、`MAX_CONNECTIONS=1` |
| 协议 | cJSON，最大 768 B（含转义最坏情况） |
| 绑定管理 | 支持删除全部绑定并重试，带 generation 计数防旧连接串扰 |

【评估】这是**最贴近本项目需求**的参考：同一块板、同一套 BSP、同一条官方分支模型。
但它是"Claude 桌面宠物"应用，协议字段是业务专用（权限审批、角色状态），**协议层不能复用**，
BLE 传输层与安全配置可以复用其结论。

### 2.3 参考实现 B：Muse Gadget SDK（工作区已有）

【事实】`<SDK_ROOT>/muse-passport-official-e1daf8d6/esp32/components/muse_gadget_ble/`：

- `mg_ble.c`（6360 行）注册了自定义 MG 服务 + NUS + SMP 服务；
- 含 `mg_seal_crypto.c`、`mg_token_proof.c`、`mg_smp_front.c`：设备身份证明与加密会话；
- 支持 BLE 音频（Opus 编解码、重采样、队列）。

【评估】工程复杂度远高于本项目当前阶段，且基于 ESP-IDF 6.1.1 + 自有分区/驱动模型。
**只作为"安全链路怎么设计"的参考，不作为依赖，不复制代码**（复用前需单独核对许可证与移植成本）。

### 2.4 方案对比

| 维度 | ESP-IDF `bleprph` | buddy-port | Muse SDK |
| --- | --- | --- | --- |
| 可直接运行 | 是（示例） | 是（应用分支） | 是（但需整套 SDK） |
| 安全配对 | 示例级 | **完整**（SC + 绑定 + 删除） | **完整**（含身份证明） |
| 协议层 | 无 | JSON 行协议 | 自定义二进制 + 帧 |
| 代码量 | 小 | 中（`buddy_ble.c` 约千行） | 大（单文件 6360 行） |
| 与本项目兼容 | 高 | 高 | 低 |
| 建议用途 | 骨架 | 安全/传输参考 | 设计参考 |

---

## 3. Android 端候选

### 3.1 连接库

【事实】`nordicsemi/Android-BLE-Library`：

- Maven：`implementation 'no.nordicsemi.android:ble:2.11.0'`（另有 `ble-ktx`、`ble-common`、`ble-livedata`）
- 能力：连接与自动重试、服务发现、绑定/解绑、Service Changed 处理、请求队列（异步/同步）、
  长包自动分包与重组、MTU 与连接优先级、PHY、RSSI、可靠写、超时、错误处理、GATT Server（2.2+）
- **不做扫描**，扫描需配合 `Android-Scanner-Compat-Library`
- 状态：成熟稳定，但 README 明确"未来会被 Kotlin BLE Library 2.0 取代"；当前仍推荐用于生产

【事实】`nordicsemi/Kotlin-BLE-Library`：

- 纯 Kotlin + 协程/Flow，支持 Central 与 Peripheral 角色、Mock 环境（可无真机测试）
- 状态：**Beta**；版本 2 为完全重写、与 1.x 不兼容，README 自述"早期开发阶段，不建议生产使用"
- 能力亮点：扫描结果 Flow、自动重连、`waitForValueChange`、`chunked()` 分包

【评估】

| 场景 | 建议 |
| --- | --- |
| P5 MVP（要尽快可用） | **Android-BLE-Library 2.11.0**，成熟、文档多、有 GATT Server 示例 |
| 长期（P6 之后） | 观察 Kotlin 库 2.0 稳定版；若届时重写，业务层需与库解耦 |
| 扫描 | 单独用 Scanner Compat Library，或系统 `BluetoothLeScanner` |

【待验证】目标机型（含国产 ROM）上 `autoConnect` 的实际重连成功率与时延；
这是 BLE 产品体验的最大不确定项。

### 3.2 后台与保活

【事实】Android 官方对后台 BLE 的指引（`developer.android.com/.../ble/background`）：

- 长时间保持连接或监听通知，首选 **CompanionDeviceService** +
  `REQUEST_COMPANION_RUN_IN_BACKGROUND`（或 `REQUEST_COMPANION_START_FOREGROUND_SERVICES_FROM_BACKGROUND`）
  + `CompanionDeviceManager.startObservingDevicePresence()`；
- 应用在前台（或豁免情形）时，可用 **`connectedDevice` 类型前台服务**；
- Android 12+ 有前台服务启动限制；低版本可从 `PendingIntent` 直接启动前台服务；
- 后台扫描：用 `PendingIntent` 调 `startScan()`，设备出现时唤醒进程（设备必须广播）。

【事实】前台服务类型（Android 14 / API 34 起强制声明）：

- 清单 `android:foregroundServiceType="connectedDevice"`
- 权限 `FOREGROUND_SERVICE_CONNECTED_DEVICE`
- `startForeground(..., FOREGROUND_SERVICE_TYPE_CONNECTED_DEVICE)`
- 运行时前提：至少满足其一——声明 `CHANGE_NETWORK_STATE`/`CHANGE_WIFI_STATE`/`NFC` 等，
  或已获 `BLUETOOTH_CONNECT`/`BLUETOOTH_ADVERTISE`/`BLUETOOTH_SCAN` 运行时权限

【评估】本项目的通知转发属于"长时间监听"，**首选 CompanionDeviceService 路线**；
前台服务作为兜底。需要在 P5 用真机（含 MIUI/ColorOS 等）验证后台存活率。

### 3.3 权限清单（P5 预估）

| 权限 | 用途 | 备注 |
| --- | --- | --- |
| `BLUETOOTH_SCAN` | 扫描 | API 31+；可加 `neverForLocation` |
| `BLUETOOTH_CONNECT` | 连接/读写 | API 31+ |
| `BLUETOOTH_ADVERTISE` | 仅当手机做 peripheral | 本项目暂不需要 |
| `POST_NOTIFICATIONS` | 展示常驻通知 | API 33+ |
| `FOREGROUND_SERVICE` + `FOREGROUND_SERVICE_CONNECTED_DEVICE` | 前台服务 | API 34 起强制类型 |
| `BIND_COMPANION_DEVICE_SERVICE` | CompanionDeviceService | 系统绑定 |
| `RECEIVE_BOOT_COMPLETED` | 开机自启（可选） | 依产品策略 |

---

## 4. 建议的通信架构（P5 设计输入）

```
Passport (Peripheral / GATT Server)          Android (Central / GATT Client)
┌─────────────────────────┐                  ┌──────────────────────────┐
│ App 层协议（消息帧）     │  ← notify/write → │ App 层协议（同一份定义）  │
│ L4 BLE 服务（常驻）      │                  │ BLE 库（连接/重连/队列）  │
│ NimBLE + GATT + SMP      │                  │ CompanionDeviceService   │
│ BSP（显示/按键/电量）    │                  │ 通知监听 / 网络代理       │
└─────────────────────────┘                  └──────────────────────────┘
```

### 4.1 角色与链路

- Passport：Peripheral，GATT Server，常驻（非页面启停）。
- Android：Central，GATT Client。
- 手机负责：网络代理、通知抓取、相机/媒体等本机能力。
- Passport 负责：显示、按键、离线逻辑、必要的本地缓存。

### 4.2 服务划分（草案）

| 服务 | 特征 | 属性 | 用途 |
| --- | --- | --- | --- |
| Device Info（标准 DIS） | 固件版本、型号、序列号 | Read | 版本协商、排障 |
| Passport Control（自定义） | RX（手机→设备） | Write / Write No Rsp | 命令与数据上行 |
|  | TX（设备→手机） | Notify | 事件与数据下行 |
|  | Status | Read + Notify | 电量、页面、连接态 |
|  | Time | Write + Read | 校时（Unix 秒 + 时区） |

【评估】服务划分建议沿用 **NUS 双特征**（RX/TX）作为数据面，另加标准 DIS 与 Status。
理由：NUS 已被 buddy-port、Muse、大量 Nordic 工具链支持，手机端调试成本最低；
自定义服务越多，Android 侧适配与兼容测试成本越高。

### 4.3 应用层协议：两条路线

| 路线 | 优点 | 缺点 | 参考 |
| --- | --- | --- | --- |
| A. JSON 行文本（`\n` 分隔） | 可读、易调试、buddy-port 已验证；cJSON 现成 | 解析需堆；字段名占带宽；C3 上 cJSON 约 1–2 KB/消息 | buddy-port |
| B. 二进制 TLV（magic + type + len + payload + crc） | 带宽小、解析零分配、可做流式 | 需自己写协议与调试工具；可读性差 | Muse 风格 |

【评估】P5 先做 **B 的极简版**，但保留 A 作为调试通道：

- 正式通道：TLV，单帧 ≤ MTU−3，头部 6 B（ver/type/seq/len），大消息分片带总片数；
- 调试通道：可选 JSON，仅在开发构建启用，避免 cJSON 常驻堆开销。

【待验证】C3 上 cJSON 解析一条 200 B 消息的堆峰值与耗时；若 < 4 KB 且 < 5 ms，可考虑先用 A 快速打通。

### 4.4 必须处理的问题清单

| 问题 | 设计要求 |
| --- | --- |
| 安全配对 | LE Secure Connections + 绑定；`SM_SC=y`、`SM_LEGACY=n`、`NVS_PERSIST=y` |
| 设备身份 | 首次配对展示 6 位码（Passkey）或 Just Works + 后续绑定校验；不写入 eFuse |
| 消息编号 | 单调递增 seq（16 bit），回绕处理；用于去重与请求响应匹配 |
| MTU 协商 | 连接后主动请求 247；未协商时按 23 计算分片 |
| 分包重组 | 头部含 `msg_id`、`frag_idx`、`frag_total`；重组超时 3 s；缓冲上限 1 KB |
| 请求/响应 | 请求带 `req_id`，响应回填；超时 2 s，重试 2 次（幂等命令） |
| 断线重连 | 设备侧持续广播（可连接）；手机侧 `autoConnect` + 指数退避 |
| 流量控制 | 设备侧 TX 队列深度固定（如 8 帧），满则丢最旧并上报 `overflow` 计数 |
| 后台运行 | CompanionDeviceService + 前台服务兜底；通知监听用 `NotificationListenerService` |
| 连接功耗 | 连接间隔 30–50 ms（通知转发场景），空闲时放宽；实测电流后定 |

---

## 5. 与 BSP / 现有代码的关系

【事实】BSP 不包含任何 BLE 代码；`main/CMakeLists.txt` 的 `REQUIRES` 含 `bt`，
`demo_radio.c` 负责 NVS/netif/event loop 的一次性准备。

【评估】P5 落地时：

- BLE 组件放 `components/passport_ble/`（自有组件），依赖 `bt` 与 `nvs_flash`；
- NVS 初始化沿用"失败不擦除"的官方原则；
- BLE 常驻后，`CONFIG_BT_NIMBLE_NVS_PERSIST=y` 会占用 NVS 空间，需重新评估 24 KB 分区是否足够；
- 音频与 BLE 并发时，音频任务优先级高于 BLE 处理任务（I2S DMA 只有 90 ms 余量）。

---

## 6. 未决问题（P5 前必须回答）

1. **配对模型**：Passkey（6 位码，需要屏幕输入）还是 Just Works（无输入，安全性较低）？
   屏幕可以显示码，但输入只能靠三键——Passkey 输入体验很差。可能方案：
   手机显示码 + 设备显示码比对（Numeric Comparison），需要 `sm_mitm` 与 IO 能力配置。
2. **多手机绑定**：只允许 1 个绑定（`MAX_CONNECTIONS=1`），换手机需清除旧绑定；清除入口放哪？
3. **通知正文长度**：Android 通知正文可能 > 1 KB，是否需要截断？截断规则？
4. **NVS 容量**：绑定信息 + 通知未读数 + 设置项是否装得下 24 KB？
5. **是否需要 OTA**：若需要，当前无 OTA 分区，必须重新规划分区表（这会改变烧录方案）。

---

## 7. 不要做的事

- 不合并 `demo/claude-buddy-port` 整个分支（它基于旧 main，删除了大量现有文件）。
- 不复制 Muse `mg_ble.c`（不同 IDF 版本、不同驱动模型、复杂度不匹配）。
- 不在 P1–P4 引入 `bt` 依赖到产品固件（`sdkconfig` 已启 `BT_ENABLED`，但初始化会占 RAM；
  P5 之前不调用 `nimble_port_init`）。
- 不把 BLE 做成"页面启停"（产品要求常驻），但启动失败的回滚顺序照抄官方 demo。
