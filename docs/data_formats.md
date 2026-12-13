# 输入输出格式说明

## 1. 广播星历 RINEX 4 CNAV

本项目只接受 RINEX 4.00 中的 BDS CNAV1/CNV2 导航消息，不再接受 RINEX 3 D1/D2。

当前真实文件：

```text
BRD400DLR_S_20240070000_01D_MN.rnx.gz
```

文件头：

```text
RINEX VERSION / TYPE
NAVIGATION DATA
M
```

CNAV 记录由消息头标识：

```text
> EPH C30 CNV2
> EPH C19 CNV1
```

其中：

- `CNV1`：BDS-3 B1C CNAV-1；
- `CNV2`：BDS-3 B2a CNAV-2。

两者共享 10 行记录骨架，模块 2 使用同一解析器，根据消息头区分格式。

CNV1/CNV2 字段：

```text
PRN、Toc、af0、af1、af2
A_dot、Crs、Delta n0、M0
Cuc、e、Cus、sqrt(A)
ToE、Cic、Omega0、Cis
i0、Crc、omega、OmegaDot
IDOT、Delta n0_dot、SatType、t_op
SISAI_oe、SISAI_ocb、SISAI_oc1、SISAI_oc2
ISC、TGD_B1Cp、TGD_B2ap
SISMAI、Health、Integrity flags、IODC
t_tm、IODE
```

CNV1 与 CNV2 第 8 行扩展字段位置不同：

```text
CNV1: ISC_B1Cd, spare, TGD_B1Cp, TGD_B2ap
CNV2: spare, ISC_B2ad, TGD_B1Cp, TGD_B2ap
```

模块 1 仅接受包含配置所要求 `CNV1` 或 `CNV2` 消息的 RINEX 4 文件。模块 2 按 `PRN + BDT week + ToE` 去重，并只保留配置指定的 CNAV 类型。

## 2. SP3 精密轨道

当前站点返回 SP3-a/b/c/d 之一。2024-01-07 的 WUM 文件为 SP3-d：

```text
#dP2024  1  7  0  0  0.00000000 ...
## 2296 ...
+     <卫星列表>
*     历元
PC01  x y z clock
```

模块 1 校验：

- 首行 `#a`、`#b`、`#c` 或 `#d`；
- 存在 `%c` 卫星系统说明；
- 存在 `PCxx` BDS 卫星记录。

IGS 长文件名中的持续时间字段可能包括 `_01D_`、`_02D_`、`_07D_`：

```text
WUM0MGXRAP_20260140000_01D_05M_ORB.SP3.gz
WUM0MGXNRT_20260142300_02D_05M_ORB.SP3.gz
WUM0MGXFIN_20260110000_07D_05M_ORB.SP3.gz   # 如站点提供周产品
```

- `_01D_`：从文件名起始日 00:00 开始覆盖 1 天；
- `_02D_`：覆盖 2 天，可能从目标日前一天开始；
- `_07D_`：覆盖 7 天，通常从周日起覆盖整周。

模块 1 不再假定文件日期必须等于目标日期，而是根据“起始日 + 持续天数”判断目标日是否被覆盖。

模块 2 已实现以下 SP3 解析和插值：

- SP3 版本；
- 文件头协调框架（如 `IGS20`）；
- 时间系统；
- 历元列表；
- 卫星 PRN 与 ECEF 位置/钟差；
- 采样间隔与覆盖范围。

历元的 GPST 周/周秒由 `*` 行的完整日历标签推导，不依赖 `##` 行的 `first_sow`。因此 `_01D_` 文件即使从周中某天开始（`first_sow=86400` 等），或 `_02D_`/`_07D_` 文件跨日、跨周，也能正确映射到内部 BDT 连续秒。

## 3. RINEX CLK 精密钟差

2024-01-07 的 WUM CLK 为 RINEX 3.00 钟文件，包含：

```text
RINEX VERSION / TYPE
INTERVAL
TIME SYSTEM ID
SYS / DCBS APPLIED
SYS / PCVS APPLIED
AS C01 ...
```

