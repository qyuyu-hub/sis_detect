# 北斗广播/精密星历对比与单星 IURE 评估系统

> Repository: `sis_detect` — a program for Signal-in-Space error detection.

`sis-eval` 是一个 C++20 命令行程序，目标是从武汉大学 IGS 数据中心获取北斗广播星历和精密产品，完成时间/坐标对齐、广播/精密位置差、测站筛选和单星 IURE 评估。

当前交付完成基础工程、模块 1（下载/校验/解压）、模块 2（明文读取、广播/精密轨道计算、位置差、RAC 与 SISAoe/SISAoc 异常标记）、模块 3 阶段 A（故障窗口、故障时段选站和观测下载）、CRINEX/Hatanaka 与 RINEX OBS 读取、测站 SPP，以及批处理与年度疑似故障库。模块 3 阶段 B 目前已推进到“包含目标星/排除目标星的两组 SPP”；坐标误差判定、故障确认和 IURE 尚未实现。

> 接手/交接请先读 `docs/process.md` §0「交接速查」，其中包含当前状态、五分钟复现、产物地图、常见坑和文档维护约定。

| 模块/阶段 | 状态 |
|---|---|
| 模块 1 | 已完成 |
| 模块 2 | 已完成 |
| 模块 3 阶段 A | 已完成 |
| 批处理与年度疑似故障库 | 已完成 |
| 模块 3 阶段 B（OBS + SPP） | 部分完成 |
| 模块 3 阶段 B（对比判定 + IURE） | 未完成 |

## 1. 已完成能力

- 武汉大学 IGS 数据中心入口和 AJAX 目录接口发现；
- 指定 UTC 日期查询广播星历、SP3 精密轨道和可选 CLK 钟差；
- 候选产品命名、日期、持续时间和质量优先级筛选；
- 精密产品按所在周（周日至周六）查询并分页取全，支持 `01D/02D/07D` 覆盖判断；
- HTTP/HTTPS/FTP/本地文件传输；
- 重定向、超时、重试、并发和失败候选回退；
- gzip 可解压性、RINEX 4 CNAV1/CNV2、SP3/CLK 内容头和 BDS 内容校验；
- SHA-256、缓存复用、manifest、run ID、配置快照；
- `.gz` 原子解压到 `data/processed/`，生成可直接按行读取的明文缓存；
- 压缩文件和解压文件双哈希与解压缓存复用；
- 时间/坐标基础模块和单元测试；
- RINEX 4 CNAV1/CNV2 明文解析、CNAV 广播轨道计算和 SP3 解析；
- SP3 Lagrange 插值、位置差、径向/沿轨/跨轨分解和 CSV 输出；
- 规则采样和广播星历最大龄期检查；
- IGS 测站目录脚本下载、BDS 能力过滤和原始快照保存；
- 模块 2 输出逐历元轨道平面误差和导航电文 `SISAI_oe` 解码的 `SISAoe`；
- 以 `4.42 × SISAoe` 为门限生成故障窗口；
- 仅在故障窗口内计算测站可见性、仰角/方位角和确定性排序；
- `/igs/obsList` 分批查询，按当天观测文件可用性过滤后再最终选站；
- Hatanaka `.crx.gz` 观测文件下载、gzip 校验、SHA-256 和缓存复用；
- CRINEX 3.x Hatanaka 差分解码、RINEX 3/4 OBS 历元与 BDS B1C/B2a 观测读取；
- 测站 GPS/BDT 时间转换、B1C/B2a 无电离层组合、广播卫星钟差、对流层模型和四未知量 SPP；
- 对每个故障时刻分别输出“包含目标星”和“排除目标星”的 SPP，保留数学结果但不进行故障确认；
- 批处理逐日执行模块 1/2，支持明文产品缓存复用、断点续跑和单日失败继续；
- 年度疑似故障库：故障窗口 CSV、超限历元 CSV、逐日/逐 PRN 汇总 CSV、JSON 清单和 JSONL ledger；
- SISAoc 包络（SISAIocb/oc1/oc2 + `dt = t - t_op`，N 可配置）与综合 SISA 计算；
- OC 观察通道：`|径向误差| > oc_screening_factor × SISAoc` 的疑似窗口和逐历元明细；
- 事件表记录 B1C 完整性标志位 `DIF/SIF/AIF`（`IntegrityFlags` bit2/bit1/bit0）、`SISMAI` 和 `health`，窗口在最大门限比历元取值并统计带标志历元数；
- 批处理可按需跳过精密钟差下载（疑似故障库只依赖轨道差）。

