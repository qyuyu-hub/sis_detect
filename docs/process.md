# 项目进展与后续重启说明

最后更新：2026-12-10（Asia/Shanghai）

## 0. 交接速查（先读这一节）

### 0.1 一句话状态

`sis-eval 0.1.0` 已完成模块 1、模块 2、模块 3 阶段 A，以及批处理/年度疑似故障库；**模块 3 阶段 B 已完成 CRX/OBS 读取和测站 SPP，CLK、坐标对比判定、故障确认、IURE 与公共钟偏尚未实现**。2024 年数据库已落盘：363/366 天成功，严格故障窗口 0 个，T/N 观察窗口 19 个，OC 径向代理观察窗口 101 个。

### 0.2 接手阅读顺序

1. `README.md` §1（能力）、§3（配置）、§4.1（批处理）；
2. 本文 §1（结论）、§2.6（2024 全年结果）、§7.2（批处理接口）、§10（注意事项）；
3. `config/config.yaml`（当前默认 `module: batch`，2024 全年）；
4. `docs/method.md` §6（SISAoe / SISAoc / OC 口径）；
5. `docs/data_formats.md` §7、§8（模块 2 和数据库字段）；
6. `docs/limitations.md`（哪些结论不能下）；
7. `docs/data_sources.md` §5（WUM 缺日、备用 AC、3 个损坏文件）。

### 0.3 五分钟复现

```powershell
cd D:\c++\re_sis
cmake -S . -B build -G "MinGW Makefiles" -DCMAKE_BUILD_TYPE=Debug
cmake --build build --parallel 8
ctest --test-dir build --output-on-failure
.\build\sis-eval.exe --config config/config.yaml
```

预期：`ctest` 100% 通过；当前配置下批处理会复用 363 个已完成日期，重试 3 个损坏日期（仍然失败），然后重建数据库，约 2 分钟。3 个失败日期不会自动消失，详见 §2.6。

### 0.4 产物地图

```text
data/raw/                     原始 .gz（约 0.9 GB）
data/processed/               明文 .rnx/.sp3（约 4.6 GB）
output/orbit_diff/            模块 2 逐 PRN CSV（约 84 MB）
output/fault_db/              2024 年度数据库（约 2.6 MB）
output/runs/<run_id>/         每次运行的 config.yaml、run.json、日志
output/station_selection/     模块 3 阶段 A 的窗口和选站 CSV
output/spp/                   故障窗口内包含/排除目标星的测站 SPP
data/manifests/               YYYY-DOY.json、stations_YYYY-DOY.json
```

### 0.5 下次继续做什么

优先级建议：

1. **模块 3 阶段 B 下一段**：确定“SPP 对已知坐标误差”和“排除目标星前后 SPP 差值”的处理门限与判定流程；
2. 用 T/N 和 OC 两个观察层筛出的 C38/C39/C40 事件做真实测站验证，再进入 orbit-only IURE；
3. 若接入 CLK：把 `batch.download_clock` 设为 `true`，补精密钟差和公共钟偏，OC 通道才能从“径向代理”升级为论文的 `|R-C|` 检验；
4. 工程性改进：Chebyshev、`start_utc/end_utc`、天线相位中心、日期级并发/站点限速。

### 0.6 不要踩的坑

- **CLI 不接收日期/PRN/路径/门限**，所有业务参数只改 `config/config.yaml`；这是项目硬约束。
- **不要重新下载 2024 数据**：明文已缓存，重算模块 2 用 `resume: false` + `download: auto` 即可，约 10–20 分钟。
- **SPP 目前只输出数学解**：CSV 同时给出包含/排除目标星两组 SPP，尚未比较已知坐标误差，也没有“通过/未通过”或故障确认字段。
- **`resume` 签字**包含电文类型、采样、插值阶数、门限倍率、`sisa_oc1_constant_n`、最大龄期、Helmert、PRN 过滤；改这些会触发全年重算。`screening_factor`/`oc_screening_factor` 不在签字内，只影响建库，可直接重建。
- **`SISAIoc1/oc2 = -1` 是 RINEX 的“不可用”**，不是等级 0；2024 年几乎全部如此，因此 `SISAoc = SISAocb`、`dt=0`，`sisai_oc_terms=ocb_only`。
- **OC 通道是径向代理**：SISAoc 包络径向+钟偏，没有 CLK 时不能宣称论文 `|R-C|` 检验或已确认故障。
- **严格 T/N 判据在 2024 年检出为 0**：`SISAI_oe` 几乎全为 0（SISAoe=2.4 m，门限 10.608 m），全年最大 ETN 9.04 m、最大门限比 0.457。不要把它误写成“程序没跑”。
- **3 个失败日期是源文件损坏**：`2024-10-09/11-06/11-13` 的 `BRD400DLR` gzip 截断并追加 HTML，HTTP/FTP 都一样；不是重试或代码问题。
- **WUM 缺日**：程序会回退到 IAC/COD/GRG；2024 年 363 个成功日期中有 **149 天使用 IAC**，不是 WUM。跨日一致性分析必须按 `daily_2024.csv` 的 `precise_orbit_file` 区分来源。
- **SP3 历元按 `*` 行日历标签解析**，不要退回按 `## first_sow` 假设的旧实现，否则周中日期会整体偏一天。
- **CSV 被 Excel 占用**：建库会回退写入 `*_new.csv`，并在 JSON `files` 中记录实际路径；关闭 Excel 后重跑即可恢复规范文件名。
- **改代码后同步文档**：配置/字段/算法/结果变化时，至少更新 `README.md`、`docs/process.md`、`docs/method.md`、`docs/data_formats.md`、`docs/limitations.md`，并更新本文顶部日期和测试数量。

### 0.7 文档维护对照表