模块 1 只校验文件头、`TIME SYSTEM ID` 和 BDS `AS/AR Cxx` 记录。模块 3 才会解析逐历元钟差并参与完整 IURE。

## 3.1 RINEX OBS 与 Hatanaka CRINEX

模块 3 可读取：

- 普通 RINEX 3/4 OBS；
- Hatanaka CRINEX 3.x；
- 上述文件的 `.gz` 版本。

Hatanaka 解码恢复：

- RINEX 3/4 头；
- `SYS / # / OBS TYPES`；
- 历元、事件标志和卫星列表；
- 初始观测弧及最多 5 阶差分；
- LLI/SSI 标志。

当前 SPP 使用 BDS `C1C/C1P`（B1C）和 `C5Q/C5I`（B2a），双频可用时组成无电离层观测。`C2I/C7I/C6I` 等旧信号不会被错误映射到 CNV1/CNV2。

## 4. 原始数据目录

```text
data/raw/broadcast/YYYY/DOY/<filename>
data/raw/precise/YYYY/DOY/<filename>
data/raw/observations/YYYY/DOY/<station>/<filename>
data/processed/YYYY/DOY/broadcast/<filename without .gz>
data/processed/YYYY/DOY/precise/<filename without .gz>
data/metadata/stations/sites_YYYY-MM-DD.config.js
data/metadata/stations/catalog_YYYY-MM-DD.json
data/manifests/YYYY-DOY.json
data/manifests/stations_YYYY-DOY.json
```

`DOY` 使用三位零填充。目录按配置日期归档，即使精密产品文件名从目标日前一天开始。

## 5. Manifest 字段

`data/manifests/YYYY-DOY.json` 记录：

```text
schema_version
application / application_version
run_id
generated_at_utc
status
date_utc / doy
discovery.broadcast_catalog_url
discovery.precise_catalog_url
discovery.download_url_template
discovery.evidence[]
files[].product_type
files[].filename
files[].status / valid / error
files[].catalog_url
files[].actual_download_url
files[].local_path
files[].extracted_path
files[].bytes / reported_size_bytes
files[].sha256
files[].extracted_bytes
files[].extracted_sha256
files[].extraction_status
files[].extraction_cache_hit
files[].extraction_error
files[].downloaded_at_utc
files[].cache_hit / attempts
files[].time_coverage
files[].content_type / content_disposition
files[].coordinate_frame
```

`extracted_path` 指向 `data/processed/` 下的明文缓存；模块 2/3 默认读取该路径，不直接处理 `.gz`。

`coordinate_frame` 在模块 1 中为 `not_inspected_in_module_1`，模块 2 必须从 SP3 文件头和配置中确认后再做位置差。

## 5.1 模块 3 测站阶段输出

`data/metadata/stations/catalog_YYYY-MM-DD.json` 记录：

```text
schema_version
run_id
date_utc
source_url
retrieved_at_utc
raw_snapshot
raw_sha256
total_stations
bds_capable_stations
```

`data/manifests/stations_YYYY-DOY.json` 记录：

```text
schema_version
run_id
date_utc / prn
stage
status
catalog_station_count
bds_station_count
visible_station_count
observation_available_count
fault_window_count
fault_epoch_count
fault_windows[].window_id / start_bdt_seconds / end_bdt_seconds
fault_windows[].fault_epoch_count / max_orbit_plane_error_m / mean_orbit_plane_error_m
fault_windows[].selected_station_ids[]
stations[].station_id / latitude_deg / longitude_deg / height_m
stations[].visible_duration_sec / min_elevation_deg
files[].station_id / candidate_id / filename / reported_size_bytes
files[].download_url / local_path / status / valid / cache_hit
files[].bytes / sha256 / error
```

观测文件当前只下载原始 Hatanaka `.crx.gz`，尚未在本阶段解压或解码。

## 6. 运行目录

每次运行创建：

```text
output/runs/<run_id>/
  config.yaml
  module1.log
  manifest.json
  run.json
```

