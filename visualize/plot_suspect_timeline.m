function plot_suspect_timeline(ctx)
%PLOT_SUSPECT_TIMELINE Plot SISAoe and SISAoc suspect events by date and PRN.

tn_path = fullfile(ctx.fault_db_dir, ...
    sprintf('bds_suspected_faults_suspect_windows_%d.csv', ctx.year));
oc_path = fullfile(ctx.fault_db_dir, ...
    sprintf('bds_suspected_faults_oc_suspect_windows_%d.csv', ctx.year));

tn = viz_read_csv(tn_path);
oc = viz_read_csv(oc_path);

fig = figure('Visible', 'off', 'Position', [60 60 1520 880]);
tiledlayout(fig, 2, 1, 'TileSpacing', 'compact', 'Padding', 'compact');

ax1 = nexttile;
draw_layer(ax1, tn, 'max_error_to_threshold_ratio', ...
    'start_utc', 'end_utc', ctx.colors.tn, 'SISAoe 疑似窗口', ctx);

ax2 = nexttile;
draw_layer(ax2, oc, 'max_radial_to_threshold_ratio', ...
    'start_utc', 'end_utc', ctx.colors.oc, 'SISAoc 疑似窗口', ctx);

sgtitle(fig, sprintf('%s 年疑似异常事件时间线（颜色表示门限比，点大小表示持续时间）', ...
    num2str(ctx.year)), 'FontWeight', 'bold', 'FontSize', 15);

viz_save(fig, ctx, sprintf('fig03_%d_suspect_timeline', ctx.year));
end

function draw_layer(ax, tbl, ratio_column, start_column, end_column, color, title_text, ctx)
if isempty(tbl)
    text(ax, 0.5, 0.5, '没有事件', 'Units', 'normalized', ...
        'HorizontalAlignment', 'center');
    title(ax, title_text);
    return;
end

peak = viz_parse_utc(tbl.peak_utc);
start_time = viz_parse_utc(tbl.(start_column));
end_time = viz_parse_utc(tbl.(end_column));
prn_numbers = viz_prn_number(tbl.prn);
ratio = viz_numeric_column(tbl, ratio_column);
duration = minutes(end_time - start_time);
marker_size = min(320, 30 + 12 * sqrt(max(duration, 0)));

scatter(ax, datenum(peak), prn_numbers, marker_size, ratio, 'filled', ...
    'MarkerEdgeColor', 0.25 * [1 1 1], 'MarkerEdgeAlpha', 0.45, ...
    'MarkerFaceAlpha', 0.82);
colormap(ax, [0.85 * [1 1 1] + 0.15 * color; ...
              0.45 * [1 1 1] + 0.55 * color; ...
              color; color * 0.55]);
cb = colorbar(ax);
ylabel(cb, '门限比');

all_prn = unique(prn_numbers);
y_ticks = all_prn;
yticks(ax, y_ticks);
yticklabels(ax, "C" + string(y_ticks));
ylabel(ax, 'BDS PRN');
title(ax, sprintf('%s（%d 个窗口）', title_text, height(tbl)));
viz_month_axis(ax, datetime(ctx.year, 1, 1), datetime(ctx.year, 12, 31));

% Annotate the strongest events in each layer.
[~, order] = sort(ratio, 'descend', 'MissingPlacement', 'last');
label_count = min(1, numel(order));
for i = 1:label_count
    idx = order(i);
    text(ax, datenum(peak(idx)), prn_numbers(idx) + 0.45, ...
        sprintf('E%d', tbl.event_id(idx)), ...
        'Color', 0.25 * [1 1 1], 'FontSize', 8, ...
        'HorizontalAlignment', 'center');
end
end