| 变更类型 | 必须同步 |
|---|---|
| 配置字段/默认值/范围 | `config/config.yaml` 注释、README §3、`docs/prompt.md` §6、`docs/process.md` §7.2 |
| 算法公式/常数/口径 | `docs/method.md`、`docs/data_formats.md`、`docs/process.md` §2 |
| CSV/JSON 字段 | `docs/data_formats.md` §7/§8、README §5、`docs/process.md` §7 |
| 真实运行结果 | `docs/process.md` §2.6、README §6；写清日期、计数、失败原因 |
| 测试数量/覆盖 | README §7、`docs/process.md` §1.1/§2.1/§11、`docs/prompt.md` §0/§11 |
| 数据源/缺日/损坏文件 | `docs/data_sources.md`、`docs/process.md` §0.6、`docs/limitations.md` |

### 0.8 交接前检查

1. `cmake --build build --parallel 8` 与 `ctest --test-dir build --output-on-failure` 通过；
2. `output/fault_db/bds_suspected_faults_2024.json` 可解析，`counts.days_ok=363`、`days_failed=3`；
3. `output/fault_db/` 下没有 `*_new.csv` 残留（有则说明当时 CSV 被占用）；
4. `daily_2024.csv` 的 3 个 `failed` 日期与本节记录一致；
5. `config/config.yaml` 的 `resume` 为 `true`，`module` 为预期的 `batch` 或目标模块；
6. 磁盘剩余空间足够（当前 `data/raw` 0.9 GB + `data/processed` 4.6 GB + `output` 约 0.1 GB）。

## 1. 当前结论

当前版本 `sis-eval 0.1.0` 已完成模块 1、模块 2、模块 3 阶段 A（SISAoe 故障窗口 + 故障时段选站 + 观测文件下载）、CRINEX/Hatanaka 与 RINEX OBS 读取、测站 SPP，以及批处理与年度疑似故障库：

- C++20 + CMake 基础工程；
- 统一 YAML 配置加载与严格校验；
- 日志、run ID、运行目录和配置快照；
- UTC/BDT/GPST/DOY 时间基础；
- ECEF/WGS-84、ENU、LOS、仰角/方位角、RAC 和 Helmert 基础函数；
- 武汉大学 IGS 数据中心入口发现、周检索、分页和候选排序；
- HTTP/HTTPS/FTP/本地 `file:` 传输；
- gzip 原子解压、双哈希、明文缓存和缓存复用；
- RINEX 4 CNAV1/CNV2 消息识别与 BDS CNAV 星历读取；
- SP3-a/b/c/d 解析；
- BDS CNAV 广播轨道位置计算；
- SP3 Lagrange 插值和速度估计；
- 广播减精密位置差、三维误差和 RAC 分解；
- 规则采样、广播星历最大龄期检查；
- 模块 2 逐 PRN CSV 和运行元数据；
- 测站目录脚本下载、原始快照与来源元数据落盘；
- 基于 SP3 的测站仰角/方位角、可见时长和确定性几何排序；
- 模块 2 逐历元轨道平面误差、SISAI_oe 解码得到的 SISAoe 和 `4.42 × SISAoe` 动态门限；
- 连续超限历元合并为故障窗口，无故障时跳过测站验证；
- 测站几何筛选只使用故障窗口，不再使用全天可见统计；
- 观测目录 `/igs/obsList` 分批查询、分页读取和当天文件可用性过滤；
- 最终只从“故障窗口内可见且有当天观测文件”的测站中选择；
- Hatanaka `.crx.gz` 观测文件原子下载、gzip 校验、SHA-256 和缓存校验；
- CRINEX 3.x Hatanaka 差分解码和 RINEX 3/4 OBS 解析；
- B1C/B2a 测距码、广播卫星钟差、对流层模型和四未知量 SPP；
- 故障时刻“包含目标星”和“排除目标星”两组 SPP；
- 测站选择 CSV、测站 manifest 和运行元数据；
- 批处理逐日编排（模块 1 → 模块 2 → 故障窗口扫描），支持明文缓存复用、断点续跑和单日失败继续；
- 年度疑似故障库输出：故障窗口 CSV、超限历元 CSV、逐日/逐 PRN 汇总 CSV、JSON 清单和 JSONL ledger；
- SISAoc 包络（SISAIocb/oc1/oc2、`dt=t-t_op`、N 可配置）与综合 SISA 计算；
- OC 径向代理观察通道（`|radial| > oc_screening_factor × SISAoc`）；
- 事件表记录 `SISMAI/health/IntegrityFlags(DIF/SIF/AIF)`；
- 批处理可关闭精密钟差下载，疑似故障库仅依赖轨道差；
- 本地无公网单元/集成测试。

模块 3 的已知坐标对比判定、排除目标星前后差值检验、CLK 逐历元解析、公共钟偏估计、IURE 和测站汇总尚未实现。

2024 年度疑似故障库已完成：366 天中 363 天成功，3 天因站点广播文件损坏无法下载；严格判据（4.42 × SISAoe）下没有故障窗口，SISAoe 辅助观察层（1.0 × SISAoe）得到 19 个窗口/124 个历元，SISAoc 径向代理观察层（4.42 × SISAoc）得到 101 个窗口/349 个历元。详见 §2.6。

### 1.1 交付状态表

| 内容 | 状态 | 可复现证据 |
|---|---|---|
| C++20/CMake 工程 | 已完成 | `cmake --build build` |
| 单元/本地集成测试 | 已完成 | `ctest` 通过，测试程序 `39/39` |
| 模块 1 | 已完成 | `2024-01-07`、`2026-01-14` 真实下载验证 |
| 模块 2 | 已完成 | 27 个 BDS PRN CSV，621 行，598 有效 |
| 模块 3 阶段 A | 已完成 | SISA 门限、故障窗口、窗口内选站、观测下载 |
| 批处理与年度疑似故障库 | 已完成 | 2024 全年：363/366 天、10369 个 PRN 日、19+101 个观察窗口 |
| 模块 3 阶段 B（OBS + SPP） | 部分完成 | CRINEX/OBS、广播钟差、包含/排除目标星 SPP |
| 模块 3 阶段 B（判定 + IURE） | 未完成 | 坐标对比、差值检验、CLK、公共钟偏、IURE |

阶段 A 的完成不等同于完整模块 3。交付时必须明确区分。

Windows/MinGW 构建已加入两项环境修正：