## 2. 依赖

### Windows + MinGW

- CMake 3.21+
- C++20 编译器（当前验证：MinGW GCC 15.2.0）
- zlib（MinGW 自带即可）
- Windows SDK 库：`winhttp`、`wininet`

### 一般构建

```powershell
cmake -S . -B build -G "MinGW Makefiles" -DCMAKE_BUILD_TYPE=Debug
cmake --build build --parallel 8
ctest --test-dir build --output-on-failure
```

Windows/MinGW 下 CMake 会自动修正汇编器查找 `libwinpthread-1.dll` 的路径，并把 `libgcc_s_seh-1.dll`、`libstdc++-6.dll`、`libwinpthread-1.dll` 复制到 `build/`。程序可直接从 `build/` 运行，不要求 VS Code 终端预先配置 MinGW `PATH`。

如果 CMake 未找到 zlib，可显式指定：

```powershell
cmake -S . -B build -G "MinGW Makefiles" `
  -DZLIB_INCLUDE_DIR="<zlib include>" `
  -DZLIB_LIBRARY="<zlib library>"
```

## 3. 配置

所有业务参数都在 `config/config.yaml`。命令行只接受：

```text
--config
--help
--version
```

关键配置：

```yaml
project:
  module: batch           # 当前默认：2024 全年批处理；可切回 1/2/3/all
  log_level: "info"

source:
  base_url: "http://www.igs.gnsswhu.cn"

date:
  utc_date: "2024-01-07"

satellite:
  prn: "C30"

processing:
  sisai_threshold_factor: 4.42
  sisa_oc1_constant_n: 10  # 论文推荐 BDS-3 N=10；N=14 为 GPS ICD 算法

storage:
  broadcast_dir: "data/raw/broadcast"
  precise_dir: "data/raw/precise"
  observation_dir: "data/raw/observations"
  processed_dir: "data/processed"
  manifest_dir: "data/manifests"
  station_dir: "data/metadata/stations"

station:
  list_url: "http://www.igs.gnsswhu.cn/template/default/js/sites.config.js"
  observation_index_url: "http://www.igs.gnsswhu.cn/index.php/igs/obsList"
  observation_file_type: "d"
  min_station_count: 3
  max_station_count: 10
  spp:
    enabled: true
    use_dual_frequency: true
    code_priority: ["C5Q", "C5I", "C1C", "C1P"]
    min_satellites: 5
    max_iterations: 12
    convergence_threshold_m: 0.001

batch:
  start_date: "2024-01-01"
  end_date: "2024-12-31"
  download: "auto"      # auto | always | never
  resume: true
  continue_on_error: true
  download_clock: false  # 疑似故障库只需要轨道差
  station_stage: false
  screening_factor: 1.0  # 辅助观察层：ETN > 1.0 × SISAoe，不是 4.42 故障判据
  oc_screening_factor: 4.42  # |径向| > 4.42 × SISAoc，OC 代理观察层
  db_dir: "output/fault_db"
  db_prefix: "bds_suspected_faults"
```

当前 `project.module` 支持 `1`、`2`、`3`、`all`、`batch` 和 `spp`。`3` 执行故障窗口生成、故障时段选站、观测文件下载，以及包含/排除目标星两组 SPP；`spp` 直接扫描已缓存观测并生成正式 SPP 输出；坐标对比策略、故障确认和 IURE 仍未实现。`batch` 按 `batch.start_date..end_date` 逐日执行模块 1、模块 2，并构建年度疑似故障库。

