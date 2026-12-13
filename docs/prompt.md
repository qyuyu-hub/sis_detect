# 北斗广播星历/精密星历对比与单星 IURE 评估系统分模块实现与交付提示词

> 当前交付状态（2026-12-11）：模块 1、模块 2 已完成；模块 3 阶段 A（轨道异常筛选、故障窗口生成、故障时段选站、观测下载）已完成；CRINEX/OBS、测站 SPP 和疑似窗口包含/排除目标星坐标对比已完成；批处理与年度疑似故障库已完成，2024 年已产出 363/366 天数据库；故障确认门限、IURE 和公共钟偏尚未完成。

## 0. 当前交付状态

| 模块/阶段 | 状态 | 当前结果 |
|---|---|---|
| 基础工程、配置、日志、时间/坐标 | 已完成 | C++20/CMake，严格 YAML 校验，36 个测试 |
| 模块 1 下载/校验/解压 | 已完成 | 真实下载 `2024-01-07`、`2026-01-14` |
| 模块 2 CNAV 轨道/SP3/RAC/异常标记 | 已完成 | `2024-01-07` 全 BDS：27 文件、621 行、598 有效 |
| 模块 3 阶段 A 故障窗口与测站数据准备 | 已完成 | 论文 SISA 映射、故障窗口、窗口内选站、`.crx.gz` 下载 |
| 批处理与年度疑似故障库 | 已完成 | `module: batch`、断点续跑、年度 CSVs/JSON/ledger；2024 年 363/366 天、19 个 T/N 观察窗口、101 个 OC 观察窗口 |
| 模块 3 阶段 B OBS + SPP | 部分完成 | Hatanaka CRX、RINEX OBS、包含/排除目标星两组测站 SPP |
| 模块 3 阶段 B 坐标对比 | 已完成 | 120 个疑似窗口中 85 个得到双 SPP 坐标对比 |
| 模块 3 阶段 B 判定 + IURE | 未完成 | 尚需确认门限、CLK、LOS IURE、公共钟偏 |

阶段 A 的真实结果和本地集成验证见 `docs/process.md`；SISA 公式与等级映射见 `docs/method.md`。

## 1. 角色与直接任务

你是一名资深 GNSS 数据处理工程师和 C++ 系统架构师。请在当前仓库中实现一个可编译、可运行、可测试的 C++20 命令行程序，用于从武汉大学 IGS 数据中心获取指定日期的广播星历和精密星历数据，完成时间/坐标系统对齐、广播与精密卫星位置对比、测站自动筛选和单星 IURE 计算。

请直接实现代码，不要只给方案或伪代码。开始前先阅读：

- `docs/GNSS完好性监测和评估研究_廖品源.docx`
- `docs/relevant_paper/list.md`
- `docs/relevant_paper` 中与广播星历、精密星历、SISRE/IURE、测站选择和完好性评估相关的论文

实现完成后必须实际编译并运行测试。禁止编造下载结果、卫星位置、IURE 数值或数据可用性结论。

## 2. 核心原则

1. 严格按模块逐步实现：完成模块 1 并验收后，再实现模块 2；完成模块 2 并验收后，再实现模块 3。
2. 每个模块完成后必须能够独立构建、运行和验证，并提交阶段性结果说明。
3. 所有业务参数统一从 `config/config.yaml` 读取。命令行只允许接收 `--config`、`--help`、`--version` 等控制参数，不得要求用户逐项输入日期、PRN、路径或门限。
4. 数据源入口统一为武汉大学 IGS 数据中心：`http://www.igs.gnsswhu.cn`。
5. 不得凭记忆写死数据中心的目录和文件名。必须先检查站点实际页面、下载链接、文件命名和目录结构，并记录到 `docs/data_sources.md`。
6. 下载协议由站点实际链接决定；入口是 HTTP 时，可能跳转到 HTTP、HTTPS 或 FTP 文件服务，程序应支持这些情况。
7. 数据、输出和配置目录全部使用配置中的相对路径，不得写死本机绝对路径。
8. 真实数据不可获取时，可以添加本地测试夹具，但必须明确标注为测试数据，不能把夹具结果当作真实分析结果。

## 3. 首版范围

首版只实现以下三个模块，并按当前状态区分已交付和待交付内容：

```text
模块 1：数据下载
指定日期 -> 从武汉大学 IGS 数据中心获取广播星历和精密星历 -> 保存到 data/

模块 2：数据预处理与位置差异计算
读取模块 1 数据 -> 对齐时间与坐标系统 -> 计算同一时刻广播/精密卫星位置差 -> 输出 CSV 到 output/

模块 3 阶段 A：轨道异常筛选与测站数据准备（已完成）
读取模块 2 轨道差 -> 计算轨道平面误差 -> 按 SISAoe 生成故障窗口
-> 只在故障窗口内选站 -> 下载选中站观测文件

模块 3 阶段 B：测站端单星 IURE（未完成）
读取故障窗口观测与精密钟差 -> 计算 LOS 投影
-> 输出故障时段 IURE 明细与汇总

批处理：年度疑似故障库（已完成）
按 batch 日期区间逐日执行模块 1/2 -> 扫描轨道差
-> 按 4.42 × SISAoe 生成超限历元和故障窗口
-> 输出年度 windows/epochs/daily/prn_daily CSV 与 JSON
```