- 编译时通过 `-B<MinGW bin>` 让 GCC 使用包含 `libwinpthread-1.dll` 的汇编器目录；
- 构建后自动把 `libgcc_s_seh-1.dll`、`libstdc++-6.dll`、`libwinpthread-1.dll` 复制到 `build/`，使 VS Code 或普通终端无需依赖 MinGW `PATH` 即可运行。

## 2. 已验证结果

### 2.1 构建与测试

```powershell
cmake -S . -B build -G "MinGW Makefiles" -DCMAKE_BUILD_TYPE=Debug
cmake --build build --parallel 8
ctest --test-dir build --output-on-failure
```

最近结果：`100% tests passed, 0 tests failed out of 1`。测试可执行文件内部包含 36 个测试用例，覆盖：

- UTC、BDT、GPST、DOY 和周范围；
- WGS-84 ECEF 往返；
- ENU、LOS、仰角；
- RAC 分解；
- 配置读取、缺字段、YAML 重复键；
- 广播/精密候选排序和 `07D` 周产品；
- gzip 解压、截断/超限拒绝、明文缓存复用；
- RINEX 4 CNV1/CNV2 共享解析器；
- 真实 C30 CNV2 小样本广播位置与 SP3 差值；
- 真实 C19 CNV1 小样本解析与轨道计算；
- SP3 节点插值和速度；
- 模块 2 CSV 全链路；
- `sample_interval_sec=600` 规则采样及无效原因；
- `SISAI_oe/SISAI_ocb = -15..14` 等级上限映射；
- SISAoc1（N=14/N=10）、SISAoc2、SISAoc 与综合 SISA 公式；
- `ETN=sqrt(T²+N²)` 轨道平面误差和 `4.42 × SISAoe` 故障标记；
- 测站目录解析、BDS 能力过滤、可见性和确定性排序；
- 连续超限历元合并为故障窗口、无故障时跳过测站验证；
- 窗口内几何高排名站缺少观测文件时自动跳过并继续选择；
- 本地模拟 `obsList` 查询、`.crx.gz` 下载、缓存校验和测站 manifest；
- 批处理日期枚举（含 2024 闰日）、单日离线批处理、年度数据库构建和 ledger 断点续跑；
- 辅助观察层（`screening_factor × SISAoe`）与严格故障层的分离和去重；
- OC 径向代理观察层（`oc_screening_factor × SISAoc`）与 `dt_since_top_s`；
- `sismai/health/integrity_flags` 解析及 `DIF/SIF/AIF` 拆分；
- SP3 星期内日产品（`## first_sow != 0`）按历元日历标签解析。
- CRINEX 3 初始弧和差分观测恢复、RINEX OBS 字段读取；
- 合成卫星几何下的四未知量 SPP 位置和接收机钟差恢复。

### 2.2 真实模块 1 验证

已验证日期：`2024-01-07`、`2026-01-14`。

`2024-01-07` 的真实明文缓存：

| 产品 | 文件 | 压缩字节 | 解压字节 |
|---|---|---:|---:|
| CNV2 广播 | `BRD400DLR_S_20240070000_01D_MN.rnx.gz` | 1,487,556 | 10,436,398 |
| SP3 | `WUM0MGXFIN_20240070000_01D_05M_ORB.SP3.gz` | 1,014,865 | 2,810,532 |
| CLK | `WUM0MGXFIN_20240070000_01D_30S_CLK.CLK.gz` | 3,620,005 | 20,750,053 |

`2026-01-14` 周检索返回 `precise_orbit=164`、`precise_clock=151`，成功下载 WUM RAP SP3/CLK。

### 2.3 真实模块 2 验证

广播输入：

```text
data/processed/2024/007/broadcast/BRD400DLR_S_20240070000_01D_MN.rnx
```

精密输入：

```text
data/processed/2024/007/precise/WUM0MGXFIN_20240070000_01D_05M_ORB.SP3
```

RINEX 解析结果：

```text
records=648
duplicates=449
unhealthy=0
malformed=1
```

SP3 结果：

```text
version=d
frame=IGS20
interval=300 s
```

全 BDS PRN 运行结果：

```text
files=27
rows=621
valid=598
invalid=23
```

无效原因：

```text
23  target PRN is absent from SP3
```

C30 单星结果：

```text
valid rows=23
mean 3D position error=1.099542 m
max 3D position error=1.209845 m
```

CNV1 C19 单星结果：

```text
valid rows=23
mean 3D position error=1.254565 m
max 3D position error=1.389741 m
```

这些差值仅代表当前 CNAV2 广播/精密产品对比，不等同于完整 IURE。

输出目录：

```text
output/orbit_diff/orbit_diff_2024-01-07_<PRN>.csv
output/runs/<run_id>/
```

### 2.4 真实模块 3 阶段 A 验证

日期 `2024-01-07`、目标星 `C30` 的故障门限实测结果：

```text
SISAI_oe=0
SISAoe upper bound=2.40 m
threshold=4.42 * 2.40 = 10.608 m
max orbit plane error=0.319898 m
mean orbit plane error=0.220162 m
fault windows=0
fault epochs=0
station validation=skipped
```

该日目标卫星实际轨道平面误差未超过 `4.42 × SISAoe` 门限，因此没有进入测站目录查询和观测下载。此前的“全天几何选站”逻辑已移除。

本地集成测试使用合成超限轨道差验证了故障窗口生成、窗口内测站筛选和观测文件下载；另有一个无故障用例验证不触发测站验证。

### 2.5 批处理单日真实验证

日期 `2024-01-08`，`module: batch`、`download: auto`、`download_clock: false`：

```text
broadcast = BRD400DLR_S_20240080000_01D_MN.rnx (10,455,664 bytes)
precise   = WUM0MGXFIN_20240080000_01D_05M_ORB.SP3 (2,787,204 bytes)
RINEX NAV: records=648
SP3: version=d, frame=IGS20, interval=300 s
module 2: files=27, rows=619, valid=596, invalid=23
invalid reason: 23 target PRN is absent from SP3
fault windows=0, fault epochs=0
max orbit plane error=1.627188 m (C42), max threshold ratio=0.153392
```

