function plot_spp_event_stats(ctx)
%PLOT_SPP_EVENT_STATS Event-level improvement, separation and PRN distribution.

path = fullfile(ctx.spp_dir, ...
    sprintf('spp_fault_db_suspects_%d_summary.csv', ctx.year));
summary = viz_read_csv(path);
computed = strcmpi(string(summary.status), "computed");
summary = summary(computed, :);

if isempty(summary)
    fig = figure('Visible', 'off', 'Position', [80 80 1200 700]);
    text(0.5, 0.5, '没有 computed 事件', 'Units', 'normalized', ...
        'HorizontalAlignment', 'center', 'FontSize', 16);
    viz_save(fig, ctx, sprintf('fig07_%d_spp_event_improvement', ctx.year));
    return;
end

layers = string(summary.event_layer);
layer_order = ["sisaoe_suspect", "sisaoc_suspect"];
layer_names = ["SISAoe", "SISAoc"];
colors = [ctx.colors.tn; ctx.colors.oc];

improvement = viz_numeric_column(summary, 'mean_error_improvement_m');
position_difference = viz_numeric_column(summary, 'mean_position_difference_3d_m');
include_rms = viz_numeric_column(summary, 'mean_include_residual_rms_m');
exclude_rms = viz_numeric_column(summary, 'mean_exclude_residual_rms_m');
rms_improvement = include_rms - exclude_rms;

fig = figure('Visible', 'off', 'Position', [50 50 1550 940]);
layout = tiledlayout(fig, 2, 2, 'TileSpacing', 'compact', 'Padding', 'compact');

ax1 = nexttile(layout);
viz_boxplot_groups(ax1, group_values(improvement, layers, layer_order), ...
    layer_names, colors, '包含误差 − 排除误差 / m');
yline(ax1, 0, '--', '无改善', 'Color', ctx.colors.threshold, ...
    'LabelHorizontalAlignment', 'left');
title(ax1, '排除目标星后的坐标误差改善');

ax2 = nexttile(layout);
viz_boxplot_groups(ax2, group_values(position_difference, layers, layer_order), ...
    layer_names, colors, '包含/排除解位置差 / m');
title(ax2, '双 SPP 位置差');

ax3 = nexttile(layout);
viz_boxplot_groups(ax3, group_values(rms_improvement, layers, layer_order), ...
    layer_names, colors, '包含 RMS − 排除 RMS / m');
yline(ax3, 0, '--', '无改善', 'Color', ctx.colors.threshold, ...
    'LabelHorizontalAlignment', 'left');
title(ax3, '伪距残差 RMS 改善');

ax4 = nexttile(layout);
draw_prn_counts(ax4, summary, layers, layer_order, colors);
title(ax4, '完成验证的事件 PRN 分布');

sgtitle(fig, sprintf('%s 年 %d 个完成事件的 SPP 验证统计', ...
    num2str(ctx.year), height(summary)), ...
    'FontWeight', 'bold', 'FontSize', 15);

viz_save(fig, ctx, sprintf('fig07_%d_spp_event_improvement', ctx.year));
end

function values = group_values(metric, layers, layer_order)
values = cell(1, numel(layer_order));
for i = 1:numel(layer_order)
    values{i} = metric(layers == layer_order(i));
end
end

function draw_prn_counts(ax, summary, layers, layer_order, colors)
prn = string(summary.suspect_prn);
[~, order] = sort(viz_prn_number(unique(prn, 'stable')));
unique_prn = unique(prn, 'stable');
unique_prn = unique_prn(order);
counts = zeros(numel(unique_prn), numel(layer_order));

for i = 1:numel(layer_order)
    for j = 1:numel(unique_prn)
        counts(j, i) = sum(layers == layer_order(i) & prn == unique_prn(j));
    end
end

b = bar(ax, 1:numel(unique_prn), counts, 0.82, 'stacked');
for i = 1:numel(b)
    b(i).FaceColor = colors(i, :);
    b(i).FaceAlpha = 0.80;
end
xticks(ax, 1:numel(unique_prn));
xticklabels(ax, unique_prn);
xtickangle(ax, 0);
xlabel(ax, '疑似目标 PRN');
ylabel(ax, '完成事件数');
legend(ax, {'SISAoe 疑似', 'SISAoc 疑似'}, 'Location', 'best');
grid(ax, 'on');
end
