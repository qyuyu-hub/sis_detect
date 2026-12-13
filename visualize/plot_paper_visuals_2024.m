function plot_paper_visuals_2024()
%PLOT_PAPER_VISUALS_2024 Generate compact report figures for the 2024 results.
%
% The figures reuse the analysis data and plotting conventions in visualize/.
% Output is written to visualize/pic/paper_2024/.

ctx = viz_context();
ctx.year = 2024;
ctx.pic_dir = fullfile(ctx.pic_dir, 'paper_2024');
if ~exist(ctx.pic_dir, 'dir')
    mkdir(ctx.pic_dir);
end

plot_annual_overview_2024(ctx);
plot_suspect_fault_periods(ctx);
plot_spp_scatter(ctx);
plot_spp_event_stats(ctx);
plot_spp_ttest(ctx);
plot_alpha_comparison_2024();
end

function plot_annual_overview_2024(ctx)
path = fullfile(ctx.fault_db_dir, ...
    sprintf('bds_suspected_faults_daily_%d.csv', ctx.year));
daily = viz_read_csv(path);

dates = datetime(string(daily.date_utc), 'InputFormat', 'yyyy-MM-dd');
valid_epochs = viz_numeric_column(daily, 'valid_epochs');
tn_ratio = viz_numeric_column(daily, 'max_error_to_threshold_ratio');
oc_ratio = viz_numeric_column(daily, 'max_radial_to_sisaoc_ratio') / 4.42;
source_anomaly = ~strcmpi(string(daily.status), "ok");

fig = figure('Visible', 'off', 'Position', [55 55 1600 900]);
layout = tiledlayout(fig, 2, 1, 'TileSpacing', 'compact', 'Padding', 'compact');

ax1 = nexttile(layout);
hold(ax1, 'on');
plot(ax1, dates, valid_epochs, '-', ...
    'Color', ctx.colors.valid, 'LineWidth', 1.6);
plot(ax1, dates(source_anomaly), valid_epochs(source_anomaly), 'x', ...
    'Color', ctx.colors.failed, 'MarkerSize', 7, 'LineWidth', 1.4);
hold(ax1, 'off');
ylabel(ax1, '当日有效历元数');
title(ax1, '逐日有效历元与源文件状态');
set_cn_month_axis(ax1, dates(1), dates(end));
ylim(ax1, [0, max(valid_epochs) * 1.08]);
legend(ax1, {'有效历元', '源文件异常日期'}, ...
    'Location', 'northoutside', 'Orientation', 'horizontal');
grid(ax1, 'on');
text(ax1, 0.99, 0.94, ...
    sprintf('有效日期 %d | 源文件异常 %d | 有效历元 %s', ...
    sum(~source_anomaly), sum(source_anomaly), ...
    add_thousands_separator(sum(valid_epochs, 'omitnan'))), ...
    'Units', 'normalized', 'HorizontalAlignment', 'right', ...
    'VerticalAlignment', 'top', 'BackgroundColor', [1 1 1 0.88], ...
    'Margin', 4, 'FontSize', 9);

ax2 = nexttile(layout);
hold(ax2, 'on');
plot(ax2, dates, tn_ratio, '-', ...
    'Color', ctx.colors.tn, 'LineWidth', 1.35);
plot(ax2, dates, oc_ratio, '-', ...
    'Color', ctx.colors.oc, 'LineWidth', 1.35);
yline(ax2, 1, '--', '门限', 'Color', ctx.colors.threshold, ...
    'LineWidth', 1.2, 'LabelHorizontalAlignment', 'left');
hold(ax2, 'off');
ylabel(ax2, '归一化门限比');
xlabel(ax2, 'UTC 日期');
title(ax2, '逐日最大门限比（1 表示达到对应门限）');
set_cn_month_axis(ax2, dates(1), dates(end));
ylim(ax2, [0, max([1.05; tn_ratio; oc_ratio]) * 1.08]);
legend(ax2, {'T/N：ETN / (4.42 SISAoe)', ...
             'OC：|R| / (4.42 SISAoc)'}, ...
    'Location', 'northoutside', 'Orientation', 'horizontal');
grid(ax2, 'on');

sgtitle(fig, '2024 年 BDS SIS 年度处理与异常筛查概览', ...
    'FontWeight', 'bold', 'FontSize', 15);
viz_save(fig, ctx, 'fig00_2024_annual_overview');
end

function set_cn_month_axis(ax, start_date, end_date)
ticks = dateshift(start_date, 'start', 'month'):calmonths(1):end_date;
xticks(ax, ticks);
labels = strings(size(ticks));
for i = 1:numel(ticks)
    labels(i) = sprintf('%d月', month(ticks(i)));
end
xticklabels(ax, labels);
xlim(ax, [start_date, end_date]);
end

function text_value = add_thousands_separator(value)
text_value = sprintf('%d', value);
positions = numel(text_value) - 3:-3:1;
for i = positions
    text_value = [text_value(1:i), ',', text_value(i + 1:end)]; %#ok<AGROW>
end
end