该日没有 PRN 超过 `4.42 × SISAoe` 门限，数据库正确记录 `fault_windows=0`。

### 2.5.1 真实观测解码与 SPP 验证

使用 `2024-01-07` 已下载的 Hatanaka 观测和当日 CNV1/CNV2 广播星历做真实链路检查：

| 测站 | 解码历元 | 文件中 B1C/B2a 可用的 BDS 状态 | SPP 结果 |
|---|---:|---|---|
| ABPO00MDG | 2830 个有观测历元 | 首历元 12 颗 | `include_target + exclude_target` 共 5660 解，全部收敛 |
| NIUM00NIU | 536 个有观测历元 | 首历元 12 颗 | 共 1072 解，全部收敛 |
| ABMF00GLP | 2880 个历元 | 首历元 0 颗可用（只有旧信号） | 不进入 SPP，避免频点不匹配 |

ABPO 首历元 SPP 与 OBS 头 `APPROX POSITION XYZ` 的三维差约 `17.7 m`。该数值只用于确认广播星历 SPP 量级和链路可运行，**不是**故障判定，也不是精密定位精度。

### 2.5.2 2024 疑似窗口 SPP 对比

使用 `output/fault_db` 的 19 个 SISAoe 疑似窗口和 101 个 SISAoc 疑似窗口，共 120 个事件窗口。流程为：

```text
读取 date/prn/start/end
-> 广播星历生成窗口内目标星轨迹
-> 按可见性选站并查询/下载观测
-> 每个窗口最多保留 1 个最优站
-> 包含目标星 SPP / 排除目标星 SPP
-> 与 RINEX OBS 头 APPROX POSITION XYZ 比较
```

结果：

```text
events=120
computed_events=85
no_spp_epoch=31
no_candidate_summary=4
selected_downloads=119 (cache_hit=119 after completed rerun)
download_failed=1
SPP_pairs=20057
```

SISAoe 层 12/19 个事件完成对比，SISAoc 层 73/101 个事件完成对比。修改为发射时刻卫星 PVT 和地球自转坐标旋转后，85 个完成事件的平均三维误差中位数约 `2.80 m`，平均残差 RMS 中位数约 `0.75 m`。失败的主要原因是站址文件没有可用的 B1C/B2a 测距观测、少数 CRINEX 文件变体无法完整解码，以及 1 个下载 HTTP 500。

85 个完成事件中：

- 12 个事件排除目标星后平均三维坐标误差下降；
- 73 个事件排除后误差上升；
- 2 个事件改善超过 `0.5 m`；
- 当前改善量最大的是 `2024-05-18/C38/SISAoc`（4 个双 SPP 历元，平均改善 `3.0996 m`）；样本量较大的 `2024-09-02/C39/SISAoc` 为 364 个历元、平均改善 `2.6431 m`，仍需独立复核。

目标星 data snooping 使用双侧 Student-t，默认 `alpha=0.001`，事件汇总要求至少3个测试历元且拒绝比例不低于0.5。2024 年结果：

```text
85 个完成事件全部进行了目标星 t 检验
target_rejected: 0
not_rejected: 85
target_not_tested: 31
最大单历元 |t|: 2.534
```

在严格的 `alpha=0.001` 下，没有事件达到卫星级伪距残差拒绝条件。当前 SPP 坐标差和 t 检验应分开解释：位置差表示两次解的相对变化，t 检验判断目标星残差是否偏离同一噪声分布。

输出：

```text
output/spp/spp_fault_db_suspects_2024_summary.csv
output/spp/spp_fault_db_suspects_2024_epochs.csv
output/spp/spp_fault_db_suspects_2024_stations.csv
```

### 2.6 2024 全年批处理结果

运行配置：`module: batch`、`start_date=2024-01-01`、`end_date=2024-12-31`、`download=auto`、`download_clock=false`、`station_stage=false`、`screening_factor=1.0`、`oc_screening_factor=4.42`、`sisa_oc1_constant_n=10`。全年真实下载并处理完成后：

```text
days_total=366
days_ok=363
days_failed=3           # 2024-10-09, 2024-11-06, 2024-11-13
prn_files=10369
valid_epochs=216516
fault_windows=0         # 4.42 × SISAoe 严格判据
fault_epochs=0
suspect_windows=19      # 1.0 × SISAoe 辅助观察层
suspect_epochs=124
```

失败原因：这 3 天的 `BRD400DLR_S_2024..._01D_MN.rnx.gz` 在站点侧就是截断的 gzip 流，下载后追加了 HTML 页脚；HTTP 和 FTP 下载均得到相同结果，无法通过重试修复。

观测到的 `SISAI_oe` 几乎全部为 `0`（对应 `SISAoe=2.40 m`，门限 `10.608 m`），极少数为 `1`（`SISAoe=3.40 m`）。全年逐 PRN 最大轨道平面误差为 `9.039537 m`（`2024-07-06 C35`），最大门限比仅 `0.456690`，因此严格故障窗口为 0。这说明在 BDS-3 CNAV 当前“统一声明等级 0”的情况下，4.42 倍门限几乎没有检出能力。

辅助观察层在 `1.0 × SISAoe` 下得到：

```text
19 个窗口，124 个历元
涉及 PRN：C38(8), C39(6), C40(5)
集中在：2024-03-09/10、05-22..24、09-09..11、11-20..23、12-01、12-21..23
最大门限比：1.566150（2024-05-23 00:59-12:59 C38, max ETN 3.758759 m）
```

这些是“误差超过电文自行声明精度上界”的复核候选，不是已确认的 SIS 故障。

OC 观察层在 `4.42 × SISAoc` 下得到：

```text
101 个窗口，349 个历元
涉及 PRN：C39(65), C38(25), C40(11)
SISAoc 全部为 0.43 m（SISAI_ocb=-5, SISAIoc1/oc2=-1 → ocb_only）
门限 4.42×0.43 = 1.9006 m；最大 |radial| = 2.522 m（2024-09-10 C39）
最大门限比 1.327
```