## 4. 运行

```powershell
.\build\sis-eval.exe --config config/config.yaml
.\build\sis-eval.exe --config config/config.yaml --version
.\build\sis-eval.exe --config config/config.yaml --help
```

模块 1 流程：

```text
读取配置
-> 发现数据中心目录接口
-> 查询候选文件
-> 并发下载首候选
-> 失败时按优先级回退
-> 校验 gzip、文件头和 BDS 内容
-> 原子解压到 data/processed 并校验明文
-> 写缓存、manifest、run 目录
```

模块 2 运行前需将 `project.module` 改为 `2`，并确保对应日期的明文广播星历和 SP3 已存在：

```powershell
.\build\sis-eval.exe --config config/config.yaml
```

模块 2 只读取 RINEX 4 `> EPH Cxx CNV1/CNV2` 记录；`broadcast.message_type` 固定选择 CNV1 或 CNV2。按 `sample_interval_sec` 生成目标时刻；为 0 时直接使用 CNAV ToE。SP3 使用 Lagrange 内插，输出逐 PRN CSV。CSV 同时包含 SISAoe、SISAoc/综合 SISA、`dt_since_top_s`、`sisai_oc_terms` 以及 `sismai/health/integrity_flags/dif/sif/aif`。

模块 3 测站阶段流程：

```text
读取目标卫星模块 2 轨道差 CSV
-> 计算 orbit_plane_error_m = sqrt(T² + N²)
-> 按论文表 2 将 SISAI_oe 解码为 SISAoe
-> 门限 = 4.42 × SISAoe
-> 合并连续超限历元为故障窗口
-> 没有故障窗口时直接结束，不选站、不下载观测
-> 读取目标卫星 SP3
-> 下载并保存 sites.config.js
-> 过滤非 BDS 站
-> 仅在故障窗口内计算每个站的可见性和几何排名
-> 分批查询故障窗口内可见站的 /igs/obsList
-> 去掉当天没有观测文件的站
-> 从剩余站按故障窗口几何排名选取 min..max 个站
-> 下载 Hatanaka CRX 观测文件并校验
-> 解压并解码 Hatanaka CRX，读取故障窗口内的 RINEX OBS
-> 读取 CNV1/CNV2 广播星历，构造 B1C/B2a 测距观测和卫星钟差
-> 分别计算包含目标星、排除目标星的两组测站 SPP
-> 输出故障窗口、选站 CSV、SPP CSV、测站 manifest 和运行元数据
```

已有观测缓存的独立 SPP 复算入口：

```powershell
.\build\sis-eval.exe --config config\spp_2024-01-07.yaml
```

该配置扫描 `data/raw/observations/2024/007/` 中指定的已缓存测站，并正式写出 `output/spp/`、`output/runs/<spp_run_id>/run.json` 和 `spp.log`。

从年度疑似故障库批量验证：

```powershell
.\build\sis-eval.exe --config config\spp_fault_db_2024.yaml
```

`station.spp.source: fault_db` 会读取 SISAoe/SISAoc suspect windows，按事件窗口做卫星轨迹、测站可见性和观测可用性选择，再计算包含/排除目标星两组 SPP。两个模式均与 RINEX OBS 头已知坐标比较，输出事件汇总、逐历元对比和选站记录。当前不设置故障确认门限。

2024 年正式运行结果：120 个疑似窗口中 85 个完成双 SPP 对比，共 20,057 个双 SPP 历元；SISAoe 层 12/19、SISAoc 层 73/101 完成。其余 31 个窗口缺少可用 B1C/B2a SPP 历元，4 个窗口没有可汇总测站。

SPP 已改为按伪距和卫星钟差求信号发射时刻、在发射时刻重算卫星 PVT，并对卫星坐标做地球自转旋转。修正后 85 个完成事件的平均三维误差中位数约 `2.80 m`，平均残差 RMS 中位数约 `0.75 m`；单事件 `2024-01-01/C38/PERT` 从约 `59.5 m` 改善到 `1.50 m`。