阶段 A 不得冒充完整模块 3。阶段 B 未完成时，所有交付说明必须明确标注 `IURE 尚未实现`。

首版暂不要求实现：原始 CNAV 比特级 CRC 校验、完整故障事件数据库、多站观测残差假设检验、实时 RAIM/ARAIM、图形界面和近三年批量统计。这些内容可以在文档中列为后续扩展，但不得挤占当前三个模块的验收。

## 4. 统一定义与计算口径

### 4.1 时间系统

- 内部统一使用连续时间表示，明确保存 BDT、GPST 和 UTC 的转换关系。
- 广播星历通常使用 BDT；精密产品可能使用 GPST 或 UTC，必须从文件头或产品说明中识别。
- 必须正确处理 BDT 周/周秒、GPST 周/周秒、UTC 闰秒和 BDT-GPST 时间基准差。
- 时间相关参数必须可配置，不得在多个模块中重复写死。
- CSV 同时输出 UTC 可读时间和 BDT 周/周秒。

### 4.2 坐标系统

- 卫星位置统一使用地心地固坐标 ECEF，单位为米。
- 必须从广播星历、SP3 文件头和配置中识别坐标参考框架。
- 若广播与精密产品使用不同框架，应支持配置七参数 Helmert 转换；若两者一致或差异可忽略，必须明确记录采用恒等转换。
- 不得在未确认坐标框架的情况下静默相减。
- 计算 LOS 投影时，所有模块使用同一符号约定，默认采用：

```text
delta_position = broadcast_position - precise_position
```

### 4.3 广播星历卫星位置

- 只解析 RINEX 4.00 中的 BDS CNAV1/CNV2 广播电文，不再接受 RINEX 3 D1/D2。
- 目标时刻默认取广播星历记录的 `TOE`；可选按配置的采样间隔生成规则时刻。
- 必须检查星历有效期、周翻转、参数合法性和卫星健康状态。
- 同一 PRN、同一 TOE 的重复记录应去重或按明确规则选择。

### 4.4 精密星历插值

- 解析 SP3 精密轨道文件。
- SP3 默认采样间隔通常为 15 分钟，必须插值到广播星历目标时刻。
- 插值方法可配置，默认 Lagrange 插值；应支持边界保护和最大插值间隔检查。
- 超出精密产品覆盖范围时，该时刻标记为不可计算，不得用零或外推结果冒充有效值。

### 4.5 单星 IURE

对于目标卫星 `j`、目标时刻 `t` 和测站 `r`：

```text
e_j(t,r) = (r_j(t) - x_r) / ||r_j(t) - x_r||
```

其中 `r_j(t)` 为卫星位置，`x_r` 为测站 ECEF 位置，`e_j` 为测站指向卫星的单位 LOS 向量。

仅考虑轨道误差时：

```text
IURE_orbit_only(t,r) = e_j(t,r)^T * [r_j_broadcast(t) - r_j_precise(t)]
```

若提供精密钟产品并能够可靠估计公共钟偏 `mu(t)`，则计算完整 IURE：

```text
IURE_full(t,r) = e_j(t,r)^T * [r_j_broadcast(t) - r_j_precise(t)]
                 - c * [dt_j_broadcast(t) - dt_j_precise(t) - mu(t)]
```

要求：

- 没有精密钟产品时，只能输出 `orbit_only` 模式，并在 CSV 和日志中明确标记。
- 公共钟偏必须利用全部有效卫星稳健估计，不能只用单颗目标卫星估计。
- 不得把 `IURE_orbit_only` 命名为完整 IURE。
- 输出单位统一为米。

## 5. 目录与构建要求

建议目录结构：

```text
config/
  config.yaml

data/
  raw/
    broadcast/YYYY/DOY/
    precise/YYYY/DOY/
  processed/
    YYYY/DOY/broadcast/
    YYYY/DOY/precise/
  metadata/
    stations/
  manifests/

output/
  orbit_diff/
  station_selection/
  ure/

docs/
  data_sources.md
  data_formats.md
  method.md
  limitations.md

src/
  cli/
  config/
  data/
  time/
  coordinates/
  ephemeris/
  station/
  iure/
  io/

tests/
  fixtures/
```

要求：

- 使用 CMake 构建。
- 使用 C++20。
- 至少验证 Windows + PowerShell 下可以构建和运行。
- 代码按模块拆分，不允许把所有逻辑写进一个 `main.cpp`。
- 配置解析失败时必须输出明确错误，不得静默使用默认值。
- 所有单位在变量名、配置注释和文档中明确。

## 6. `config/config.yaml` 统一配置

当前唯一权威配置为 `config/config.yaml`。文档中的配置规范必须与实际实现保持一致；新增配置项时必须同步更新配置校验、示例、README 和本文件。

当前交付的关键配置如下：

