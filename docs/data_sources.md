# 武汉大学 IGS 数据中心数据源记录

记录时间：2026-12-10（Asia/Shanghai）。以下内容来自实际 HTTP 请求和下载验证，不是根据记忆推断。

## 1. 站点入口

- 配置入口：`http://www.igs.gnsswhu.cn`
- 根路径返回 200，但正文是 JavaScript 跳转：`window.location.href='/index.php'`。
- 程序会读取入口页并跟随该脚本跳转到 `/index.php`。
- 实测 `https://www.igs.gnsswhu.cn` 的证书已过期（Schannel 返回 `SEC_E_CERT_EXPIRED`）。当前配置使用 HTTP 入口。
- 首页不是普通静态文件目录，而是搜索页面 + AJAX 列表接口。

## 2. 广播星历目录接口

```text
POST /index.php/igs/gbxlList
Content-Type: application/json
```

请求示例：

```json
{
  "data": {
    "type": "gbxl",
    "filename": "",
    "start_time": "2024-01-07",
    "end_time": "2024-01-07"
  },
  "start": 0,
  "limit": 3000
}
```

响应关键字段：

```text
result_code, result_message, total, rows[]
rows[].id, filename, size, path, year, month, day, week
```

实测 `2024-01-07` 返回的 BDS 可用多系统广播星历候选包括：

```text
BRD400DLR_S_20240070000_01D_MN.rnx.gz
```

其中 `BRD400DLR_S_20240070000_01D_MN.rnx.gz` 是 RINEX 4.00，已实际下载并通过 `NAVIGATION DATA`、`> EPH Cxx CNV1/CNV2` 内容检查。项目只接受该文件中的 BDS CNAV1/CNV2；`BRDM00DLR`、`BRDC00IGS` 等不含指定 CNAV 的文件会被拒绝。

## 3. 精密产品目录接口

```text
POST /index.php/igs/jmxlList
Content-Type: application/json
```

请求示例：

```json
{
  "data": {
    "type": "jmxl",
    "filename": "",
    "start_time": "2024-01-07",
    "end_time": "2024-01-07"
  },
  "start": 0,
  "limit": 3000
}
```

该接口返回的是目标日期所在 GPS 周的周产品集合，通常包含数百到三千余条记录，而不是只返回目标日文件。页面脚本也会把日期先取“所在周的周日”。

程序当前采用以下检索逻辑：

1. 计算目标日期所在周（周日到周六）；
2. 以整周范围请求精密目录；
3. 以 1000 条为一页，按 `start` 递增直到取完 `total`，避免只看到前 3000 条；
4. 周查询没有候选时，再以目标单日查询作为兼容回退；
5. 对返回文件名按 `YYYYDDD` 解析起始日期，并读取 `_01D_`、`_02D_`、`_07D_` 等持续时间；
6. 只有满足 `start_date <= target_date < start_date + duration_days` 的文件才进入候选。

实测 `2026-01-14` 所在周查询返回 `precise_orbit=164`、`precise_clock=151`，并成功选中 `WUM0MGXRAP_20260140000_01D_05M_ORB.SP3.gz` 和对应 CLK。

实测 `2024-01-07` 选中的产品：

```text
WUM0MGXFIN_20240070000_01D_05M_ORB.SP3.gz
WUM0MGXFIN_20240070000_01D_30S_CLK.CLK.gz
```

SP3 实际为 SP3-d（`#d`）文件，包含 BDS 卫星。CLK 为 RINEX 3.00 钟产品，头文件声明 `TIME SYSTEM ID = GPS`。

## 4. 文件下载端点

网页脚本中的实际模板：

```text
/index.php/igs/download?year={year}&id={id}
```

配置中保存为：

```text
download.download_url_template: "/index.php/igs/download?year={year}&id={id}"
```

`{year}` 和 `{id}` 来自目录接口的行记录。程序也会在模板为空时从首页脚本中自动发现该端点。

实测响应具有以下特点：

- HTTP 状态 200。
- `Content-Disposition: attachment; filename=...`。
- `Content-Type` 为 `text/html; charset=utf-8`，与实际 gzip 文件不符。
- 目录接口的 `size` 与实际传输大小不完全一致。

因此程序不依赖 MIME 类型或目录大小判断成功，而是校验：

1. HTTP 状态；
2. 实际非空字节数；
3. gzip 魔数和可解压性；
4. RINEX/SP3 内容头；
5. BDS 卫星内容；
6. SHA-256。

## 5. 候选选择规则

- 广播星历：只选择 `BRD400DLR`（RINEX 4 CNAV1/CNV2）。
- 精密轨道：优先 `WUM0MGXFIN`，其次 `WUM0MGXRAP`、WHU/USN/SIO 等产品。
- 精密钟差：使用同一优先级列表。
- 日期必须由文件名中的 `YYYYDDD` 推断，并与目标日期覆盖范围匹配。
- 支持 `_01D_` 日产品、`_02D_` 两日产品、`_07D_` 周产品以及其它两位持续时间标记。
- 多日产品允许从目标日前若干天开始覆盖目标日，例如 `_07D_` 文件从周日起覆盖整周。
- 小于 `download.precise.min_candidate_size_bytes` 的精密产品视为占位或损坏候选。站点中曾观察到约 1 KB 的伪 SP3 记录。
- 首选候选校验失败时，按排序顺序尝试后续候选，最多 `download.max_candidates_per_product` 个。