`run.json` 记录配置路径、配置 SHA-256、软件版本、输出文件和运行状态。命令行的业务输入不会出现在参数中，全部读取 `config/config.yaml`。

## 7. CSV 约定

- 编码：UTF-8；
- 表头：ASCII；
- 时间：同时输出 UTC 可读时间、BDT 周/周秒；
- 单位写在字段名中，如 `_m`、`_deg`、`_sec`；
- 无效值必须写 `valid=false` 和 `error_note`，不得写伪造零值。

模块 2 实际表头：

```text
epoch_utc,bdt_week,bdt_sow,prn,brdc_x_m,brdc_y_m,brdc_z_m,
prec_x_m,prec_y_m,prec_z_m,dx_m,dy_m,dz_m,
radial_m,along_track_m,cross_track_m,position_error_3d_m,
orbit_plane_error_m,sisa_oe_m,sisai_oe_threshold_m,sisai_oe_exceeded,
sisai_oe,sisai_ocb,sisai_oc1,sisai_oc2,
time_scale,coordinate_frame,valid,error_note,
brdc_frame,prec_frame,frame_alignment,
interpolation_method,interpolation_order,
dt_since_top_s,sisa_oc_m,sisa_m,sisai_oc_terms,
sismai,health,integrity_flags,dif,sif,aif
```

`dt_since_top_s = t - t_op`（负值截断为 0）；`sisa_oc_m` 为 SISAoc 包络；`sisa_m` 为综合 SISA（GEO 不计算，留空）；`sisai_oc_terms` 为 `oc1+oc2` / `oc1` / `oc2` / `ocb_only` / `unavailable`。`integrity_flags` 为原始 3 bit（bit2 DIF、bit1 SIF、bit0 AIF），`dif/sif/aif` 为拆分后的 0/1，`sismai` 为 SISMAI，`health` 为健康字。

`orbit_plane_error_m = sqrt(along_track_m^2 + cross_track_m^2)`，`sisai_oe_threshold_m = 4.42 * sisa_oe_m`。`sisai_oe` 为 -16 或 15 时无法得到有限精度上界，`sisa_oe_m`、`sisai_oe_threshold_m` 和 `sisai_oe_exceeded` 留空，该行不参与故障窗口生成。

`output/station_selection/fault_windows_YYYY-MM-DD_<PRN>.csv` 表头：

```text
window_id,start_utc,end_utc,start_bdt_seconds,end_bdt_seconds,
fault_epoch_count,max_orbit_plane_error_m,mean_orbit_plane_error_m,peak_utc
```

模块 3 测站选择 CSV 实际表头：

```text
fault_window_id,fault_window_start_utc,fault_window_end_utc,
station_id,station_name,latitude_deg,longitude_deg,height_m,
receiver_name,satellite_systems,
visible_start_utc,visible_end_utc,visible_duration_sec,
min_elevation_deg,max_elevation_deg,mean_elevation_deg,
azimuth_span_deg,visible_epochs,
observation_available,observation_filename,download_status,
selected,selection_reason
```

`selection_reason` 明确区分：

- `selected; fault_window=...; geometric_rank=...; observation_file=...`；
- `not selected: no observation file`；
- `not selected: beyond max_station_count`；
- 不满足仰角门限的原因。

该 CSV 按故障窗口保存全部参与该窗口几何评估的 BDS 测站，而不只保存最终选中站，便于复核自动筛选过程。

### 7.1 测站 SPP CSV

`output/spp/spp_epochs_YYYY-MM-DD_<PRN>.csv`：

```text
date_utc,station_id,epoch_utc,bdt_seconds,spp_mode,excluded_prn,valid,iterations,
satellite_count,receiver_x_m,receiver_y_m,receiver_z_m,latitude_deg,longitude_deg,
height_m,receiver_clock_bias_m,residual_rms_m,gdop,pdop,hdop,vdop,
reference_x_m,reference_y_m,reference_z_m,error
```

