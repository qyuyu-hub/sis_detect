function plot_annual_overview(ctx)
%PLOT_ANNUAL_OVERVIEW Annual processing status and anomaly activity overview.

year_text = num2str(ctx.year);
path = fullfile(ctx.fault_db_dir, ...
    sprintf('bds_suspected_faults_daily_%d.csv', ctx.year));
daily = viz_read_csv(path);

dates = viz_parse_utc(daily.date_utc);
x = datenum(dates);
valid_epochs = viz_numeric_column(daily, 'valid_epochs');
tn_ratio = viz_numeric_column(daily, 'max_error_to_sisaoe_ratio');
oc_ratio = viz_numeric_column(daily, 'max_radial_to_sisaoc_ratio');
suspect_counts = viz_numeric_column(daily, 'suspect_window_count');
oc_counts = viz_numeric_column(daily, 'oc_suspect_window_count');
status = string(daily.status);
failed = ~strcmpi(status, "ok");

fig = figure('Visible', 'off', 'Position', [60 60 1500 980]);
tiledlayout(fig, 3, 1, 'TileSpacing', 'compact', 'Padding', 'compact');

ax1 = nexttile;
plot(ax1, x, valid_epochs, '-', 'Color', ctx.colors.tn, 'LineWidth', 1.4);
hold(ax1, 'on');
if any(failed)
    scatter(ax1, x(failed), valid_epochs(failed), 34, ctx.colors.failed, ...
        'x', 'LineWidth', 1.5);
end
ylabel(ax1, '有效历元数');
title(ax1, '每日轨道差有效历元及处理状态');
viz_month_axis(ax1, dates(1), dates(end));
legend(ax1, {'有效历元', '失败日期'}, 'Location', 'northoutside', ...
    'Orientation', 'horizontal');

ax2 = nexttile;
plot(ax2, x, tn_ratio, '-', 'Color', ctx.colors.tn, 'LineWidth', 1.2);
hold(ax2, 'on');
plot(ax2, x, oc_ratio / 4.42, '-', 'Color', ctx.colors.oc, 'LineWidth', 1.2);
yline(ax2, 1, '--', '门限', 'Color', ctx.colors.threshold, ...
    'LabelHorizontalAlignment', 'left');
ylabel(ax2, '门限归一化比值');
title(ax2, 'T/N 与 OC 通道每日最大误差（1 表示达到对应门限）');
viz_month_axis(ax2, dates(1), dates(end));
legend(ax2, {'T/N: ETN/SISAoe', 'OC: |R|/(4.42 SISAoc)'}, ...
    'Location', 'northoutside', 'Orientation', 'horizontal');

ax3 = nexttile;
bar(ax3, x, [suspect_counts, oc_counts], 1.0, 'stacked');
set(ax3.Children(1), 'FaceColor', ctx.colors.oc, 'FaceAlpha', 0.78);
set(ax3.Children(2), 'FaceColor', ctx.colors.tn, 'FaceAlpha', 0.78);
ylabel(ax3, '窗口数');
xlabel(ax3, 'UTC 日期');
title(ax3, '每日 SISAoe 与 SISAoc 疑似窗口');
viz_month_axis(ax3, dates(1), dates(end));
legend(ax3, {'OC 疑似', 'SISAoe 疑似'}, 'Location', 'northoutside', ...
    'Orientation', 'horizontal');

ok_count = sum(~failed);
fail_count = sum(failed);
sgtitle(fig, sprintf('%s 年 BDS SIS 数据处理与疑似异常活动概览（成功 %d 天，失败 %d 天）', ...
    year_text, ok_count, fail_count), 'FontWeight', 'bold', 'FontSize', 15);

viz_save(fig, ctx, sprintf('fig01_%d_annual_overview', ctx.year));
end