2024 年 RINEX 的 `SISAIoc1/SISAIoc2` 全为 `-1`（不可用），`dt=0`（t_op=ToE），因此 `SISAoc` 只含 `SISAocb`。OC 通道是径向代理筛查，不能当作论文 `|R-C|` 检验；其结果与 T/N 观察层集中在同一批卫星（C38/C39/C40），可相互印证。

事件表新增 CNAV 完整性状态：`sismai`、`health`、`integrity_flags`、`dif`、`sif`、`aif`（`integrity_flags` bit2/bit1/bit0）。窗口表记录门限比最大历元的 `sismai_at_max_ratio / health_at_max_ratio / integrity_flags_at_max_ratio / dif_at_max_ratio / sif_at_max_ratio / aif_at_max_ratio` 和 `epochs_with_integrity_flag`。2024 年 124 个 T/N 观察历元和 349 个 OC 观察历元的 `DIF/SIF/AIF` 全部为 0、`SISMAI=15`，电文未自报完整性告警。

输出数据库：

```text
output/fault_db/bds_suspected_faults_2024.json
output/fault_db/bds_suspected_faults_windows_2024.csv          # 0 事件
output/fault_db/bds_suspected_faults_epochs_2024.csv           # 0 历元
output/fault_db/bds_suspected_faults_suspect_windows_2024.csv  # 19 事件
output/fault_db/bds_suspected_faults_suspect_epochs_2024.csv   # 124 历元
output/fault_db/bds_suspected_faults_oc_suspect_windows_2024.csv  # 101 事件
output/fault_db/bds_suspected_faults_oc_suspect_epochs_2024.csv   # 349 历元
output/fault_db/bds_suspected_faults_daily_2024.csv
output/fault_db/bds_suspected_faults_prn_daily_2024.csv        # 10369 行
output/fault_db/bds_suspected_faults_ledger_2024.jsonl
```

`daily_2024.csv` 的 `broadcast_file` / `precise_orbit_file` 记录了每天实际使用的产品；WUM 缺日的回退情况见 `docs/data_sources.md` §5.1。2024 年 363 个成功日期中有 149 天使用 IAC，跨日一致性分析必须按来源区分。

## 3. 数据流

```text
武汉大学 IGS 数据中心
-> 广播日产品 + 精密所在周产品
-> 下载 .gz 到 data/raw
-> 原子解压到 data/processed
-> 模块 2 读取明文
-> RINEX 4 CNAV1/CNV2 消息识别与解析
-> SP3 解析与 Lagrange 插值
-> 广播位置、精密位置和速度
-> 时间/框架对齐
-> 位置差、RAC、三维误差
-> orbit_diff CSV

模块 2 orbit_diff CSV
-> ETN = sqrt(T² + N²)
-> SISAI_oe 按表 2 解码为 SISAoe
-> ETN > 4.42 × SISAoe 标记异常历元
-> 连续异常历元合并为故障窗口
-> 无故障窗口：结束，不选站、不下载
-> 有故障窗口：读取 SP3，仅计算窗口内测站可见性
-> sites.config.js 下载与 BDS 能力过滤
-> /igs/obsList 分批查询观测可用性
-> 窗口内几何顺序 + 观测可用性选站
-> 下载 .crx.gz 到 data/raw/observations
-> 故障窗口 CSV + 选站 CSV + 测站 manifest
```

批处理数据流：

```text
batch.start_date..end_date
-> 逐日：明文缓存检查 -> 模块 1（可跳过 CLK）-> 模块 2
-> T/N 通道：ETN 与 4.42 × SISAoe、screening_factor × SISAoe 比较
-> OC 通道：SISAoc（dt=t-t_op）与 |radial| 比较
-> 超限历元/故障窗口统计，附带 SISMAI/health/DIF/SIF/AIF
-> 追加 ledger（处理特征签名 + 状态）
-> 区间结束后统一扫描 orbit_diff CSV
-> windows/epochs/suspect/oc_suspect/daily/prn_daily CSV + 年度 JSON + run.json
```

## 4. 目录结构

```text
include/sis_eval/
  anomaly.hpp
  bds_orbit.hpp
  batch.hpp
  rinex_nav.hpp
  sp3.hpp
  module2.hpp
  module3.hpp
  station.hpp
  ...
src/
  app/batch.cpp
  app/module1.cpp
  app/module2.cpp
  app/module3.cpp
  analysis/anomaly.cpp
  station/station.cpp
  core/
  data/
  ephemeris/
    bds_orbit.cpp
    rinex_nav.cpp
    sp3.cpp
  net/
tests/
  fixtures/module2/
  fixtures/module3/
  test_ephemeris.cpp
  test_integration_module2.cpp
  test_station.cpp
  test_anomaly.cpp
  test_integration_module3.cpp
  test_batch.cpp
  ...
```

## 5. 命令行接口

```text
sis-eval [--config <path>] [--help] [--version]
```

项目模块：

- `module: 1`：下载、校验、解压；
- `module: 2`：读取明文、计算位置差并输出 CSV；
- `module: 3`：SISAoe 门限、故障窗口、窗口内选站、观测下载和两组测站 SPP；完成后明确提示坐标判定和 IURE 尚未实现；
- `module: batch`：按 `batch.start_date..end_date` 逐日执行模块 1/2，构建年度疑似故障库；
- `module: spp`：扫描 `data/raw/observations` 下已缓存观测，直接生成 `output/spp` 正式 SPP 输出；
- `module: all`：依次执行模块 1、2、3 阶段 A 和 SPP；完成后明确提示坐标判定和 IURE 尚未实现。

## 6. 模块 2 主要接口

### 6.1 RINEX 4 CNAV1/CNV2

```cpp
ephemeris::RinexNavData parse_rinex_nav(const std::filesystem::path& path,
                                           const std::string& required_message_type = "CNV2");
std::int64_t bdt_seconds(const BdsEphemeris& ephemeris);
```

处理：