```yaml
project:
  module: 1                 # 1 | 2 | 3 | all | batch | spp
  log_level: "info"

source:
  base_url: "http://www.igs.gnsswhu.cn"
  allowed_protocols: ["http", "https", "ftp", "file"]
  request_timeout_sec: 30
  retries: 3
  concurrency: 4

date:
  utc_date: "2024-01-07"
  start_utc: ""
  end_utc: ""

satellite:
  prn: "C30"                # 模块 3 的目标 PRN
  prn_filter: []            # 模块 2 为空时处理全部有 SP3 的 BDS PRN

download:
  download_url_template: "/index.php/igs/download?year={year}&id={id}"
  max_candidates_per_product: 5
  broadcast:
    message_type: "CNV2"    # CNV1 | CNV2
    product_keywords: ["BRD4"]
    candidate_priority: ["BRD400DLR"]
  precise:
    orbit_candidate_priority: ["WUM0MGXFIN", "WUM0MGXRAP", "WHU0OPS", "WUM0MGX", "USN0OPS", "SIO0OPS"]
    clock_candidate_priority: ["WUM0MGXFIN", "WUM0MGXRAP", "WHU0OPS", "WUM0MGX", "USN0OPS", "SIO0OPS"]
    min_candidate_size_bytes: 4096
    include_clock: true

storage:
  data_dir: "data"
  broadcast_dir: "data/raw/broadcast"
  precise_dir: "data/raw/precise"
  observation_dir: "data/raw/observations"
  processed_dir: "data/processed"
  station_dir: "data/metadata/stations"
  manifest_dir: "data/manifests"
  output_dir: "output"

processing:
  sign_convention: "broadcast_minus_precise"
  sample_interval_sec: 0
  max_broadcast_age_sec: 7200
  precise_interpolation: "lagrange"
  interpolation_order: 8
  max_interpolation_gap_sec: 1800.0
  sisai_threshold_factor: 4.42
  sisa_oc1_constant_n: 10

station:
  list_url: "http://www.igs.gnsswhu.cn/template/default/js/sites.config.js"
  observation_index_url: "http://www.igs.gnsswhu.cn/index.php/igs/obsList"
  observation_file_type: "d" # d=Hatanaka CRX, o=OBS
  require_bds_capability: true
  min_elevation_deg: 7.0
  min_station_count: 3
  max_station_count: 10
  metadata_fallback_file: ""
  spp:
    enabled: true
    source: "cached" # cached | fault_db
    event_layers: ["sisaoe_suspect", "sisaoc_suspect"]
    visibility_interval_sec: 60
    event_padding_sec: 60
    event_limit: 0
    data_snooping_alpha: 0.001
    data_snooping_min_epochs: 3
    data_snooping_rejection_ratio: 0.5
    use_dual_frequency: true
    code_priority: ["C5Q", "C5I", "C1C", "C1P"]
    min_satellites: 5
    max_iterations: 12
    convergence_threshold_m: 0.001

output:
  orbit_diff_dir: "output/orbit_diff"
  station_selection_dir: "output/station_selection"
  ure_dir: "output/ure"
  spp_dir: "output/spp"
  csv_encoding: "utf-8"

batch:
  start_date: "2024-01-01"
  end_date: "2024-12-31"
  download: "auto"        # auto | always | never
  resume: true
  continue_on_error: true
  download_clock: false
  station_stage: false
  write_fault_epochs: true
  screening_factor: 1.0
  oc_screening_factor: 4.42
  db_dir: "output/fault_db"
  db_prefix: "bds_suspected_faults"
```

配置约束：

- `sisai_threshold_factor` 是倍率，不是米值；异常门限为 `4.42 × SISAoe`。
- `SISAI_oe` 按论文表 2 映射为 `SISAoe`；映射集中在 `src/analysis/anomaly.cpp`。
- `batch.screening_factor` 是辅助观察层的倍率，必须大于 0 且不大于 `processing.sisai_threshold_factor`；该层输出 `suspect_*` 表，不是故障判据。
- `batch.oc_screening_factor` 是 OC 观察层的倍率，必须大于 0；该层用 `|径向误差|` 对 `SISAoc`（径向+钟偏）做代理检查，输出 `oc_suspect_*` 表。
- `processing.sisa_oc1_constant_n` 取 1..14，默认 10（论文推荐 BDS-3）；14 为 GPS ICD 算法。RINEX 中 `SISAIoc1/oc2=-1` 视为不可用，按 0 贡献。
- `station.spp.enabled=true` 时，模块 3 在观测下载后计算包含/排除目标星两组 SPP；`code_priority` 只允许当前广播电文可匹配的 B1C/B2a 测距码。
- `station.spp.min_satellites` 至少为 5；`max_iterations` 取 1..100；`convergence_threshold_m` 必须大于 0。
- 广播星历当前只接受 RINEX 4 `BRD400DLR` 中的 BDS `CNV1/CNV2`；不得恢复 RINEX 3 D1/D2 支持。
- 模块 3 的阶段 A 使用 `satellite.prn` 单星目标；模块 2 的 `prn_filter` 为空时处理全部 BDS PRN。
- `batch` 日期区间必须落在同一自然年且不超过 400 天；`batch.download` 只允许 `auto/always/never`。
- `batch.download_clock=false` 时模块 1 跳过 CLK；T/N 和 OC 两个通道都只使用轨道差，不含钟差。
- `batch.resume` 以处理特征签名为准；签名变化会自动禁用复用并重建 ledger。
- 路径均相对于项目根目录，不得写死本机绝对路径。

## 7. 模块 1：数据下载

### 7.1 目标

输入指定日期，从 `http://www.igs.gnsswhu.cn` 发现并下载：

