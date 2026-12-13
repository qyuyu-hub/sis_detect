# BDS SIS 评估 MATLAB 可视化

本目录包含 `output/` 结果的 MATLAB 绘图程序。默认分析年份为 2025，图片保存到 `visualize/pic/`，同时输出 `.fig` 文件。

## 运行环境

- MATLAB R2020a 或更高版本；
- 推荐 Windows 中文字体 `Microsoft YaHei`；
- 不依赖 Statistics and Machine Learning Toolbox；
- 运行前应已生成年度故障库和 2025 年疑似窗口 SPP 结果。

## 运行

在 MATLAB 中切换到本目录：

```matlab
cd('D:\c++\re_sis\visualize')
plot_all
```

某张图失败不会终止其余图片。诊断信息会输出到 MATLAB Command Window。

如需切换到其他年份，修改 `viz_context.m` 中的：

```matlab
ctx.year = 2025;
```

生成结题论文使用的 2024 年主实验图表：

```matlab
cd('D:\c++\re_sis\visualize')
plot_paper_visuals_2024
```

论文图输出到 `pic/paper_2024/`，包括年度处理总览、疑似窗口时间线、
双 SPP 坐标误差散点、事件级统计、t 检验分布，以及
`alpha=0.001/0.05` 双显著性界限和大偏差筛选图。

`tables/spp_significant_epochs_alpha005_2024.csv` 保存同时满足
`alpha=0.05` 显著且双 SPP 三维位置差大于 0.1 m 的历元。

## 当前输出图片

```text
pic/fig01_2025_prn_valid_epochs.png
pic/fig02_2025_prn_orbit_3d_errors.png
pic/fig03_2025_suspect_fault_periods.png
```

每张图同时保存同名 `.fig`。输入路径均相对于项目根目录，不修改 `output/` 中的数据。

## 数据读取原则

- 全年有效历元图读取 `bds_suspected_faults_prn_daily_<year>.csv`，按 UTC 日期绘制各卫星逐日有效历元曲线；
- 全年三维轨道误差图读取指定年份的全部 `output/orbit_diff/orbit_diff_<date>_<prn>.csv`，按 UTC 日期绘制各卫星逐日平均曲线；逐历元汇总缓存在 `visualize/cache/`；
- 故障时段图读取年度 SISAoe/SISAoc `suspect_windows` CSV。
