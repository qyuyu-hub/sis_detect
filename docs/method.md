# 计算口径与方法

本文档记录模块 1、2 已实现的统一计算口径，以及模块 3 必须延续的约定。

## 1. 时间系统

内部统一使用 BDT 连续秒。基础类为 `sis_eval::time::TimeConverter`。

配置项：

```yaml
time:
  internal_scale: "BDT"
  precise_product_scale: "auto"
  bdt_gpst_offset_sec: 14.0
  tai_minus_gps_seconds: 19.0
  leap_seconds_table:
    "2006-01-01": 33
    "2009-01-01": 34
    "2012-07-01": 35
    "2015-07-01": 36
    "2017-01-01": 37
  bdt_epoch_tai_minus_utc_seconds: 33.0
```

关系：

```text
GPST - UTC = (TAI - UTC) - (TAI - GPST) = leap_seconds - 19
BDT  - UTC = (TAI - UTC) - 33
BDT  - GPST = -14 s   （数值上 BDT 比 GPST 小 14 s）
```

BDT 周起点为 BDT 周日 00:00:00；GPST 周起点为 GPST 周日 00:00:00。CSV 必须同时输出 UTC 可读时间和 BDT 周/周秒。

实测 `2024-01-07 00:00:00 UTC`：

```text
BDT week/sow = 940 / 4.0
GPST week/sow = 2296 / 18.0
```

SP3 文件头声明的时间尺度必须与 `precise_product_scale: auto` 的识别结果一致；不能只根据文件名假定。

## 2. 坐标系统

- 内部卫星位置：ECEF，单位 m。
- 地球常数：WGS-84。
- 广播星历和 SP3 的坐标框架必须从产品头或配置确认。
- 若框架不一致，模块 2 按配置执行七参数 Helmert：
  - 平移：m；
  - 旋转：arcsec；
  - 尺度：ppm。
- 若确认一致，manifest 和日志必须明确写 `identity`。
- 未确认框架时不得直接相减。

已实现基础函数：

```cpp
coordinates::geodetic_to_ecef(...)
coordinates::ecef_to_geodetic(...)
coordinates::ecef_delta_to_enu(...)
coordinates::azimuth_elevation(...)
coordinates::los_unit_vector(...)
coordinates::radial_along_cross(...)
```

## 3. CNAV1/CNV2 广播星历卫星位置

模块 2 只接受 RINEX 4 中的 BDS CNAV1/CNV2，不再解析 RINEX 3 D1/D2。

输入参数：

```text
PRN, Toc, af0, af1, af2
A_dot, Crs, Delta n0, M0
Cuc, e, Cus, sqrt(A)
ToE, Cic, Omega0, Cis
i0, Crc, omega, OmegaDot
IDOT, Delta n0_dot, SatType, t_op
SISAI_oe, SISAI_ocb, SISAI_oc1, SISAI_oc2
ISC_B1Cd / ISC_B2ad, TGD_B1Cp, TGD_B2ap
SISMAI, Health, Integrity flags, IODC
t_tm, IODE
```

CNV1 与 CNV2 共享 10 行记录结构，使用同一解析器和轨道算法，仅第 8 行 ISC 字段位置不同。

广播轨道公式：

```text
A0 = sqrt(A)^2
Ak = A0 + A_dot * tk

n0 = sqrt(mu / A0^3)
nA = n0 + Delta n0 + 0.5 * Delta n0_dot * tk

Mk = M0 + nA * tk
Mk = Ek - e sin(Ek)

νk = atan2(sqrt(1-e²) sin(Ek), cos(Ek)-e)
φk = νk + omega

δuk = Cus sin(2φk) + Cuc cos(2φk)
δrk = Crs sin(2φk) + Crc cos(2φk)
δik = Cis sin(2φk) + Cic cos(2φk)

uk = φk + δuk
rk = Ak(1-e cos Ek) + δrk
ik = i0 + IDOT tk + δik

xk = rk cos(uk)
yk = rk sin(uk)

Ωk = Ω0 + (OmegaDot - Ωe)tk - Ωe ToE

Xk = xk cosΩk - yk cos(ik) sinΩk
Yk = xk sinΩk + yk cos(ik) cosΩk
Zk = yk sin(ik)
```

必须检查：