- 仅 RINEX 4.00 `> EPH Cxx CNV1/CNV2`；
- CNV1/CNV2 共享 10 行解析器；
- 解析 SatType、A_dot、Delta n0_dot、SISAI_oe/SISAI_ocb/SISAI_oc1/SISAI_oc2、ISC/TGD、SISMAI、健康与 IODE；
- CNV1 与 CNV2 第 8 行 ISC 字段位置分别处理；
- 同 PRN + BDT week + ToE 首次记录保留，重复计数；
- BDT 连续秒。

### 6.2 SP3

```cpp
Sp3Data parse_sp3(const std::filesystem::path& path, const TimeConverter& converter);
InterpolationResult interpolate_sp3_lagrange(const std::vector<Sp3Sample>& samples,
                                              std::int64_t target_bdt_seconds,
                                              int order,
                                              double max_gap_s);
```

处理：

- SP3-a/b/c/d；
- 坐标框架识别；
- GPST 周/周秒转换为内部 BDT；
- BDS `PCxx` 位置；
- Lagrange 位置插值和速度导数；
- 覆盖边界、最少节点数和最大节点间隔检查。

### 6.3 广播轨道

```cpp
BroadcastOrbitState broadcast_orbit_state(const BdsEphemeris&, std::int64_t target_bdt);

```

处理：

- CNAV 时变半长轴 Ak = A0 + A_dot tk；
- CNAV 平均角速度 nA = n0 + Delta n0 + 0.5 Delta n0_dot tk；
- 标准 CNAV ECEF 轨道公式；
- 数值速度；
- 健康、偏心和位置合法性检查。

### 6.4 模块 2 编排

```cpp
Module2Result run_module2(const config::Config& config,
                          const std::filesystem::path& config_path,
                          logging::Logger& logger);
```

规则：

- 从 manifest 或 `data/processed/YYYY/DOY/` 查找明文输入；
- `prn_filter` 为空时处理全部 BDS PRN；
- `sample_interval_sec=0` 时逐广播 TOE；
- `sample_interval_sec>0` 时按 UTC 日生成规则采样；
- 广播星历龄期超过 `max_broadcast_age_sec` 时输出无效行；
- 从 CNAV `SISAI_oe` 按论文表 2 解码 SISAoe，并按 `4.42 × SISAoe` 标记轨道平面误差超限历元；
- 从 `SISAI_ocb/oc1/oc2`、`t_op` 和配置的 N 计算 `dt_since_top_s / sisa_oc_m / sisa_m`，`SISAIoc1/oc2=-1` 按不可用处理（0 贡献）；
- 输出 `sismai/health/integrity_flags/dif/sif/aif`，其中 `dif/sif/aif` 由 `IntegrityFlags` 的 bit2/bit1/bit0 拆分；
- 无 SP3、超出覆盖、节点间隔超限、健康异常均输出 `valid=false` 和原因。

## 7. CSV 字段

```text
epoch_utc,bdt_week,bdt_sow,prn
brdc_x_m,brdc_y_m,brdc_z_m
prec_x_m,prec_y_m,prec_z_m
dx_m,dy_m,dz_m
radial_m,along_track_m,cross_track_m
position_error_3d_m,orbit_plane_error_m
sisa_oe_m,sisai_oe_threshold_m,sisai_oe_exceeded
sisai_oe,sisai_ocb,sisai_oc1,sisai_oc2
time_scale,coordinate_frame,valid,error_note
brdc_frame,prec_frame,frame_alignment
interpolation_method,interpolation_order
dt_since_top_s,sisa_oc_m,sisa_m,sisai_oc_terms
sismai,health,integrity_flags,dif,sif,aif
```

无效行保留历元、PRN、框架和原因，数值字段为空，不写伪造零值。

### 7.1 模块 3 阶段 A 接口

```cpp
station::StationCatalog fetch_station_catalog(const net::HttpClient&, const std::string& url);
std::vector<station::VisibilityStats> evaluate_visibility(...);
std::vector<station::VisibilityStats> rank_visible_stations(
    const std::vector<station::VisibilityStats>& visibility);
std::vector<anomaly::OrbitSisaiSample> load_orbit_sisai_samples(...);
std::vector<anomaly::FaultWindow> detect_fault_windows(...);
std::vector<station::ObservationCandidate> fetch_observation_candidates(...);
station::ObservationDownload download_observation(...);
Module3Result run_module3_station_stage(...);
```

选站规则：

1. 读取模块 2 的目标 PRN 轨道差 CSV，计算逐历元 `orbit_plane_error_m = sqrt(T²+N²)`；
2. 按论文表 2 将每条广播星历 `SISAI_oe` 解码为 `SISAoe`；
3. 当 `orbit_plane_error_m > 4.42 × SISAoe` 时标记异常，并将连续异常历元合并为故障窗口；
4. 无故障窗口时直接结束，不查询测站目录、不下载观测文件；
5. 对有故障的情况，下载 `sites.config.js` 并过滤非 BDS 测站；
6. 对每个故障窗口及其相邻半个 SP3 采样间隔计算测站可见性；
7. 仅在故障窗口内做确定性几何排序，不截断；
8. 对窗口内可见站分批查询 `/igs/obsList`，过滤当天无观测文件的站；
9. 每个窗口至少选择 `min_station_count`、至多 `max_station_count` 个可用站；
10. 下载选中站观测文件，执行非空、gzip 和 SHA-256 校验；
11. 输出故障窗口 CSV、选站 CSV、测站 manifest、原始目录快照和目录来源元数据。

### 7.2 批处理接口

```cpp
std::vector<time::CivilDate> enumerate_dates(const time::CivilDate& start,
                                             const time::CivilDate& end);

BatchDatabaseResult build_fault_database(const config::Config& config,
                                         const std::map<std::string, BatchDayRecord>& day_records,
                                         const std::string& run_id,
                                         logging::Logger& logger);

BatchResult run_batch(const config::Config& config,
                      const std::filesystem::path& config_path,
                      logging::Logger& logger);
```

`run_batch` 规则：