- 当天的北斗 RINEX 4 CNAV1/CNV2 广播电文文件；
- 当天的精密星历/精密轨道文件；
- 如站点同时提供精密钟差文件，则一并下载，供模块 3 计算完整 IURE；
- 将下载的 `.gz` 文件解压到 `data/processed/`，形成可直接读取的明文缓存。

原始 `.gz` 文件必须保留，解压文件是可重建的缓存，不能替代或覆盖原始文件。

### 7.2 实现步骤

1. 读取 `config/config.yaml` 中的日期、数据源和存储路径。
2. 将 UTC 日期转换为年积日 DOY，并生成可能使用的 BDS 周/周秒信息。
3. 访问 `source.base_url`，解析页面导航和下载链接。
4. 优先使用配置中的 `index_url` 或 `direct_url`；没有直接 URL 时，从数据中心页面和目录列表中发现候选链接。
5. 根据产品关键词、日期、持续时间和文件扩展名筛选候选文件：
   - 广播星历按目标日检索；
   - 精密轨道/钟差按目标日期所在周（周日至周六）检索；
   - 目录接口必须分页读取直至取完 `total`，不能只保留第一页；
   - 文件名持续时间支持 `_01D_`、`_02D_`、`_07D_` 等；
   - 只要满足“文件起始日期 <= 目标日期 < 文件起始日期 + 持续天数”，该文件即可作为目标日候选。
6. 支持 HTTP、HTTPS 和 FTP 链接；FTP 使用匿名访问和被动模式。
7. 下载时支持重定向、超时、重试、并发限制和合理的 User-Agent。
8. 下载后校验：
   - HTTP 状态或 FTP 传输状态；
   - 文件非空；
   - 文件类型和文件头；
   - 日期和 PRN 覆盖；
   - 压缩格式和可解压性；
   - 压缩文件 SHA-256。
9. 保存原始文件到：

```text
data/raw/broadcast/YYYY/DOY/
data/raw/precise/YYYY/DOY/
```

10. 对通过压缩校验的 `.gz` 文件执行原子解压：
    - 解压到 `data/processed/YYYY/DOY/broadcast/` 或 `data/processed/YYYY/DOY/precise/`；
    - 文件名去掉 `.gz` 后缀；
    - 先写入 `.part` 临时文件，完整解压并校验成功后再原子重命名；
    - 解压过程必须检查截断、CRC/解压错误、输出大小上限；
    - 不得留下半成品；
    - 已存在且内容校验通过的明文文件直接复用，形成解压缓存；
    - 对明文文件再次执行产品头、BDS 内容和基本可读性检查。
11. 模块 2/3 默认只读取 `data/processed/` 下的明文文件。若明文缓存缺失或校验失败，应自动触发对应原始 `.gz` 文件的重新解压，不得要求用户手工执行 `gunzip`。
12. 生成下载 manifest：

```text
data/manifests/YYYY-DOY.json
```

manifest 至少记录：数据源 URL、实际下载 URL、原始压缩文件路径、解压文件路径、压缩文件大小和 SHA-256、解压文件大小和 SHA-256、解压状态、解压缓存命中、下载时间、产品类型、时间覆盖、结果状态和失败原因。

### 7.3 站点发现要求

- 先检查网站是普通 HTML 目录页、检索页面还是文件列表页面。
- 如果页面使用相对链接、URL 编码或 GBK 编码，必须正确解析，不得把页面 HTML 当作数据文件保存。
- 如果网站存在反爬限制，应降低请求频率并遵守站点规则，不得绕过认证或访问控制。
- 不得把完整数据中心递归抓取；只获取指定日期和所需产品。
- 如果站点当前无法访问，应输出结构化错误和已尝试的 URL，不得返回空成功。
- 实际可用的目录、文件命名和下载方式必须写入 `docs/data_sources.md`。

### 7.4 模块 1 验收（已完成）

- [x] 使用配置中的日期运行程序，能够识别并下载 CNAV 广播、SP3 和 CLK。
- [x] 原始 `.gz` 位于 `data/raw/`，明文位于 `data/processed/`，manifest 记录路径和双哈希。
- [x] 解压文件为普通文本，模块 2/3 可直接按行读取。
- [x] 重复运行时复用有效原始缓存和解压缓存。
- [x] 下载/解压异常时明确失败。
- [x] 本地 `file:` 夹具支持无公网集成测试。
- [x] 已用 `2024-01-07` 和 `2026-01-14` 完成真实 HTTP 下载验证。
- [ ] 真实 FTP 链接端到端验证尚未完成。

## 8. 模块 2：数据预处理与广播/精密位置差异

### 8.1 目标

读取模块 1 生成的 `data/processed/` 明文广播星历和精密轨道文件，完成时间与坐标系统对齐，计算同一时刻广播星历卫星位置和精密星历卫星位置的差值，输出 CSV 到 `output/`。

### 8.2 实现步骤