- CNAV 消息类型与配置一致；
- SatType 为 GEO、IGSO 或 MEO；
- 星历有效期和周翻转；
- 参数有限且范围合理；
- 卫星健康状态；
- 同 PRN、同 BDT 周、同 ToE 的重复记录。

输出广播卫星 ECEF 位置与速度，单位 m 和 m/s。速度通过 ±0.5 s 中心差分计算。

## 4. SP3 插值

模块 2 已实现 Lagrange 插值；配置中的 Chebyshev 尚未实现：

- 默认节点窗口由 SP3 采样率决定；
- 仅允许覆盖范围内的内插；
- 不允许边界外推；
- 相邻节点间隔超过 `processing.max_interpolation_gap_sec` 时标记不可计算；
- 默认 `interpolation_order=8`，实际节点数不足时使用可用节点；
- 插值同时计算位置和速度，速度由 Lagrange 多项式导数得到；
- CSV 记录插值方法和阶数。

无效时刻输出 `valid=false` 和原因，坐标字段留空。

## 5. 位置差与 RAC 分解

统一符号：

```text
delta_position = broadcast_position - precise_position
dx = x_brdc - x_prec
dy = y_brdc - y_prec
dz = z_brdc - z_prec
```

三维误差：

```text
position_error_3d_m = sqrt(dx^2 + dy^2 + dz^2)
```

径向、沿轨、跨轨：

```text
r_hat = r_prec / ||r_prec||
c_hat = (r_prec x v_prec) / ||r_prec x v_prec||
a_hat = c_hat x r_hat
radial_m      = delta_position · r_hat
along_track_m = delta_position · a_hat
cross_track_m = delta_position · c_hat
```

## 6. 轨道异常筛选

依据《BDS-3系统完好性SISA参数等级转换算法优化》（姜娜娜等，2026），`SISAI_oe` 描述的是轨道切向 T 与法向 N 构成的轨道平面误差，不包含径向 R 和钟差。

模块 2 在 RAC 分解后计算逐历元轨道平面误差：

```text
orbit_plane_error_m = sqrt(along_track_m^2 + cross_track_m^2)
```

导航电文中的 `SISAI_oe` 按论文表 2 解码为轨道平面精度上界 `SISAoe`。`SISAoe` 取所在等级区间的上限：

```text
SISAI_oe : SISAoe/m
-15      : 0.01
-14      : 0.02
-13      : 0.03
-12      : 0.04
-11      : 0.06
-10      : 0.08
-9       : 0.11
-8       : 0.15
-7       : 0.21
-6       : 0.30
-5       : 0.43
-4       : 0.60
-3       : 0.85
-2       : 1.20
-1       : 1.70
0        : 2.40
1        : 3.40
2        : 4.85
3        : 6.85
4        : 9.65
5        : 13.65
6        : 24.00
7        : 48.00
8        : 96.00
9        : 192.00
10       : 384.00
11       : 768.00
12       : 1536.00
13       : 3072.00
14       : 6144.00
15       : >6144, no finite upper bound
-16      : no prediction
```

异常门限不是固定米值，而是：

```text
sisai_oe_threshold_m(t) = 4.42 * SISAoe(SISAI_oe(t))
```

当：

```text
orbit_plane_error_m(t) > sisai_oe_threshold_m(t)
```

时标记该历元为异常。连续的异常历元合并为故障窗口；窗口之间存在非异常历元时立即断开。

模块 3 的测站几何筛选只读取故障窗口及其相邻半个 SP3 采样间隔，不再使用全天可见时长。若当天没有异常历元，则不进入测站验证，也不下载观测文件。

该步骤是轨道异常筛选，不是完整 IURE；后续测站验证也只能限定在这些故障窗口内。

### 6.1 SISAoc 相关转换

同一论文给出 `SISAI_ocb` 与 `SISAI_oe` 共用的等级表，以及：

```text
SISAocb = upper_bound(SISAI_ocb)             # 论文表 2 的等级上限
SISAoc1 = 2^-(SISAIoc1 + N)                  # N 可配置，默认 10（论文 BDS-3 推荐）
SISAoc2 = 2^-(SISAIoc2 + 28)
```

`SISAIoc1/SISAIoc2` 的有效范围为 `0..7`，`N` 允许 `1..14`：`N=10` 为论文推荐的 BDS-3 优化算法，`N=14` 对应当前 GPS ICD 算法。RINEX 4 中缺失的 `SISAIoc1/SISAIoc2` 写作 `-1`，本实现将其视为“不可用”，按 0 贡献处理，并在 CSV 的 `sisai_oc_terms` 中记录 `ocb_only`。

