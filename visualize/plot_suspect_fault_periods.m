function plot_suspect_fault_periods(ctx)
%PLOT_SUSPECT_FAULT_PERIODS Annual and expanded suspect fault intervals.

tn_path = fullfile(ctx.fault_db_dir, ...
    sprintf('bds_suspected_faults_suspect_windows_%d.csv', ctx.year));
oc_path = fullfile(ctx.fault_db_dir, ...
    sprintf('bds_suspected_faults_oc_suspect_windows_%d.csv', ctx.year));

tn = viz_read_csv(tn_path);
oc = viz_read_csv(oc_path);

[prn, layer, start_time, end_time, peak_time, ratio] = ...
    collect_events(tn, oc);
prn_numbers = viz_prn_number(prn);
duration_minutes = minutes(end_time - start_time);

fig = figure('Visible', 'off', 'Position', [45 45 1600 980]);
layout = tiledlayout(fig, 2, 1, 'TileSpacing', 'compact', 'Padding', 'compact');

ax1 = nexttile(layout);
hold(ax1, 'on');
tn_mask = layer == "SISAoe";
oc_mask = layer == "SISAoc";
scatter(ax1, datenum(peak_time(tn_mask)), prn_numbers(tn_mask), ...
    marker_sizes(duration_minutes(tn_mask)), ctx.colors.tn, 'o', 'filled', ...
    'MarkerEdgeColor', 0.25 * ctx.colors.tn, 'MarkerFaceAlpha', 0.78);
scatter(ax1, datenum(peak_time(oc_mask)), prn_numbers(oc_mask), ...
    marker_sizes(duration_minutes(oc_mask)), ctx.colors.oc, '^', 'filled', ...
    'MarkerEdgeColor', 0.25 * ctx.colors.oc, 'MarkerFaceAlpha', 0.72);
hold(ax1, 'off');

all_prn = unique(prn_numbers);
yticks(ax1, all_prn);
yticklabels(ax1, "C" + string(all_prn));
ylabel(ax1, '疑似故障卫星');
title(ax1, '全年疑似故障时段分布（点大小表示持续时间）');
viz_month_axis(ax1, datetime(ctx.year, 1, 1), datetime(ctx.year, 12, 31));
legend(ax1, {sprintf('SISAoe 疑似（%d）', sum(tn_mask)), ...
             sprintf('SISAoc 疑似（%d）', sum(oc_mask))}, ...
       'Location', 'northoutside', 'Orientation', 'horizontal');
grid(ax1, 'on');

ax2 = nexttile(layout);
[~, order] = sort(duration_minutes, 'descend');
count = min(8, numel(order));
order = order(1:count);
order = flipud(order);
hold(ax2, 'on');
for row = 1:count
    idx = order(row);
    day_start = dateshift(start_time(idx), 'start', 'day');
    x_start = hours(start_time(idx) - day_start);
    x_end = hours(end_time(idx) - day_start);
    if layer(idx) == "SISAoe"
        color = ctx.colors.tn;
    else
        color = ctx.colors.oc;
    end
    plot(ax2, [x_start, x_end], [row, row], '-', ...
        'Color', color, 'LineWidth', 9);
    plot(ax2, [x_start, x_end], [row, row], 'o', ...
        'Color', 0.4 * color, 'MarkerFaceColor', 'w', 'MarkerSize', 4);
end
hold(ax2, 'off');

event_labels = strings(count, 1);
for i = 1:count
    idx = order(i);
    event_labels(i) = sprintf('%s | %s | %s | %.0f min', ...
        layer(idx), viz_date_key(start_time(idx)), prn(idx), ...
        duration_minutes(idx));
end

ylim(ax2, [0.4, count + 0.6]);
yticks(ax2, 1:count);
yticklabels(ax2, event_labels);
x_upper = max(24, ceil(max(hours(end_time(order) - ...
    dateshift(start_time(order), 'start', 'day')))) + 1);
xlim(ax2, [0, x_upper]);
xlabel(ax2, '事件当天内的 UTC 时间 / h');
title(ax2, '持续时间最长的 8 个疑似故障时段');
grid(ax2, 'on');

sgtitle(fig, sprintf('%s 年存在疑似故障卫星的故障时段示意图', ...
    num2str(ctx.year)), 'FontWeight', 'bold', 'FontSize', 15);

viz_save(fig, ctx, sprintf('fig03_%d_suspect_fault_periods', ctx.year));
end

function [prn, layer, start_time, end_time, peak_time, ratio] = ...
    collect_events(tn, oc)

prn = [string(tn.prn); string(oc.prn)];
layer = [repmat("SISAoe", height(tn), 1); repmat("SISAoc", height(oc), 1)];
start_time = [viz_parse_utc(tn.start_utc); viz_parse_utc(oc.start_utc)];
end_time = [viz_parse_utc(tn.end_utc); viz_parse_utc(oc.end_utc)];
peak_time = [viz_parse_utc(tn.peak_utc); viz_parse_utc(oc.peak_utc)];
ratio = [viz_numeric_column(tn, 'max_error_to_threshold_ratio'); ...
         viz_numeric_column(oc, 'max_radial_to_threshold_ratio')];
end

function sizes = marker_sizes(duration_minutes)
sizes = min(260, 28 + 10 * sqrt(max(duration_minutes, 0)));
end