1. 优先读取模块 1 生成的 `data/processed/YYYY/DOY/` 明文文件，只解析 RINEX 4.00 `> EPH Cxx CNV1/CNV2` 记录，提取 BDS CNAV SatType、ToE、Toc、A_dot、Delta n0_dot、轨道参数、钟参数和健康状态。明文缺失或损坏时自动调用模块 1 的解压步骤。
2. 优先读取 `data/processed/YYYY/DOY/` 下的明文 SP3 精密轨道文件，提取卫星 PRN、历元、ECEF 位置、速度（如有）、坐标框架和时间尺度。不得在每个解析器内部重复实现 gunzip。
3. 根据配置筛选目标 PRN；`prn_filter` 为空时处理文件内全部 BDS 卫星。
4. 将广播星历时刻转换到统一内部时间尺度，再把精密轨道插值到相同目标时刻。
5. 检查精密轨道覆盖范围和最大插值间隔；超范围或插值跨度过大时标记不可用。
6. 如两个产品框架不同，按配置执行坐标转换；否则记录为恒等转换。
7. 计算广播星历卫星位置、精密星历卫星位置和差值：

```text
dx = x_broadcast - x_precise
dy = y_broadcast - y_precise
dz = z_broadcast - z_precise
```

8. 将位置差旋转到径向、沿轨和跨轨方向，输出：

```text
radial_m, along_track_m, cross_track_m
```

9. 计算三维位置误差：

```text
position_error_3d_m = sqrt(dx^2 + dy^2 + dz^2)
```

10. 如果下载了精密钟产品，可额外输出广播/精密钟差，但模块 2 的核心验收是卫星位置差。

### 8.3 CSV 要求

输出文件：

```text
output/orbit_diff/orbit_diff_<YYYY-MM-DD>_<PRN>.csv
```

若 `prn_filter` 为空，可输出按日期汇总的文件。CSV 至少包含：

```text
epoch_utc
bdt_week
bdt_sow
prn
brdc_x_m
brdc_y_m
brdc_z_m
prec_x_m
prec_y_m
prec_z_m
dx_m
dy_m
dz_m
radial_m
along_track_m
cross_track_m
position_error_3d_m
time_scale
coordinate_frame
valid
error_note
```

要求：

- CSV 使用 UTF-8 编码，表头使用英文 ASCII。
- 无效时刻输出 `valid=false` 和原因，不得输出伪造的零值。
- 文件头、单位、时间尺度和坐标框架必须可追溯。
- 输出目录由 `output.orbit_diff_dir` 配置。

### 8.4 模块 2 验收（已完成）

- [x] 使用模块 1 的真实明文数据生成逐 PRN CSV。
- [x] 广播时刻和 SP3 插值时刻一一对应。
- [x] 输出行数、有效行数和无效原因统计正确。
- [x] 使用已知测试星历验证广播位置与 SP3 差异。
- [x] 验证 RAC、三维误差、SISAI 字段和 CSV 格式。
- [x] 时间基准或坐标框架未对齐时输出无效原因，不静默计算。

## 9. 模块 3：测站选择与单星 IURE

### 9.1 目标

输入卫星号和日期，通过网络获取测站列表，基于精密星历计算卫星位置并筛选可见测站。模块 3 必须拆成两个可独立验收的阶段：

- 阶段 A（已完成）：轨道平面误差筛选、SISAoe 故障窗口、窗口内测站筛选、观测文件下载；
- 阶段 B（后完成）：读取观测并计算单星 IURE、公共钟偏和汇总统计。

阶段 A 完成时不得声称模块 3 已全部完成；IURE 尚未实现时必须明确报告。

### 9.2 获取测站列表

1. 从 `station.list_url` 下载测站目录脚本，当前实际地址为 `http://www.igs.gnsswhu.cn/template/default/js/sites.config.js`。
2. 解析测站 ID、测站名称、经度、纬度、高程、支持的卫星系统和观测能力。
3. 如果网页列表不包含坐标，必须从站点日志、SINEX 或其他公开测站元数据获取；不得凭 PRN 或站名猜测坐标。
4. 将原始测站目录快照和解析元数据保存到 `data/metadata/stations/`，并记录来源 URL、获取时间、SHA-256、总站数和 BDS 站数。
5. 如果无法获得完整坐标，程序必须报告缺少坐标的测站并将其排除。

### 9.3 测站筛选

1. 读取模块 2 输出的目标 PRN 轨道差 CSV，计算逐历元：
   `orbit_plane_error_m = sqrt(T² + N²)`。
2. 从每条广播星历中读取 `SISAI_oe`，按 SISA 表 2 解码得到 `SISAoe`。
3. 当前历元的异常门限为 `threshold = 4.42 × SISAoe`，不是固定 4.42 m。
4. 当 `orbit_plane_error_m > threshold` 时标记异常历元，并将连续异常历元合并为故障窗口。
5. 如果当天没有故障窗口，直接结束测站阶段：不选站、不下载观测文件，也不做全天几何精度分析。
6. 对每个故障窗口，仅使用窗口及其相邻半个 SP3 采样间隔内的卫星位置。
7. 对每个测站，将窗口内卫星位置转换到测站本地地平坐标，计算仰角和方位角。
8. 默认筛选仰角大于或等于 `station.min_elevation_deg` 的时段。
9. 要求每个故障窗口至少达到 `station.min_station_count` 个可用站。
10. 先按以下规则对窗口内可见站进行确定性几何排序，此步骤不得提前截断到 `max_station_count`：
   - 优先选择有效观测时间更长的站；
   - 优先选择最小仰角更高的站；
   - 在仰角接近时，优先选择方位分布更分散的站；
   - 相同条件下按测站 ID 排序，保证结果可复现。