综合 SISAoc 为：

```text
dt = t - top        # top = CNAV 传播参考时刻 t_op（RINEX 'top'，卫星周内秒）

SISAoc = SISAocb + SISAoc1*dt,                              dt <= 93600
SISAoc = SISAocb + SISAoc1*dt + 0.5*SISAoc2*(dt-93600)^2,  dt > 93600
```

`dt` 按最近周对齐（±302400 s），负值截断为 0。当前 `sample_interval_sec=0` 时逐广播 TOE 采样，`t_op` 通常等于 ToE，因此 `dt=0`，SISAoc 退化为 `SISAocb`；规则采样时 `dt` 随时间增长，二次项在超过 26 h 后生效。

综合 SISA 为：

```text
SISA = sqrt((SISAoe*sin(13.2°))^2 + SISAoc^2)  # MEO
SISA = sqrt((SISAoe*sin(8.5°))^2  + SISAoc^2)  # IGSO
```

**OC 故障检测口径**：论文的 `P_oc` 检验量是 `|R - C|`（径向误差减钟偏）对 `k × SISAoc`，`k=4.42` 对应 99.999%。当前项目没有精密钟差，只能使用 `|radial_m|` 作为代理：

```text
oc_suspect : |radial_m| > batch.oc_screening_factor * SISAoc   # 默认 4.42
```

`SISAoc` 同时包络径向和钟偏，因此径向-only 检查既可能因钟偏抵消径向而误报，也可能因钟偏主导而漏报；它只能作为复核观察层，不能当作论文的 `P_oc` 或已确认 SIS 故障。模块 2 CSV 同时输出 `dt_since_top_s`、`sisa_oc_m`、`sisa_m`（综合 SISA，GEO 不计算）和 `sisai_oc_terms`。

B1C 完整性标志位来自 CNAV 的 3 bit `IntegrityFlags`：

```text
dif = (IntegrityFlags >> 2) & 1    # Data Integrity Flag
sif = (IntegrityFlags >> 1) & 1    # Signal Integrity Flag
aif =  IntegrityFlags       & 1    # Alert Integrity Flag
```

模块 2 同时输出 `sismai`（SISMAI）和 `health`。事件表在最大误差/门限比历元记录 `sismai_at_max_ratio`、`health_at_max_ratio`、`integrity_flags_at_max_ratio`、`dif_at_max_ratio`、`sif_at_max_ratio`、`aif_at_max_ratio`，并统计窗口内 `epochs_with_integrity_flag`；逐历元表直接记录该历元的 `sismai/health/integrity_flags/dif/sif/aif`。这些标志位只作电文状态记录，当前不参与误差门限判定。

参考：姜娜娜, 张守建, 曹月玲, 等. BDS-3系统完好性SISA参数等级转换算法优化[J]. 武汉大学学报（信息科学版）, 2026, 51(6): 1118-1129. DOI: 10.13203/j.whugis20240331。

### 6.2 批处理与年度疑似故障库口径

批处理不引入新的物理判据，而是把模块 2 的逐历元标记和模块 3 阶段 A 的窗口聚合扩展到日期区间：

```text
对每个日期 d、每个 PRN j：
  ETN(d, j, t) = sqrt(along_track_m^2 + cross_track_m^2)
  exceeded(d, j, t) = ETN > sisai_threshold_factor * SISAoe(SISAI_oe)
```

- `sisai_threshold_factor`、`SISAoe` 映射和窗口合并规则与模块 3 完全一致；
- `SISAI_oe=-16/15` 的历元不参与筛选；
- 窗口之间出现任一未超限历元即断开，窗口内相邻历元的最大间隔按当天采样间隔中位数的 1.5 倍控制；
- 年度数据库中的 T/N“疑似故障”只表示轨道切向/法向平面误差超过电文声明的 SISAoe 包络，**不是**完整 SURE/IURE；OC 事件由 §6.1 的径向代理口径单独记录；所有事件都不含精密钟差和公共钟偏；
- `windows` 表记录事件级信息，`epochs` 表记录窗口内逐历元明细，`prn_daily` 表保留未超限日的统计，便于更换门限重新筛查；
- 数据库每次由区间内全部 `orbit_diff` CSV 重新扫描生成，不依赖上一次运行是否完整结束。