每个完成事件还会对目标星伪距残差做 data snooping t 检验：

```text
t_i = v_i / (sigma0 * sqrt(1-h_i))
```

默认双侧 `alpha=0.001`，事件至少3个测试历元且拒绝比例不低于0.5才标记 `target_rejected`。2024 年85个完成事件均完成检验，但没有事件在 `alpha=0.001` 下达标；最大单历元 `|t|` 为2.534。

### 4.1 批处理与年度疑似故障库

把 `project.module` 设为 `batch`，并用 `batch.start_date` / `batch.end_date` 指定 UTC 日期区间（同一自然年、最多 400 天）：

```powershell
.\build\sis-eval.exe --config config/config.yaml
```

每天的处理顺序：

```text
检查 data/processed/<year>/<doy>/ 是否已有明文广播和 SP3
-> 缺失或 batch.download=always 时执行模块 1（可跳过 CLK）
-> 执行模块 2，生成 output/orbit_diff/orbit_diff_<date>_<PRN>.csv
-> 读取当天全部 PRN 轨道差
-> T/N 通道：ETN = sqrt(along^2 + cross^2)，与 4.42 × SISAoe 及 screening_factor × SISAoe 比较
-> OC 通道：|radial_m| 与 oc_screening_factor × SISAoc（dt=t-t_op）比较
-> 连续超限历元合并为窗口，记录 SISMAI/health/IntegrityFlags(DIF/SIF/AIF)
-> 追加 JSONL ledger，记录当天状态和处理特征签名
-> 区间结束后统一扫描 orbit_diff CSV，写出年度数据库
```

批处理行为由以下配置控制：

- `batch.download: auto`：明文产品已存在且非空时跳过模块 1；`always` 总是查询/下载；`never` 只处理已有明文，缺产品记为 `no_products`。
- `batch.resume: true`：复用 ledger 中状态为 `ok` 且签字一致的日期，实现断点续跑。处理特征（电文类型、采样间隔、插值阶数、门限倍率、SISAoc1 常数 N、最大龄期、Helmert 开关、PRN 过滤）变化时自动禁用复用并重建 ledger。
- `batch.continue_on_error: true`：单日失败继续处理后续日期；失败日期会留在 ledger 中，下次运行自动重试。
- `batch.download_clock: false`：不下载 CLK，可显著减少全年带宽和磁盘占用；后续阶段 B 需要完整 IURE 时应设为 `true`。
- `batch.station_stage: false`：默认只做轨道面筛选；设为 `true` 时对命中的每个日期/PRN 调用模块 3 阶段 A 选站与观测下载。当前只由严格故障窗口（4.42 × SISAoe）触发，`suspect_*` 和 `oc_suspect_*` 不会触发测站阶段。
- `batch.write_fault_epochs: true`：额外输出逐历元超限记录。
- `batch.screening_factor: 1.0`：辅助观察层，`ETN > screening_factor × SISAoe` 记为 `suspect`；它不是论文 `4.42 × SISAoe` 故障判据，只用于生成复核名单。与严格故障窗口重叠的 suspect 窗口会被剔除。
- `batch.oc_screening_factor: 4.42`：OC 观察层，`|radial_m| > oc_screening_factor × SISAoc` 记为 `oc_suspect`。`SISAoc` 同时包络径向和钟偏，当前没有精密钟差，只能做径向代理检查，不能当作论文 `|R-C|` 检验。

三条事件通道：

```text
fault      : ETN > 4.42 × SISAoe        -> windows / epochs
suspect    : ETN > 1.0  × SISAoe        -> suspect_windows / suspect_epochs
oc_suspect : |radial| > 4.42 × SISAoc   -> oc_suspect_windows / oc_suspect_epochs
```