- `spp_mode=include_target`：使用目标星（若可见）；
- `spp_mode=exclude_target`：从可用卫星中去掉 `satellite.prn` 后重新解算；
- `reference_*`：OBS 头 `APPROX POSITION XYZ`；缺失时回退测站目录坐标；
- 未收敛或卫星不足时 `valid=false`，坐标字段留空并写 `error`；
- 当前不输出坐标误差门限或故障确认结论。

`output/spp/spp_satellites_YYYY-MM-DD_<PRN>.csv`：

```text
date_utc,station_id,epoch_utc,bdt_seconds,spp_mode,excluded_prn,prn,code,
pseudorange_m,satellite_clock_bias_s,elevation_deg,troposphere_m,residual_m,
ionosphere_free
```

该表只包含实际进入 SPP 的卫星。`code=B1C/B2a_IF` 时 `ionosphere_free=true`；单频表使用 `C1C/C1P` 或 `C5Q/C5I`，当前没有电离层改正。

### 7.2 疑似窗口 SPP 对比表

`output/spp/spp_fault_db_suspects_<year>_summary.csv`：

```text
event_layer,event_id,window_index,date_utc,suspect_prn,screening_ratio,station_id,
status,epoch_count,valid_pair_count,mean_include_error_3d_m,mean_exclude_error_3d_m,
mean_error_improvement_m,mean_position_difference_3d_m,
max_position_difference_3d_m,mean_clock_difference_m,
mean_include_residual_rms_m,mean_exclude_residual_rms_m,
data_snooping_status,data_snooping_tested_epochs,data_snooping_rejected_epochs,
data_snooping_rejection_ratio,max_abs_target_t,mean_abs_target_t,
mean_rejected_position_difference_3d_m
```

`status=computed` 表示至少一个历元同时得到包含和排除目标星的 SPP；`error_improvement>0` 表示排除目标星后更接近已知坐标。该表不包含故障确认结果。

`data_snooping_status`：

- `target_rejected`：达到最少历元数和拒绝比例条件；
- `not_rejected`：完成了 t 检验，但拒绝比例不足；
- `insufficient_epochs`：目标星有效测试历元不足；
- `target_not_tested`：目标星没有进入有效 SPP 残差集。

`..._epochs.csv` 保存每个事件、测站和历元的：

- 两组 SPP 有效性与使用卫星数；
- 两组 SPP 的验后残差 RMS；
- 目标星残差、杠杆值、t 统计量、临界值和是否拒绝；
- 三维、水平、垂直坐标误差；
- 两组接收机位置差；
- 两组接收机钟差差；
- 已知坐标和两组解算 ECEF 坐标；
- 两组 SPP 的错误原因。

`..._stations.csv` 保存事件窗口内参与几何评估的测站、可见性统计、观测文件、下载状态和最终选择状态。

## 8. 批处理疑似故障库

判定口径：

```text
orbit_plane_error_m = sqrt(along_track_m^2 + cross_track_m^2)
sisa_oe_m = SISAoe(SISAI_oe)              # 论文表 2 的等级上限
threshold_m = sisai_threshold_factor * sisa_oe_m
exceeded = orbit_plane_error_m > threshold_m
```

`SISAI_oe=-16` 或 `15` 无法得到有限上界，该历元不参与筛选。连续超限历元合并为故障窗口，窗口之间出现任一未超限历元即断开。该 T/N 口径只覆盖轨道切向/法向平面；径向由 §8.8 的 OC 通道单独处理，两者都不含精密钟差和公共钟偏。

### 8.1 `bds_suspected_faults_windows_<year>.csv`

```text
event_id,date_utc,doy,prn,window_index,bdt_week,start_utc,end_utc,start_bdt_seconds,
end_bdt_seconds,duration_sec,fault_epoch_count,max_orbit_plane_error_m,
mean_orbit_plane_error_m,peak_utc,sisai_oe_at_max_ratio,sisa_oe_m_at_max_ratio,
threshold_m_at_max_ratio,max_error_to_threshold_ratio,sismai_at_max_ratio,
health_at_max_ratio,integrity_flags_at_max_ratio,dif_at_max_ratio,sif_at_max_ratio,
aif_at_max_ratio,epochs_with_integrity_flag
```