双层事件口径：

```text
fault   : ETN > processing.sisai_threshold_factor * SISAoe   # 论文判据，默认 4.42
suspect : ETN > batch.screening_factor * SISAoe              # 辅助观察名单，默认 1.0
```

- `fault` 写入 `windows` / `epochs`；
- `suspect` 写入 `suspect_windows` / `suspect_epochs`，与任何 `fault` 窗口重叠的 suspect 窗口会被剔除，避免重复；
- `suspect` 不是故障判据，只是“误差超过电文自行声明的精度上界”的复核候选；
- 两者都不等于完整 IURE。

OC 观察通道：

```text
oc_suspect : |radial_m| > batch.oc_screening_factor * SISAoc   # 默认 4.42
```

- 写入 `oc_suspect_windows` / `oc_suspect_epochs`；
- 与 T/N 通道独立，不互相剔除；
- 因为缺少精密钟差，径向-only 检查只是 `SISAoc`（径向+钟偏）的代理，不能解释为论文的 `P_oc` 检验；
- `SISAoc` 用模块 2 写入的逐历元值，`dt = t - t_op`；RINEX 的 `SISAIoc1/oc2=-1` 视为不可用，按 0 贡献。

可追溯性：

- ledger 中每行记录处理特征签名：电文类型、采样间隔、插值阶数、最大插值间隔、门限倍率、SISAoc1 常数 N、广播星历最大龄期、Helmert 开关和 PRN 过滤；
- 签名变化时不得复用旧状态，必须重算；
- JSON 清单记录 `criterion`、`processing_signature`、`run_id` 和软件版本。

## 7. 测站 SPP

模块 3 阶段 B 当前实现到测站 SPP。SPP 只使用广播星历和测站伪距，不依赖精密轨道、精密钟差或 IURE。

### 7.1 观测选择

- B1C：`C1C` / `C1P`，对应 CNV1 广播星历和 `TGD_B1Cp`；
- B2a：`C5Q` / `C5I`，对应 CNV2 广播星历和 `TGD_B2ap`；
- 同一卫星同时具备 B1C、B2a 时，默认使用无电离层组合：

```text
alpha = f_B1C^2 / (f_B1C^2 - f_B2a^2)
P_IF  = alpha * P_B1C - (alpha - 1) * P_B2a
dt_IF = alpha * dt_B1C - (alpha - 1) * dt_B2a
```

- 只有单频时使用配置优先级中的第一个可用测距码，不进行电离层模型改正；
- 当前广播输入没有恢复 RINEX 3 D1/D2 或 CNV3，因此 `C2I/C7I/C6I` 等旧信号不参与 SPP。

### 7.2 观测量模型

```text
rho = ||Rz(theta)·r_sat(t_tx) - r_recv||
P = rho + c*dt_recv - c*dt_sat + T_trop + epsilon
```

- `t_tx = t_rx - P/c - dt_sat`，每轮迭代使用新的接收机位置；
- `r_sat(t_tx)` 必须在信号发射时刻重新计算；
- `theta = omega_e * ||r_sat(t_tx) - r_recv|| / c`；
- `Rz(theta)` 将发射时刻卫星 ECEF 坐标旋转到接收时刻地固框架；
- 卫星钟差由 CNAV `af0/af1/af2`、相对论项和对应频点 TGD 组成；
- `T_trop` 使用 Saastamoinen 近似和对流层映射函数；
- 单频电离层延迟未改正，结果中明确记录 `ionosphere_free=false`。

### 7.3 最小二乘

未知量为 `[x_recv, y_recv, z_recv, c*dt_recv]`。每颗卫星的线性化观测行：

```text
H = [-e_x, -e_y, -e_z, 1]
```

其中 `e` 是接收机指向卫星的单位 LOS。每轮解：

```text
dx = (H^T H)^-1 H^T (P - predicted)
```

三维位置增量小于 `station.spp.convergence_threshold_m` 时收敛。默认至少使用 5 颗卫星并检查法方程是否奇异。

### 7.4 输出边界

对每个故障时刻分别计算：

```text
include_target : 使用全部可用 BDS 测距观测
exclude_target : 去掉 satellite.prn 后重新求解
```