11. 对故障窗口内几何可见站分批查询观测目录 `/igs/obsList`，请求参数至少包含 `type=obs`、`site`、`gs`、`start_time`、`end_time`。`gs=d` 表示 Hatanaka CRX，`gs=o` 表示未压缩 OBS。
12. 建立“当天存在观测文件”的站集合，再按每个故障窗口的几何排序过滤，取不超过 `max_station_count` 个站。
13. 如果某个故障窗口中“可见且有观测文件”的站少于 `min_station_count`，必须明确失败，不得用无观测站补数。
14. 下载最终选中站的观测文件，保存到 `data/raw/observations/YYYY/DOY/<station>/`；下载后检查非空、`.gz` 魔数和 SHA-256，并支持有效缓存复用。
15. 输出故障窗口 CSV 和选站明细 CSV：

```text
output/station_selection/fault_windows_<YYYY-MM-DD>_<PRN>.csv
output/station_selection/station_selection_<YYYY-MM-DD>_<PRN>.csv
```

至少包含：

```text
fault_window_id
fault_window_start_utc
fault_window_end_utc
station_id
station_name
latitude_deg
longitude_deg
height_m
receiver_name
satellite_systems
visible_start_utc
visible_end_utc
visible_duration_sec
min_elevation_deg
max_elevation_deg
mean_elevation_deg
azimuth_span_deg
visible_epochs
observation_available
observation_filename
download_status
selected
selection_reason
```

### 9.3.1 阶段 B：测站 SPP（已完成）

模块 3 会读取已下载的 `.crx.gz`，执行 Hatanaka CRINEX 3.x 解码和 RINEX 3/4 OBS 解析，并使用 CNV1/B1C、CNV2/B2a 广播星历计算测站 SPP：

```text
OBS + broadcast ephemeris
-> B1C/B2a 单频或双频无电离层组合
-> 发射时刻卫星 PVT + TGD + 对流层 + 地球自转坐标旋转
-> [x_recv, y_recv, z_recv, c*dt_recv] 最小二乘
-> include_target SPP
-> exclude_target SPP
```

输出：

```text
output/spp/spp_epochs_YYYY-MM-DD_<PRN>.csv
output/spp/spp_satellites_YYYY-MM-DD_<PRN>.csv
```

SPP 与已知坐标的误差门限、排除目标星前后差值门限和故障确认策略仍待定，因此当前不输出“测站验证通过/失败”。

### 9.4 阶段 B：单星 IURE 计算

只有在阶段 A 产出的观测文件可用后，才进入本阶段。当前项目已经完成 OBS 读取与 SPP，尚未完成本节的精密星历/CLK IURE。

1. 使用广播星历计算目标卫星在目标时刻的 ECEF 位置。
2. 使用精密星历插值到相同目标时刻，得到精密卫星位置。
3. 对每个选中的测站计算 LOS 单位向量。
4. 计算广播位置与精密位置差在 LOS 方向上的投影，得到轨道-only IURE。
5. 如果有精密钟产品：
   - 先利用当天全部有效卫星估计广播钟与精密钟之间的公共偏差 `mu(t)`；
   - 再计算完整 IURE；
   - 公共偏差估计方法和异常卫星剔除规则必须写入 `docs/method.md`。
6. 没有精密钟产品时：
   - 只输出 `orbit_only`；
   - 在 CSV 的 `iure_mode` 中写入 `orbit_only`；
   - 在报告和日志中明确说明这不是含钟差的完整 IURE。
7. 输出逐历元、逐测站的 IURE 明细，并额外输出每个测站的汇总统计。

逐历元 CSV：

```text
output/ure/iure_<YYYY-MM-DD>_<PRN>.csv
```

至少包含：

```text
epoch_utc
bdt_week
bdt_sow
prn
station_id
elevation_deg
azimuth_deg
los_x
los_y
los_z
brdc_x_m
brdc_y_m
brdc_z_m
prec_x_m
prec_y_m
prec_z_m
orbit_projection_m
clock_correction_m
iure_m
iure_mode
valid
error_note
```

测站汇总 CSV：

```text
output/ure/iure_summary_<YYYY-MM-DD>_<PRN>.csv
```

至少包含每个测站的有效历元数、IURE 均值、RMS、标准差、最大值、最小值、超限比例和有效时间覆盖率。

### 9.5 阶段 A 验收（已完成）

- [x] 输入日期和 PRN 后，能够读取模块 2 轨道差并生成故障窗口。
- [x] `SISAI_oe` 按论文表 2 解码为 `SISAoe`，并使用 `4.42 × SISAoe` 门限。
- [x] 没有超限历元时跳过测站验证，并记录 `fault_windows=0`。
- [x] 有故障窗口时，仅在窗口及相邻半个 SP3 采样间隔内计算测站几何。
- [x] 输出故障窗口 CSV 和包含 `observation_available`、`observation_filename`、`download_status` 的选站 CSV。
- [x] 选中站同时满足“故障窗口内可见”和当天观测文件可用。
- [x] 选中站观测文件通过非空、gzip 魔数和 SHA-256 检查。
- [x] 本地集成测试覆盖故障窗口、几何高排名站无观测时跳过、观测下载和无故障分支。
- [ ] 使用真实超限事件完成一次端到端故障窗口选站与下载验证。

### 9.6 阶段 B 验收（未完成）