注意：全年 366 天的原始 + 明文产品约 5–6 GB；站点目录查询和下载按天串行执行，完整 2024 年运行通常需要数十分钟到数小时，取决于站点响应速度。当前配置已是 2024 全年批处理：再次运行会跳过 363 个已完成日期、重试 3 个源文件损坏日期（失败是预期，见 §6），然后重建数据库；`run.json` 的 `status` 会写为 `partial`。

## 5. 输入与输出

### 原始与明文数据

```text
data/raw/broadcast/YYYY/DOY/
data/raw/precise/YYYY/DOY/
data/raw/observations/YYYY/DOY/<station>/
data/processed/YYYY/DOY/broadcast/
data/processed/YYYY/DOY/precise/
data/metadata/stations/
data/manifests/YYYY-DOY.json
data/manifests/stations_YYYY-DOY.json
```

### 运行记录

```text
output/runs/<run_id>/
  config.yaml
  module1.log
  manifest.json
  run.json
```

manifest 记录实际下载 URL、原始压缩路径、解压明文路径、压缩/解压大小与 SHA-256、产品类型、时间覆盖、解压状态、失败原因和缓存命中情况。

模块 2 输出：

```text
output/orbit_diff/orbit_diff_YYYY-MM-DD_<PRN>.csv
```

模块 3 测站阶段输出：

```text
data/metadata/stations/sites_YYYY-MM-DD.config.js
data/metadata/stations/catalog_YYYY-MM-DD.json
output/station_selection/fault_windows_YYYY-MM-DD_<PRN>.csv
output/station_selection/station_selection_YYYY-MM-DD_<PRN>.csv
output/spp/spp_epochs_YYYY-MM-DD_<PRN>.csv
output/spp/spp_satellites_YYYY-MM-DD_<PRN>.csv
data/manifests/stations_YYYY-DOY.json
```

批处理输出（`batch.db_prefix` 默认 `bds_suspected_faults`）：

```text
output/fault_db/
  bds_suspected_faults_2024.json          年度清单：口径、计数、逐日状态、故障/观察窗口
  bds_suspected_faults_windows_2024.csv   严格故障窗口事件表（4.42 × SISAoe）
  bds_suspected_faults_epochs_2024.csv    严格故障逐历元明细
  bds_suspected_faults_suspect_windows_2024.csv 辅助观察窗口（screening_factor × SISAoe）
  bds_suspected_faults_suspect_epochs_2024.csv  辅助观察逐历元明细
  bds_suspected_faults_oc_suspect_windows_2024.csv OC 观察窗口（oc_screening_factor × SISAoc）
  bds_suspected_faults_oc_suspect_epochs_2024.csv  OC 观察逐历元明细
  bds_suspected_faults_daily_2024.csv     逐日状态、产品来源与最大误差
  bds_suspected_faults_prn_daily_2024.csv 逐日逐 PRN 统计（含未超限日）
  bds_suspected_faults_ledger_2024.jsonl  断点续跑 ledger
output/runs/<run_id>/batch.log
output/runs/<run_id>/run.json
```

`windows` CSV 每个事件包含日期、PRN、UTC/BDT 起止、持续时长、超限历元数、最大/平均轨道平面误差、峰值时刻、峰值门限与 `max_error_to_threshold_ratio`。`prn_daily` CSV 为每个日期 × PRN 保存有效历元数、`SISAI_oe` 范围、`SISAoe` 范围、最大 ETN 和最大门限比，便于换门限重新筛查。JSON 中显式记录 `criterion.scope = orbit plane (along-track/cross-track) only`、`clock_included = false`、`full_iure = false`。

## 6. 真实数据验证

已验证日期：`2024-01-07`、`2026-01-14`。

`2024-01-07` 的完整缓存如下：

| 产品 | 原始文件 | 压缩字节 | 解压字节 |
|---|---|---:|---:|
| CNAV2 广播 | `BRD400DLR_S_20240070000_01D_MN.rnx.gz` | 1,487,556 | 10,436,398 |
| SP3 轨道 | `WUM0MGXFIN_20240070000_01D_05M_ORB.SP3.gz` | 1,014,865 | 2,810,532 |
| CLK 钟差 | `WUM0MGXFIN_20240070000_01D_30S_CLK.CLK.gz` | 3,620,005 | 20,750,053 |