当前只输出两组 ECEF/经纬高、接收机钟差、残差、DOP、逐卫星残差和已知坐标参考值。**已知坐标误差门限、两组差值门限、故障确认和“通过/未通过”判定仍未定义，不能根据 SPP 成功本身确认故障。**

### 7.5 疑似窗口事件化验证

当 `station.spp.source=fault_db` 时，读取：

```text
bds_suspected_faults_suspect_windows_<year>.csv
bds_suspected_faults_oc_suspect_windows_<year>.csv
```

每个窗口记录保留 `event_layer / event_id / date / prn / window_index / start / end`。处理规则：

1. 用广播星历在窗口内生成目标星位置，间隔由 `visibility_interval_sec` 控制；
2. 按目标星可见性排名选择 BDS 测站，并确认当天存在观测文件；
3. 下载并解码 CRINEX/OBS；
4. 将疑似峰值时间向两侧扩展 `event_padding_sec`，匹配最近的测站采样；
5. 在匹配历元分别求解 `include_target`、`exclude_target` SPP；
6. 与 OBS 头 `APPROX POSITION XYZ` 比较。

定义：

```text
include_error_3d = ||x_include - x_known||
exclude_error_3d = ||x_exclude - x_known||
error_improvement = include_error_3d - exclude_error_3d
position_difference = ||x_include - x_exclude||
clock_difference = cdt_include - cdt_exclude
```

`error_improvement > 0` 表示排除目标星后更接近已知坐标。当前只统计该值，**没有定义确认门限**，因此不能将正改善自动解释为 SIS 故障。

### 7.6 目标星数据探测 t 检验

对包含目标星的 SPP，取目标星伪距验后残差 `v_i`：

```text
sigma0 = sqrt(V^T V / (n-u))
h_i = H_i (H^T H)^-1 H_i^T
t_i = v_i / (sigma0 * sqrt(1-h_i))
```

其中：

- `n`：参与 SPP 的卫星数；
- `u=4`：接收机 ECEF 三维坐标和钟差；
- `h_i`：目标星观测的杠杆值；
- `t_i`：data snooping 标准化残差。

采用双侧检验：

```text
|t_i| > t_(n-u, 1-alpha/2)  -> 拒绝该历元目标星残差
```

默认 `alpha=0.001`。事件级汇总要求至少 `min_epochs=3` 个有效测试历元，并且拒绝比例不低于 `0.5`，才标记 `target_rejected`。这些参数均可在 `station.spp` 中配置。

事件级输出包括测试历元数、拒绝历元数、拒绝比例、最大/平均 `|t|`，以及被拒绝历元的平均 SPP 位置差。t 检验拒绝只表示目标星伪距残差在该显著性水平下不服从同一噪声分布，不等于已确认 SIS 故障。

## 8. LOS 与单星 IURE

测站到卫星的单位 LOS：

```text
e_j(t,r) = (r_j(t) - x_r) / ||r_j(t) - x_r||
```

仅轨道 IURE：

```text
IURE_orbit_only(t,r) = e_j(t,r)^T [r_j_broadcast(t) - r_j_precise(t)]
```

完整 IURE：

```text
IURE_full(t,r) =
    e_j(t,r)^T [r_j_broadcast(t) - r_j_precise(t)]
    - c [dt_j_broadcast(t) - dt_j_precise(t) - mu(t)]
```

其中：

- `mu(t)` 必须使用当天全部有效卫星稳健估计，不能只用目标卫星；
- 没有 CLK 或无法可靠估计公共钟偏时，只能输出 `iure_mode=orbit_only`；
- 不得把轨道投影命名为完整 IURE；
- 单位统一为 m。

## 9. 公共钟偏稳健估计

模块 3 待实现。建议流程：

1. 计算所有有效卫星的广播/精密钟差差值与几何投影；
2. 用中位数或迭代加权均值形成初值；
3. 按残差尺度迭代降权；
4. 剔除异常卫星；
5. 记录参与卫星数、迭代次数、剔除卫星和卫星数不足状态；
6. 有效卫星数不足时标记完整 IURE 不可用。

具体算法必须在实现时写入本文档并在测试中固定数值。

## 10. 可追溯性

日志、manifest、CSV 至少记录：

- 时间尺度；
- BDT 周/周秒；
- UTC 时间；
- ECEF 坐标框架；
- 插值方法；
- 广播星历选择规则；
- 有效/无效原因；
- 软件版本和 run ID。