### 5.1 产品缺日与备用分析中心（2024 实测）

2024 年部分日期 WUM 最终产品缺 BDS 可用文件。实测 `2024-01-09` 至 `2024-01-13` 的 `/igs/jmxlList` 结果中只有 `WUM0MGXFIN_20240070000_01D_*`（DOY 007），没有 DOY 009–013 的 WUM 日产品，也没有覆盖该周的 `_07D_` WUM 轨道产品。

对这些日期，程序会按优先级回退到其它分析中心。实测 `2024-01-09` 各候选是否包含 BDS：

| 候选 | 含 BDS 卫星 |
|---|---|
| `IAC0MGXFIN_..._05M_ORB.SP3.gz` | 是 |
| `COD0MGXFIN_..._05M_ORB.SP3.gz` | 是 |
| `GRG0MGXFIN_..._05M_ORB.SP3.gz` | 是 |
| `JAX0MGXFIN_..._05M_ORB.SP3.gz` | 否 |
| `IGS0OPSFIN_..._15M_ORB.SP3.gz` | 否 |
| `USN0OPSRAP/FIN`、`SIO0OPSRAP/FIN` | 否（该校验由下载器判定） |

因此 `download.precise.orbit_candidate_priority` 在 WUM 之后加入 `IAC0MGXFIN`、`COD0MGXFIN`、`GRG0MGXFIN`。备用产品的坐标框架同样为 IGS20，但仍属于不同分析中心，年度疑似故障库的逐日 `precise_orbit_file` 字段会记录实际使用的文件，便于复核。

2024 全年实际使用结果：363 个成功日期中有 **149 天** 使用了 IAC 产品，其余使用 WUM FIN/RAP。非 WUM 的连续区间为：

```text
2024-01-09..2024-01-13
2024-02-11..2024-02-24
2024-03-10..2024-03-16
2024-06-02..2024-06-29
2024-07-07..2024-07-27
2024-08-11..2024-08-31
2024-09-15..2024-10-12
2024-11-02, 2024-11-11, 2024-11-13, 2024-11-16..2024-11-23
2024-12-08..2024-12-21
```

这些日期的轨道差包含 WUM→IAC 的分析中心差异，不能与 WUM 全时段结果直接做跨日一致性解释；需要严格同源比较时应只筛选 `precise_orbit_file` 以 `WUM` 开头的日期。逐日来源见 `output/fault_db/bds_suspected_faults_daily_2024.csv`。

### 5.2 站点侧损坏的广播文件（2024 实测）

以下日期的 `BRD400DLR_S_2024..._01D_MN.rnx.gz` 在站点侧已损坏：

```text
2024-10-09  BRD400DLR_S_20242830000_01D_MN.rnx.gz -> id 500652
2024-11-06  BRD400DLR_S_20243110000_01D_MN.rnx.gz
2024-11-13  BRD400DLR_S_20243180000_01D_MN.rnx.gz
```

实测特征：

- 目录接口 `size` 与响应头 `Accept-Length` 一致（`2024-10-09` 为 1,413,120 字节）；
- 下载得到的 gzip 流在该长度处截断，后面追加了 HTML 页脚（`...click(); })(); </script>`）；
- 截断到 `Accept-Length` 后 `gzip -t` 仍报 `unexpected end of file`；
- `ftp://igs.gnsswhu.cn/pub/gps/data/daily/2024/brdc/` 直连下载得到相同长度和相同损坏结果。

因此这 3 天不是传输重试问题，而是源文件本身不完整，2024 年度库只能标记为 `failed`。同一周的其它日期正常。

## 5.1 测站目录与观测文件接口

### 测站目录脚本

```text
GET /template/default/js/sites.config.js
```

实测返回 JavaScript 数组，每个测站记录的格式为：

```javascript
{stationname:"WUH200CHN",latitude:"30.532",longitude:"114.357",
 height:"25.541",receivername:"JAVAD TRE_3",
 receiversatellitesystem:"GPS+GLO+GAL+BDS+QZSS+IRNSS+SBAS",
 antennaname:"JAVRINGANT_G5T"}
```

程序解析 `stationname / latitude / longitude / height / receivername / receiversatellitesystem / antennaname`，并用卫星系统字符串中是否包含 `BDS` 判定 BDS 能力。`2024-01-07` 实测目录共 514 个测站，其中 326 个声明支持 BDS。

原始目录按日期保存为：

```text
data/metadata/stations/sites_YYYY-MM-DD.config.js
data/metadata/stations/catalog_YYYY-MM-DD.json
```

元数据文件记录来源 URL、获取时间、原始快照路径、SHA-256、总站数和 BDS 站数。

### 观测文件目录