`2026-01-14` 周检索验证返回 `precise_orbit=164`、`precise_clock=151`，成功下载 WUM RAP SP3/CLK。

真实下载对应当日：

```text
BDT  week/sow = 940 / 4.0
GPST week/sow = 2296 / 18.0
```

SHA-256 和 manifest 细节见 `data/manifests/2024-007.json`（本地数据，不提交大文件）。

模块 2 全 BDS PRN 结果：

```text
files=27
rows=621
valid=598
invalid=23
```

C30：

```text
rows=23
mean position_error_3d_m=1.099542
max position_error_3d_m=1.209845
```

无效原因统计：

```text
23  target PRN is absent from SP3
```

模块 3 故障门限真实结果（`2024-01-07 / C30`）：

```text
fault windows=0
fault epochs=0
station validation skipped
```

该日 C30 的 `SISAI_oe=0`，对应 `SISAoe=2.40 m`，允许门限为 `10.608 m`；实际轨道平面误差未超过门限，因此不进入测站验证。模块 3 仍保留故障窗口和无故障分支的本地集成测试。

同日 Hatanaka/OBS/SPP 链路也做了独立真实数据检查：ABPO00MDG 解出 2830 个有观测历元，首历元 12 颗 BDS 卫星可用于 B1C/B2a SPP，包含/排除目标星共 5660 个解全部收敛；首解与 OBS 头参考坐标三维差约 `17.7 m`。NIUM00NIU 的 536 个实际观测历元同样完成两组 SPP。ABMF00GLP 只有旧北斗频点，程序按设计拒绝把它错误映射到 CNV1/CNV2。

### 2024 全年疑似故障库

真实下载并处理 2024 全年后：

```text
days_total=366, days_ok=363, days_failed=3
prn_files=10369, valid_epochs=216516
fault_windows=0, fault_epochs=0              # 4.42 × SISAoe 严格判据
suspect_windows=19, suspect_epochs=124       # 1.0 × SISAoe 辅助观察层
oc_suspect_windows=101, oc_suspect_epochs=349 # 4.42 × SISAoc OC 观察层
```

失败日期为 `2024-10-09`、`2024-11-06`、`2024-11-13`：这 3 天的 `BRD400DLR` 广播文件在站点侧即为截断 gzip，HTTP 和 FTP 下载结果一致，无法通过重试修复。

2024 年 `SISAI_oe` 几乎全部为 `0`（`SISAoe=2.40 m`），严格门限为 `10.608 m`；全年最大轨道平面误差为 `9.039537 m`（`2024-07-06 C35`），最大门限比 `0.456690`，因此严格故障窗口为 0。辅助观察层的 19 个窗口集中在 C38/C39/C40，时间上聚于 3 月、5 月、9 月、11 月和 12 月，可作为后续 IURE 复核的候选。

OC 观察层：2024 年 RINEX 的 `SISAIoc1/SISAIoc2` 均为 `-1`（不可用），`SISAoc` 退化为 `SISAocb`；`SISAI_ocb=-5` 时 `SISAoc=0.43 m`，门限 `4.42×0.43=1.9006 m`。全年 349 个历元、101 个窗口超过该门限，全部集中在 C38/C39/C40，最大门限比 1.327（2024-09-10 C39，`|radial|=2.522 m`）。这与 T/N 观察层的卫星分布一致。

事件表的 `DIF/SIF/AIF` 来自 CNAV 3 bit `IntegrityFlags`（bit2/bit1/bit0），同时记录 `SISMAI` 和 `health`；窗口取门限比最大历元的值，并统计带标志历元数。2024 年被筛出的 124 个 T/N 观察历元和 349 个 OC 观察历元中，`DIF/SIF/AIF` 全部为 0、`SISMAI=15`，即电文未标记完整性告警；这也说明当前异常来自误差门限筛选，而不是卫星自报标志。