- `event_id`：全年唯一事件号；
- `window_index`：同一日期、同一 PRN 内的窗口序号；
- `sisai_oe_at_max_ratio`、`threshold_m_at_max_ratio`：门限比最大历元的索引与门限；
- `sismai_at_max_ratio`、`health_at_max_ratio`、`integrity_flags_at_max_ratio`、`dif_at_max_ratio`、`sif_at_max_ratio`、`aif_at_max_ratio`：门限比最大历元的电文状态；
- `epochs_with_integrity_flag`：窗口内 DIF/SIF/AIF 任一为 1 的历元数。
- 若原始 CSV 没有 `sisai_oe` 列，`sisai_oe_at_max_ratio` 留空。

### 8.2 `bds_suspected_faults_epochs_<year>.csv`

```text
event_id,date_utc,doy,prn,window_index,epoch_utc,bdt_week,bdt_sow,bdt_seconds,
orbit_plane_error_m,radial_m,along_track_m,cross_track_m,sisai_oe,sisa_oe_m,threshold_m,
error_to_threshold_ratio,sismai,health,integrity_flags,dif,sif,aif
```

只写超限历元。`batch.write_fault_epochs=false` 时仅保留表头。

### 8.3 `bds_suspected_faults_daily_<year>.csv`

```text
date_utc,doy,status,module1_status,module2_status,broadcast_file,precise_orbit_file,
prn_files,valid_epochs,invalid_epochs,epochs_with_sisaoe,fault_epoch_count,fault_window_count,
prns_with_fault,suspect_epoch_count,suspect_window_count,max_error_to_sisaoe_ratio,
oc_suspect_epoch_count,oc_suspect_window_count,max_radial_abs_m,max_radial_to_sisaoc_ratio,
max_orbit_plane_error_m,max_error_to_threshold_ratio,worst_prn,station_stage,note
```

`broadcast_file` / `precise_orbit_file` 记录当天实际使用的产品文件名：优先取自 `data/manifests/YYYY-DOY.json`，manifest 不可用时回退为 `data/processed/` 目录下的文件名。若该日使用备用分析中心产品，可据此追溯来源。

`suspect_window_count` / `suspect_epoch_count` 来自辅助筛查层（`ETN > batch.screening_factor × SISAoe`），不是 4.42 倍门限下的故障；`max_error_to_sisaoe_ratio = max(ETN / SISAoe)`。

`status`：

- `ok`：本次批处理完成 modules 1/2；
- `scanned`：仅从既有 orbit_diff 重建数据库，没有 ledger 状态；
- `failed`：模块 1/2 或异常失败；
- `no_products`：`batch.download=never` 且明文产品缺失；
- `no_output`：区间内没有该日轨道差输出；
- `missing_output`：ledger 记录为 `ok`，但轨道差 CSV 已不存在。

### 8.4 `bds_suspected_faults_prn_daily_<year>.csv`

```text
date_utc,doy,prn,source_file,total_rows,valid_epochs,invalid_epochs,epochs_with_sisaoe,
max_orbit_plane_error_m,max_orbit_plane_error_utc,sisai_oe_min,sisai_oe_max,sisa_oe_min_m,
sisa_oe_max_m,max_error_to_threshold_ratio,max_error_to_sisaoe_ratio,fault_epoch_count,
fault_window_count,suspect_epoch_count,suspect_window_count,oc_suspect_epoch_count,
oc_suspect_window_count,max_radial_abs_m,max_radial_to_sisaoc_ratio,status,invalid_reasons,note
```

每天每个 PRN 一行，包含未超限日，便于换门限重新筛查。`status` 为 `ok`、`empty`、`no_sisaoe` 或 `parse_failed`；`invalid_reasons` 汇总无效行原因及条数。

### 8.5 `bds_suspected_faults_<year>.json`