```text
POST /index.php/igs/obsList
Content-Type: application/json
```

单站请求示例：

```json
{
  "data": {
    "type": "obs",
    "site": ["WUH200CHN"],
    "gs": "d",
    "filename": "",
    "start_time": "2024-01-07",
    "end_time": "2024-01-07"
  },
  "start": 0,
  "limit": 1000
}
```

响应关键字段：

```text
result_code, result_message, total, rows[]
rows[].id, filename, size, year, path
```

`gs=d` 请求 Hatanaka 压缩观测 `.crx.gz`，`gs=o` 请求未压缩 OBS。实测 `2024-01-07` 对 `WUH200CHN`，`d` 返回文件，`o` 返回空。

本地真实 `.crx.gz` 已验证 CRINEX 3.04/3.05 Hatanaka 解码。`2024-01-07` 的 ABPO、NIUM、OUS、AC23、HAL1 文件均包含 12 颗可映射到 B1C/B2a 的 BDS 卫星；ABPO 整日有效观测段（2830 个观测历元）的两组 SPP 均收敛。ABMF 的同日文件只有 `C2I/C7I/C6I` 北斗旧信号，因此不会用 CNV1/CNV2 广播钟差错误计算 SPP。

测站验证不再使用全天几何精度。程序先从模块 2 的逐历元轨道差中计算切向/法向轨道平面误差，并用当前广播星历 `SISAI_oe` 按论文表 2 解码出的 `SISAoe` 构成动态门限：

```text
orbit_plane_error_m = sqrt(T^2 + N^2)
sisai_oe_threshold_m = 4.42 * SISAoe(SISAI_oe)
```

只有 `orbit_plane_error_m > sisai_oe_threshold_m` 的连续历元才形成故障窗口。随后：

1. 只在故障窗口及相邻半个 SP3 采样间隔内计算测站可见性；
2. 对故障窗口内可见 BDS 站按每批 100 个站查询 `obsList`；
3. 每个批次使用 `start` 和 `limit=1000` 分页读取；
4. 对同一站保留目录接口中 `id` 最大的候选；
5. 以“故障窗口内可见 + 当天存在观测文件”作为最终选站条件；
6. 在每个故障窗口中，按窗口内几何排名取 `min_station_count..max_station_count` 个站。

如果当天没有超限历元，程序记录 `fault_windows=0`，直接跳过测站目录查询和观测下载。

`2024-01-07 / C30` 实测 `SISAI_oe=0`，对应 `SISAoe=2.40 m`，门限为 `10.608 m`；轨道平面误差最大值为 `0.319898 m`，未触发故障窗口。

## 6. 协议与缓存

- HTTP/HTTPS：WinHTTP，手动跟随重定向，支持超时与重试。
- FTP：WinINet 匿名被动模式，仅在站点真实链接为 FTP 时使用。当前实测入口未触发 FTP。
- 本地 `file:`：用于无公网集成测试。
- 原始压缩文件缓存位置：
  - `data/raw/broadcast/YYYY/DOY/`
  - `data/raw/precise/YYYY/DOY/`
  - `data/raw/observations/YYYY/DOY/<station>/`
- 明文解压缓存位置：
  - `data/processed/YYYY/DOY/broadcast/`
  - `data/processed/YYYY/DOY/precise/`
- 已存在原始文件只有在重新通过内容校验后才会以 `cache_hit` 复用。
- 已存在的观测文件会检查是否为普通文件、是否非空；`.gz` 文件还必须具有 gzip 魔数，否则标记为无效缓存而不复用。
- `.gz` 文件通过 zlib 流式解压到 `.part`，校验明文后再原子重命名。
- 已存在且校验通过的明文文件以 `extraction_cache_hit=true` 复用，不重复解压。
- manifest 同时记录压缩文件和解压文件的路径、大小与 SHA-256。

## 7. 可重复检查命令

```powershell
curl.exe -L -A "BDS-SIS-Eval/0.1" http://www.igs.gnsswhu.cn/index.php

$body='{"data":{"type":"gbxl","filename":"","start_time":"2024-01-07","end_time":"2024-01-07"},"start":0,"limit":50}'
curl.exe -L -A "BDS-SIS-Eval/0.1" -H "Content-Type: application/json" --data-raw $body http://www.igs.gnsswhu.cn/index.php/igs/gbxlList

$body='{"data":{"type":"jmxl","filename":"","start_time":"2024-01-07","end_time":"2024-01-07"},"start":0,"limit":3000}'
curl.exe -L -A "BDS-SIS-Eval/0.1" -H "Content-Type: application/json" --data-raw $body http://www.igs.gnsswhu.cn/index.php/igs/jmxlList

$body='{"data":{"type":"obs","site":["WUH200CHN"],"gs":"d","filename":"","start_time":"2024-01-07","end_time":"2024-01-07"},"start":0,"limit":1000}'
curl.exe -L -A "BDS-SIS-Eval/0.1" -H "Content-Type: application/json" --data-raw $body http://www.igs.gnsswhu.cn/index.php/igs/obsList
```