- [x] Hatanaka CRINEX 3.x 解码和 RINEX 3/4 OBS 读取；
- [x] 包含目标星、排除目标星的两组测站 SPP；
- [x] 合成固定测站坐标验证 SPP 位置和钟差数值；
- [ ] 已知坐标对比门限及排除目标星前后差值检验；
- [ ] 输出逐历元 IURE CSV 和测站汇总 CSV；
- [ ] `orbit_only` 和包含钟差的完整 IURE 不会混淆；
- [ ] 使用合成星历和固定测站坐标的测试用例验证 LOS、投影和 IURE 数值。

### 9.7 批处理验收（已完成）

- [x] `module: batch` 可在同一自然年的日期区间内逐日执行模块 1/2。
- [x] 明文产品存在时可跳过模块 1；`download=never` 时只处理已有产品。
- [x] 每日追加 JSONL ledger，记录处理特征签名和状态，支持断点续跑。
- [x] 单日失败不终止整年（`continue_on_error=true`），失败日期下次自动重试。
- [x] 年度数据库输出 windows、epochs、daily、prn_daily CSV 和 JSON 清单。
- [x] 额外输出 `suspect_*` 观察层，倍率可配置，并与严格故障窗口去重。
- [x] SISAoc 包络（SISAIocb/oc1/oc2、`dt=t-t_op`、N 可配置）和综合 SISA 数值计算写入模块 2 CSV。
- [x] 额外输出 `oc_suspect_*` 观察层，使用 `|径向误差|` 对 `SISAoc` 做代理检查。
- [x] 事件表记录 `SISMAI/health/integrity_flags/DIF/SIF/AIF`，窗口在最大门限比历元取值并统计带标志历元数。
- [x] 无故障日期正确写出 `fault_windows=0`，并保留逐 PRN 统计。
- [x] 数据库显式标注 `orbit plane only`、`clock_included=false`、`full_iure=false`。
- [x] 真实 2024 全年运行结果已写入 `docs/process.md` §2.6（363/366 天、19 个 T/N 观察窗口、101 个 OC 观察窗口）。

## 10. 命令行与运行方式

命令行保持极简，只通过配置文件控制业务行为：

```text
sis-eval --config config/config.yaml
sis-eval --config config/config.yaml --version
sis-eval --config config/config.yaml --help
```

程序应根据 `project.module` 执行：

```text
1   -> 仅运行数据下载
2   -> 仅运行数据处理与位置差计算
3   -> 当前仅运行模块 3 阶段 A：故障窗口、测站数据准备和观测下载
batch -> 按 batch.start_date..end_date 逐日运行模块 1/2，并构建年度疑似故障库
spp   -> 直接扫描 data/raw/observations 下的缓存观测，生成 output/spp
all -> 按 1 -> 2 -> 3 顺序运行
```

阶段 B 完成后，`module: 3` 才表示“故障窗口测站验证 + 单星 IURE”。在此之前，运行结束必须提示 `IURE calculation is not implemented yet`。

要求：

- 模块 2 运行时若输入数据不存在，提示先运行模块 1。
- 模块 3 阶段 A 运行时必须读取模块 2 生成的目标 PRN `orbit_diff` CSV；若缺失则明确提示先运行模块 2，不要求用户逐项输入参数。
- 每次运行创建独立 run 目录或 run ID，并记录配置快照、输入文件哈希、软件版本和输出文件。
- 日志、CSV 和 manifest 中的时间、单位和坐标框架必须明确。

## 11. 测试与最终验收

### 11.1 单元测试

当前状态：39/39 测试通过。已覆盖：

- UTC、BDT、GPST、年积日和周边界转换；
- CNAV1/CNV2 解析、广播轨道位置和 SISAI 字段解析；
- SP3 解析（含 `## first_sow != 0` 的星期内日产品）、Lagrange 插值和 RAC 分解；
- SISAoe 表 2 全等级映射、`ETN=sqrt(T²+N²)`、SISAoc1/SISAoc2/SISAoc 和综合 SISA 公式；
- 故障窗口合并、无故障跳过；
- ECEF、仰角、方位角和测站几何排序；
- 配置校验、CSV 格式、gzip 原子解压和缓存复用；
- 测站观测文件下载与损坏缓存拒绝；
- CRINEX 3 差分解码、RINEX OBS 读取和合成测站 SPP；
- 批处理日期枚举（闰年）、年度数据库构建和 ledger 断点续跑。

阶段 B 仍需新增：orbit-only IURE、CLK 插值、公共钟偏和 IURE 汇总统计测试。

### 11.2 集成测试

已完成的本地集成链路：

```text
下载 -> 原始 .gz 文件落盘 -> gzip 校验 -> 原子解压到 data/processed
-> manifest 记录双哈希 -> 读取明文解析 -> 时间/坐标对齐
-> 位置差 CSV -> SISAoe 门限 -> 故障窗口 CSV
-> 故障时段选站 CSV -> 观测文件下载 -> 测站 manifest
```

批处理链路：

```text
batch 日期枚举 -> 模块 1/2 -> orbit_diff CSV
-> 逐日 ledger -> 年度 windows/epochs/daily/prn_daily CSV + JSON
```

测试不得依赖实时公网。

阶段 B 完成后需扩展为：

```text
故障窗口 CSV -> CRX/OBS 读取 -> SP3/CLK 对齐
-> LOS 投影与 IURE -> 逐历元 CSV -> 测站汇总 CSV
```