1. 按 `batch.start_date..end_date` 逐日构造日期配置，模块 1/2 全部使用该日期；
2. `batch.download=auto` 时若 `data/processed/<year>/<doy>/` 已有非空 `.rnx` 和 `.sp3` 则跳过模块 1；
3. `batch.download=never` 时只处理已有明文，缺产品记为 `no_products`；
4. 每天执行模块 2，然后扫描当天全部 `orbit_diff_<date>_<PRN>.csv`，同时计算 T/N（SISAoe）和 OC（SISAoc 径向代理）两个通道的超限历元和窗口，并附带 `SISMAI/health/DIF/SIF/AIF`；
5. 每天追加 `bds_suspected_faults_ledger_<year>.jsonl`，包含处理特征签名和状态；
6. `batch.resume=true` 时只跳过 ledger 中签字一致且状态为 `ok` 的日期；签字变化时自动禁用复用并重建 ledger；
7. 单日失败是否继续由 `batch.continue_on_error` 控制；失败日期保留在 ledger 中，下次自动重试；
8. 区间结束后扫描全部 `orbit_diff` CSV 重建年度数据库，因此数据库不依赖本次运行是否中断；
9. `batch.station_stage=true` 时对当天命中严格故障窗口（4.42 × SISAoe）的每个 PRN 调用模块 3 阶段 A；`suspect_*` 和 `oc_suspect_*` 不触发测站阶段；
10. `batch.screening_factor` 和 `batch.oc_screening_factor` 不参与 ledger 签字：修改倍率后仍可直接重建数据库，无需重算轨道差。

批处理输出：

```text
output/fault_db/
  bds_suspected_faults_<year>.json
  bds_suspected_faults_windows_<year>.csv
  bds_suspected_faults_epochs_<year>.csv
  bds_suspected_faults_suspect_windows_<year>.csv
  bds_suspected_faults_suspect_epochs_<year>.csv
  bds_suspected_faults_oc_suspect_windows_<year>.csv
  bds_suspected_faults_oc_suspect_epochs_<year>.csv
  bds_suspected_faults_daily_<year>.csv
  bds_suspected_faults_prn_daily_<year>.csv
  bds_suspected_faults_ledger_<year>.jsonl
output/runs/<batch_run_id>/batch.log
output/runs/<batch_run_id>/run.json
```

字段定义见 `docs/data_formats.md` §8。`windows/epochs` 使用论文 `4.42 × SISAoe` 判据；`suspect_*` 使用 `batch.screening_factor × SISAoe`（默认 1.0），是复核观察层；`oc_suspect_*` 使用 `|radial_m|` 对 `batch.oc_screening_factor × SISAoc`（默认 4.42），是径向代理观察层。三者都不是已确认故障。

### 7.3 测站 SPP 接口

```cpp
observation::RinexObservationData parse_rinex_observation(
    const std::filesystem::path& path,
    const time::TimeConverter& converter,
    bool has_time_window,
    std::int64_t start_bdt_seconds,
    std::int64_t end_bdt_seconds);

SppSolution solve_spp(const std::vector<SppMeasurement>& measurements,
                      const coordinates::Vec3& initial_receiver_ecef_m,
                      const SppOptions& options);
```

`parse_rinex_observation` 自动处理普通 OBS 或 `.gz`，并检测 CRINEX 3.x 后执行 Hatanaka 差分解码。SPP 使用：

- CNV1/B1C 与 CNV2/B2a 广播星历；
- `C1C/C1P` 和 `C5Q/C5I` 测距码；
- 双频可用时使用 B1C/B2a 无电离层组合；
- 广播卫星钟差、Saastamoinen 对流层近似和地球自转改正；
- 四个未知量：ECEF 三维位置和接收机钟差。

每个故障时刻输出 `include_target` 和 `exclude_target` 两组数学解。当前不计算已知坐标误差门限，也不输出故障确认结论。

## 8. 后续任务

### 8.1 模块 3 后续：测站判定与单星 IURE

已完成 CRX/OBS 读取和两组 SPP。后续工作：

1. 定义已知坐标对比统计量，例如三维误差、ENU 误差、RMS 和稳健门限；
2. 定义排除目标星前后 SPP 差值的统计量和判定门限；
3. 明确“测站能解算”不等于“目标星导致异常”，只有满足上述检验才进入故障确认；
4. 解析 SP3 与 CLK，形成广播/精密位置和钟差时间序列；
5. 计算测站到卫星的 LOS 单位向量和 orbit-only IURE；
6. 评估公共钟偏 `mu(t)`，再决定完整 IURE；
7. 输出逐历元 IURE 和测站汇总 CSV，并区分 `orbit_only` 与完整 IURE。

### 8.2 改进项

- Chebyshev 插值；
- `start_utc/end_utc` 参与模块 2 时间窗口；
- 广播/精密天线相位中心改正；
- 框架差异的正式记录、确认和可选 Helmert；
- 更大样本的数值回归测试；
- 使用真实超限事件验证 SISAoe 故障窗口、窗口内选站和观测下载；
- 观测文件解压、Hatanaka 解码与 RINEX OBS 读取尚未进入本阶段；
- IURE 未实现，不得把当前测站阶段当作完整模块 3 验收；
- 批处理当前逐日串行；如站点限流，可增加日期级并发或站点级速率控制；
- 疑似故障库已有 T/N 和 OC 径向代理两条通道，但都缺少精密钟差/公共钟偏，不能替代完整 IURE 事件确认；
- 3 个源文件损坏日期（2024-10-09/11-06/11-13）需要换源或等待站点修复，重试无效。

## 9. 重启项目检查清单

```powershell
cd D:\c++\re_sis
cmake -S . -B build -G "MinGW Makefiles" -DCMAKE_BUILD_TYPE=Debug
cmake --build build --parallel 8
ctest --test-dir build --output-on-failure
```

运行模块 1：

```yaml
project:
  module: 1
```

运行模块 2：

```yaml
project:
  module: 2
```

运行模块 3 测站阶段：

```yaml
project:
  module: 3
```

运行批处理（同一自然年、最多 400 天）：

```yaml
project:
  module: batch

batch:
  start_date: "2024-01-01"
  end_date: "2024-12-31"
  download: "auto"
  resume: true
  download_clock: false
  station_stage: false
  screening_factor: 1.0
  oc_screening_factor: 4.42

processing:
  sisai_threshold_factor: 4.42
  sisa_oc1_constant_n: 10
```