2024 年 363 个成功日期中有 149 天使用 IAC 备用精密轨道（WUM 缺日，见 `docs/data_sources.md` §5.1），其余使用 WUM FIN/RAP；跨日一致性分析需按 `daily_2024.csv` 的 `precise_orbit_file` 区分来源。

输出位于 `output/fault_db/`，逐日产品来源见 `bds_suspected_faults_daily_2024.csv`。

## 7. 测试

```powershell
ctest --test-dir build --output-on-failure
```

当前结果：`100% tests passed`，测试程序内部 `39/39` 通过。

测试不依赖公网，使用本地夹具验证下载、解压、配置、时间、坐标、RINEX 4 CNAV1/CNV2 解析、CNAV 广播轨道、SISAoc/综合 SISA 数值、SP3 插值（含 `## first_sow != 0` 的星期内日产品）、RAC、CSV、缓存、SISA 等级映射、故障窗口生成、无故障跳过、故障时段选站、观测下载、CRINEX 3 差分解码、RINEX OBS 读取、合成测站 SPP、日期枚举（闰年）、年度数据库构建、断点续跑和 OC 观察层。

合成夹具不是真实星历，不能把其中的数值当作真实卫星位置或 IURE。

## 8. 文档

- `docs/data_sources.md`：武汉大学 IGS 数据中心的实际接口、命名和下载行为；
- `docs/data_formats.md`：RINEX 4 CNAV1/CNV2、SP3、CLK、manifest 字段；
- `docs/method.md`：时间、坐标、插值、位置差、测站 SPP 和 IURE 公式；
- `docs/limitations.md`：当前限制；
- `docs/process.md`：已完成内容、程序接口、后续模块和重启检查清单；**接手请先读它的 §0「交接速查」和 §2.6「2024 全年结果」**；
- `docs/prompt.md`：目标、配置规范、验收状态和后续执行顺序；
- `docs/algorithm/BDS-3系统完好性SISA参数等级转换算法优化.pdf`：SISA 等级转换依据。

## 9. 已知限制

- `fault/suspect` 通道只做轨道平面（沿轨/跨轨）筛选；`oc_suspect` 通道只用径向误差对 SISAoc 做代理，仍不含精密钟差、公共钟偏和完整 IURE；
- `windows/epochs` 使用论文 4.42 × SISAoe 判据；`suspect_*` 使用 `batch.screening_factor × SISAoe`，只是观察名单，不能当作已确认故障；
- 2024 年严格判据下没有故障窗口；实际可用的是 `suspect_*` 观察层；
- 2024 年 `SISAIoc1/oc2=-1`（不可用），`SISAoc` 退化为 `SISAocb`，OC 观察层的 101 个窗口只是径向代理筛查，不是论文 `|R-C|` 检验；
- 2024-10-09、2024-11-06、2024-11-13 的站点广播文件损坏，年度库标记为 3 天失败；
- 批处理的测站验证默认关闭；开启后按每个日期/PRN 串行执行模块 3 阶段 A，全年运行成本很高；
- 全年批处理未做站点级速率控制；如站点限流，可缩小日期区间并依赖 `resume` 分批续跑；
- 模块 3 阶段 A 已完成，阶段 B 已完成 Hatanaka CRX、RINEX OBS 和测站 SPP；
- 尚未实现 SPP 与已知坐标的比较判定、排除目标星前后差值检验、故障确认和 IURE；
- 当前 SPP 使用广播星历与 B1C/B2a 测距码；单频解只加对流层改正，不做电离层改正，双频可用时使用无电离层组合；
- 尚未实现 IURE、CLK 逐历元解析和公共钟偏估计；
- 站点 HTTPS 证书过期，当前使用 HTTP；
- 真实 FTP 链接尚未做端到端验证；
- 尚未获得真实超限事件的端到端故障窗口选站与观测下载结果。