```text
schema_version
application / application_version / run_id / generated_at_utc
database / year
date_range.start_utc / end_utc / days
criterion.name / expression / sisai_threshold_factor / sisai_mapping / scope
criterion.clock_included / full_iure / note
screening_criterion.name / expression / screening_factor / role / note
oc_screening_criterion.name / expression / oc_screening_factor / sisaoc_expression
oc_screening_criterion.sisaoc1_constant_n / scope / clock_included
processing_signature
status            # ok | partial
counts.days_ok / days_failed / days_without_output / prn_files / valid_epochs
counts.fault_epochs / fault_windows
counts.suspect_epochs / suspect_windows
counts.oc_suspect_epochs / oc_suspect_windows
files.windows_csv / epochs_csv / suspect_windows_csv / suspect_epochs_csv
files.oc_suspect_windows_csv / oc_suspect_epochs_csv
files.daily_csv / prn_daily_csv
days[]            # 逐日状态、计数、最大误差、worst_prn、suspect/oc 计数
fault_windows[]   # event_id, date, prn, start/end/peak, 误差与门限比
suspect_windows[] # 结构同 fault_windows，但使用 screening_factor
oc_suspect_windows[] # event_id, date, prn, 径向误差、SISAoc、门限比
```

`status=partial` 表示区间内存在失败或无输出日期，数据库仍会写出已获取部分。

### 8.6 `bds_suspected_faults_ledger_<year>.jsonl`

每行一个 JSON 对象，用于断点续跑：

```text
date_utc, doy, status, module1, module2, prn_files, valid_rows, invalid_rows,
epochs_with_sisaoe, fault_windows, fault_epochs, prns_with_fault,
max_error_m, max_ratio, worst_prn, station_stage, note,
signature, finished_at_utc
```

`signature` 包含电文类型、采样间隔、插值阶数、最大插值间隔、门限倍率、广播星历最大龄期、Helmert 开关和 PRN 过滤。签字不一致时批处理自动禁用 resume 并重建 ledger。

### 8.7 辅助筛查表

```text
bds_suspected_faults_suspect_windows_<year>.csv
bds_suspected_faults_suspect_epochs_<year>.csv
```

表头与 `windows` / `epochs` 相同，但事件定义改为：

```text
ETN > batch.screening_factor * SISAoe
```

`event_id` 在 suspect 表内独立编号。与任一 `fault` 窗口重叠的 suspect 窗口不会写入。该表是“误差超过电文声明精度上界”的复核候选，不是论文 4.42 倍判据下的故障事件，也不能当作已确认的 SIS 故障。

### 8.8 OC 观察表

```text
bds_suspected_faults_oc_suspect_windows_<year>.csv
bds_suspected_faults_oc_suspect_epochs_<year>.csv
```

判定：

```text
|radial_m| > batch.oc_screening_factor * SISAoc
```

`oc_suspect_windows` 表头：

```text
event_id,date_utc,doy,prn,window_index,bdt_week,start_utc,end_utc,start_bdt_seconds,
end_bdt_seconds,duration_sec,oc_epoch_count,max_radial_abs_m,mean_radial_abs_m,peak_utc,
sisa_oc_m_at_max_ratio,threshold_m_at_max_ratio,max_radial_to_threshold_ratio,
sismai_at_max_ratio,health_at_max_ratio,integrity_flags_at_max_ratio,dif_at_max_ratio,
sif_at_max_ratio,aif_at_max_ratio,epochs_with_integrity_flag
```

`oc_suspect_epochs` 表头：

```text
event_id,date_utc,doy,prn,window_index,epoch_utc,bdt_week,bdt_sow,bdt_seconds,
radial_abs_m,radial_m,along_track_m,cross_track_m,sisa_oc_m,threshold_m,
radial_to_threshold_ratio,sisai_ocb,sisai_oc1,sisai_oc2,dt_since_top_s,oc_terms,
sismai,health,integrity_flags,dif,sif,aif
```

`SISAoc` 同时包络径向误差和钟偏，而这里只有径向误差，因此该表是代理筛查，不是论文 `|R-C|` 检验，也不是已确认故障。`event_id` 在 OC 表内独立编号。