然后：

```powershell
.\build\sis-eval.exe --config config/config.yaml
```

独立复算已有观测的 SPP：

```powershell
.\build\sis-eval.exe --config config\spp_2024-01-07.yaml
```

该入口从 `data/raw/observations/YYYY/DOY/<station>/` 读取缓存，不受故障窗口数量影响，但仍只计算 SPP，不做故障确认。

模块 2 输出：

```text
output/orbit_diff/orbit_diff_YYYY-MM-DD_<PRN>.csv
output/runs/<run_id>/module2.log
output/runs/<run_id>/run.json
```

模块 3 测站阶段输出：

```text
data/metadata/stations/sites_YYYY-MM-DD.config.js
data/metadata/stations/catalog_YYYY-MM-DD.json
data/raw/observations/YYYY/DOY/<station>/<filename>.crx.gz
output/station_selection/fault_windows_YYYY-MM-DD_<PRN>.csv
output/station_selection/station_selection_YYYY-MM-DD_<PRN>.csv
output/spp/spp_epochs_YYYY-MM-DD_<PRN>.csv
output/spp/spp_satellites_YYYY-MM-DD_<PRN>.csv
data/manifests/stations_YYYY-DOY.json
output/runs/<run_id>/module3_station.log
output/runs/<run_id>/run.json
```

批处理输出：

```text
output/fault_db/bds_suspected_faults_<year>.json
output/fault_db/bds_suspected_faults_windows_<year>.csv
output/fault_db/bds_suspected_faults_epochs_<year>.csv
output/fault_db/bds_suspected_faults_suspect_windows_<year>.csv
output/fault_db/bds_suspected_faults_suspect_epochs_<year>.csv
output/fault_db/bds_suspected_faults_oc_suspect_windows_<year>.csv
output/fault_db/bds_suspected_faults_oc_suspect_epochs_<year>.csv
output/fault_db/bds_suspected_faults_daily_<year>.csv
output/fault_db/bds_suspected_faults_prn_daily_<year>.csv
output/fault_db/bds_suspected_faults_ledger_<year>.jsonl
output/runs/<batch_run_id>/batch.log
output/runs/<batch_run_id>/run.json
```

## 10. 已知注意事项

- 模块 3 已完成阶段 A 和测站 SPP，但坐标对比判定、排除目标星前后差值检验、故障确认和 IURE 尚未实现；
- 疑似故障库的 `fault/suspect` 只使用轨道切向/法向平面误差，`oc_suspect` 只使用径向代理；两者都不含精密钟差和公共钟偏，必须标注为 `orbit_only` / `radial_proxy`；
- `windows/epochs` 是论文 4.42 × SISAoe 判据；`suspect_*` 是 `batch.screening_factor × SISAoe`（默认 1.0）观察层，两者都不是已确认的 SIS 故障；
- `oc_suspect_*` 是 `|radial| > batch.oc_screening_factor × SISAoc`（默认 4.42）的径向代理检查；SISAoc 同时包络径向和钟偏，缺少精密钟差时不能解释为论文 `|R-C|` 检验；
- 2024 年 `SISAIoc1/oc2` 全为 `-1`（RINEX 缺失标记），`SISAoc` 退化为 `SISAocb`（0.43 m 或 0.60 m），`dt=0`；
- `DIF/SIF/AIF` 只是电文自报状态，不参与误差门限判定；2024 年被筛出的观察历元中三者全为 0；
- 2024 年 `BRD400DLR` 在 `2024-10-09`、`2024-11-06`、`2024-11-13` 站点侧文件损坏（gzip 截断并追加 HTML），HTTP 与 FTP 均无法获得完整文件；
- 若故障库 CSV 正在 Excel 中打开，重建会回退写 `*_new.csv`；JSON `files` 会指向实际文件。关闭 Excel 后重跑即可恢复规范文件名；
- SP3 按文件头声明的 GPST 解释，并已修正 `## first_sow != 0` 的星期内日产品解析（此前会把历元整体偏移一天）；
- 当前框架差异未应用 Helmert 时明确写 `identity`；
- 未做卫星天线相位中心改正；
- 无效行不是“计算为零”，而是无法可靠计算；
- 测试夹具包含从真实数据抽取的小样本，以及合成/局部数据，不得把夹具当完整统计结果。

## 11. 交付清单

### 11.1 已交付

- 源码：`include/sis_eval/`、`src/`；
- 构建：`CMakeLists.txt`，含 MinGW 汇编器路径修正和运行 DLL 自动复制；
- 配置：`config/config.yaml`；
- 测试：`tests/`，当前 `39/39` 通过；
- 使用说明：`README.md`；
- 数据源记录：`docs/data_sources.md`；
- 数据格式：`docs/data_formats.md`；
- 算法口径：`docs/method.md`；
- 限制说明：`docs/limitations.md`；
- 当前状态、交接速查和重启说明：`docs/process.md`；
- 目标与验收：`docs/prompt.md`；
- SISA 等级转换依据：`docs/algorithm/BDS-3系统完好性SISA参数等级转换算法优化.pdf`；
- BDS 导航电文依据：`docs/algorithm/GBT+39414.2-2020.pdf`。

### 11.2 当前不纳入验收

- 完整模块 3 IURE；
- CRX/OBS 读取；
- CLK 逐历元插值；
- 公共钟偏估计；
- Chebyshev 插值；
- `start_utc/end_utc` 时间窗口；
- 卫星天线相位中心改正；
- 真实 FTP 端到端验证。

### 11.3 交付复现命令

```powershell
cd D:\c++\re_sis
cmake -S . -B build -G "MinGW Makefiles" -DCMAKE_BUILD_TYPE=Debug
cmake --build build --parallel 8
ctest --test-dir build --output-on-failure
.\build\sis-eval.exe --config config/config.yaml
```

修改 `project.module` 可分别验证模块 1、2、3 和 batch；模块 3 当前只运行阶段 A，batch 当前做 T/N 与 OC 径向代理两通道观察筛选，不做完整 IURE 确认。





