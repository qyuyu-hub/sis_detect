function plot_spp_ttest(ctx)
%PLOT_SPP_TTEST Data snooping Student-t diagnostics for target satellites.

epoch_path = fullfile(ctx.spp_dir, ...
    sprintf('spp_fault_db_suspects_%d_epochs.csv', ctx.year));
summary_path = fullfile(ctx.spp_dir, ...
    sprintf('spp_fault_db_suspects_%d_summary.csv', ctx.year));

epochs = viz_read_csv(epoch_path);
summary = viz_read_csv(summary_path);

tested = viz_logical_column(epochs, 'data_snooping_tested');
t_stat = viz_numeric_column(epochs, 'target_t_statistic');
t_critical = viz_numeric_column(epochs, 't_critical');
position_difference = viz_numeric_column(epochs, 'position_difference_3d_m');
valid = tested & isfinite(t_stat) & isfinite(t_critical) & ...
        t_critical > 0 & isfinite(position_difference);

t_ratio = abs(t_stat(valid)) ./ t_critical(valid);
position_difference_valid = position_difference(valid);
layers = string(epochs.event_layer(valid));

fig = figure('Visible', 'off', 'Position', [55 55 1500 830]);
tiledlayout(fig, 1, 2, 'TileSpacing', 'compact', 'Padding', 'compact');

ax1 = nexttile;
hold(ax1, 'on');
if isempty(t_ratio)
    text(ax1, 0.5, 0.5, '没有完成 t 检验的历元', ...
        'Units', 'normalized', 'HorizontalAlignment', 'center');
else
    upper = max([1.05; t_ratio]);
    edges = linspace(0, upper, 30);
    histogram(ax1, t_ratio, edges, ...
        'FaceColor', [0.45 0.55 0.70], 'FaceAlpha', 0.70);
end
yline(ax1, 1, '--', '拒绝门限', 'Color', ctx.colors.failed, ...
    'LineWidth', 1.4, 'LabelHorizontalAlignment', 'left');
xlabel(ax1, '|t| / t_{critical}');
ylabel(ax1, '历元数');
title(ax1, '目标星 data snooping 显著性比分布');
grid(ax1, 'on');

ax2 = nexttile;
hold(ax2, 'on');
layer_order = ["sisaoe_suspect", "sisaoc_suspect"];
layer_names = ["SISAoe 疑似", "SISAoc 疑似"];
layer_colors = [ctx.colors.tn; ctx.colors.oc];
markers = {'o', '^'};
plotted = gobjects(0);
legend_entries = {};
for i = 1:numel(layer_order)
    mask = layers == layer_order(i);
    if ~any(mask)
        continue;
    end
    h = scatter(ax2, t_ratio(mask), position_difference_valid(mask), ...
        26, layer_colors(i, :), 'filled', markers{i}, ...
        'MarkerFaceAlpha', 0.34, 'MarkerEdgeAlpha', 0.12);
    plotted(end + 1) = h; %#ok<AGROW>
    legend_entries{end + 1} = sprintf('%s（%d）', ...
        layer_names(i), sum(mask)); %#ok<AGROW>
end
yline(ax2, 1, '--', '拒绝门限', 'Color', ctx.colors.failed, ...
    'LineWidth', 1.4, 'LabelHorizontalAlignment', 'left');
xlabel(ax2, '|t| / t_{critical}');
ylabel(ax2, '双 SPP 位置差 / m');
title(ax2, '显著性比与位置差的联合分布');
if ~isempty(plotted)
    legend(ax2, plotted, legend_entries, 'Location', 'best');
end
grid(ax2, 'on');
hold(ax2, 'off');

computed = strcmpi(string(summary.status), "computed");
rejected_events = sum(strcmpi(string(summary.data_snooping_status), ...
    "target_rejected") & computed);
not_rejected_events = sum(strcmpi(string(summary.data_snooping_status), ...
    "not_rejected") & computed);
sgtitle(fig, sprintf('%s 年 t 检验：%d 个历元完成检验；%d 个事件中 %d 个拒绝、%d 个未拒绝', ...
    num2str(ctx.year), sum(tested), sum(computed), ...
    rejected_events, not_rejected_events), ...
    'FontWeight', 'bold', 'FontSize', 15);

viz_save(fig, ctx, sprintf('fig08_%d_spp_t_test', ctx.year));
end