### 11.3 真实数据验证

已验证：

- [x] `2024-01-07` 广播星历、SP3、CLK 真实下载与解压；
- [x] 全 BDS PRN 位置差计算：27 文件、621 行、598 有效；
- [x] C30：`SISAI_oe=0`、`SISAoe=2.40 m`、门限 `10.608 m`、最大轨道平面误差 `0.319898 m`；
- [x] C30 无故障窗口时正确跳过测站验证；
- [ ] 真实超限事件的故障窗口选站与观测下载；
- [ ] 生成单星 IURE CSV。

如果站点当前不可达，必须明确写出 DNS、HTTP 或文件路径错误，并提供可重复的本地测试结果；不得声称已完成真实数据下载。

## 12. 交付文件

至少交付：

```text
CMakeLists.txt
README.md
config/config.yaml
src/                       C++20 源码
tests/                     单元测试和集成测试
docs/data_sources.md       站点入口、目录、文件命名和下载方式
docs/data_formats.md       广播星历、SP3、CLK 和 CSV 字段说明
docs/method.md             时间/坐标对齐、测站 SPP、插值和 IURE 公式
docs/limitations.md        当前数据源和实现限制
docs/process.md            当前交付状态、接口、真实验证结果和重启说明
docs/prompt.md             本文件：目标、配置规范、验收标准和交付状态
data/raw/                  原始压缩产品（不提交大文件）
data/processed/            可重建的明文解压缓存（不提交大文件）
data/manifests/            下载与解压 manifest
output/orbit_diff/         模块 2 逐历元位置差、SISAoe/SISAoc 标记和 DIF/SIF/AIF
output/station_selection/  故障窗口和故障时段选站结果
output/spp/                测站包含/排除目标星 SPP 明细
output/fault_db/           年度疑似故障库（fault/suspect/oc_suspect 事件、daily/prn_daily、JSON、ledger）
output/ure/                阶段 B IURE 输出目录（预留）
```

README 必须给出：

- 依赖安装方式；
- CMake 构建命令；
- 配置修改方法；
- 分别运行模块 1、2、3 的命令；
- 输入文件、输出文件和数据目录说明；
- 真实数据验证结果；
- 已知限制。

## 13. 参考论文用途

- `BDS空间信号异常实时检测与排除方法_程春.pdf`
  - 用于 IURE、载波平滑、实时估计和公共钟偏处理背景。
- `BDS_SIS_Anomaly_Since_2013_2016.pdf`
  - 用于广播星历与精密星历比对、worst-URE 和时间基准处理。
- `An Analytical Derivation of The Signal-in-Space Root-Mean-Square User Range Error.pdf`
  - 用于卫星位置误差向用户视线投影的理论依据。
- `BDS-3广播星历空间信号测距误差空间分布特征分析_丁海埔.pdf`
  - 用于广播星历轨道误差、SISRE 和空间分布分析。
- `GNSS空间信号完好性评估与分析_郑洁.pdf`
  - 用于 SIS 完好性背景和评估指标。
- `docs/algorithm/BDS-3系统完好性SISA参数等级转换算法优化.pdf`
  - 用于 `SISAI_oe/SISAI_ocb/SISAI_oc1/SISAI_oc2` 到 SISA 参数的等级转换。
  - 当前实现采用表 2 的等级上限映射；SISAoc1 常数 N 由 `processing.sisa_oc1_constant_n` 配置（默认 10，范围 1..14）。

## 14. 当前交付与后续执行顺序

当前已经完成基础工程、模块 1、模块 2、模块 3 阶段 A 和批处理/年度疑似故障库。后续工作必须从阶段 B 继续，不得重做或回退已完成功能。

### 14.1 重新启动检查

```powershell
cmake -S . -B build -G "MinGW Makefiles" -DCMAKE_BUILD_TYPE=Debug
cmake --build build --parallel 8
ctest --test-dir build --output-on-failure
```

验收基线：`39/39` 测试通过，模块 3 真实无故障分支输出 `fault_windows=0`，2024 年批处理数据库可复现（363/366 天，3 个源文件损坏日期已记录）。

### 14.2 阶段 B 执行顺序

1. ~~解压并解码已选故障时段观测 `.crx.gz`~~（已完成）；
2. ~~解析 RINEX OBS，只读取故障窗口及必要邻域~~（已完成）；
3. ~~实现包含/排除目标星两组测站 SPP~~（已完成）；
4. 确定已知坐标对比和排除目标星前后 SPP 差值的处理门限；
5. 解析 CLK 并插值精密卫星钟差；
6. 实现测站 LOS 和 orbit-only IURE；
7. 评估公共钟偏 `mu(t)` 的稳健估计；
8. 输出逐历元 IURE CSV 和测站汇总 CSV；
9. 扩展测试并同步全部相关文档。

### 14.3 交付纪律

- 不得把当前阶段 A 描述为完整模块 3；
- 不得在未实现 CLK 时输出“完整 IURE”；
- 不得用大量真实数据手工拼凑结果代替可重复程序；
- 不得恢复 RINEX 3 D1/D2 广播星历支持；
- `docs/prompt.md` 描述目标与验收，`docs/process.md` 描述当前状态和重启方式，两者必须同步更新。







