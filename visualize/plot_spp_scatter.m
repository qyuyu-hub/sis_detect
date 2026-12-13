function plot_spp_scatter(ctx)
%PLOT_SPP_SCATTER Epoch-level coordinate errors with and without target satellite.

path = fullfile(ctx.spp_dir, ...
    sprintf('spp_fault_db_suspects_%d_epochs.csv', ctx.year));
epochs = viz_read_csv(path);

include_error = viz_numeric_column(epochs, 'include_error_3d_m');
exclude_error = viz_numeric_column(epochs, 'exclude_error_3d_m');
valid = viz_logical_column(epochs, 'include_valid') & ...
        viz_logical_column(epochs, 'exclude_valid') & ...
        isfinite(include_error) & isfinite(exclude_error);
layers = string(epochs.event_layer);

fig = figure('Visible', 'off', 'Position', [70 70 980 860]);
ax = axes(fig);
hold(ax, 'on');

layer_order = ["sisaoe_suspect", "sisaoc_suspect"];
layer_names = ["SISAoe 疑似", "SISAoc 疑似"];
layer_colors = [ctx.colors.tn; ctx.colors.oc];
markers = {'o', '^'};
plotted = gobjects(0);
legend_entries = {};

for i = 1:numel(layer_order)
    mask = valid & layers == layer_order(i);
    if ~any(mask)
        continue;
    end
    h = scatter(ax, include_error(mask), exclude_error(mask), ...
        24, layer_colors(i, :), 'filled', markers{i}, ...
        'MarkerFaceAlpha', 0.32, 'MarkerEdgeAlpha', 0.12);
    plotted(end + 1) = h; %#ok<AGROW>
    legend_entries{end + 1} = sprintf('%s（%d 历元）', ...
        layer_names(i), sum(mask)); %#ok<AGROW>
end

finite_values = [include_error(valid); exclude_error(valid)];
finite_values = finite_values(isfinite(finite_values));
if isempty(finite_values)
    upper = 10;
else
    upper = prctile_local(finite_values, 99.5) * 1.08;
    upper = max(upper, 1);
end
lower = 0;

plot(ax, [lower upper], [lower upper], 'k--', 'LineWidth', 1.1);
hold(ax, 'off');
xlim(ax, [lower upper]);
ylim(ax, [lower upper]);
axis(ax, 'square');
xlabel(ax, '包含目标星的测站三维坐标误差 / m');
ylabel(ax, '排除目标星的测站三维坐标误差 / m');
title(ax, sprintf('%s 年疑似事件逐历元双 SPP 坐标误差', num2str(ctx.year)));

if ~isempty(plotted)
    legend(ax, plotted, legend_entries, 'Location', 'northwest');
end

below = sum(exclude_error(valid) < include_error(valid));
above = sum(exclude_error(valid) > include_error(valid));
tied = sum(abs(exclude_error(valid) - include_error(valid)) < 1e-9);
text(ax, 0.98, 0.03, ...
    sprintf('排除更优 %d 历元 | 包含更优 %d 历元 | 持平 %d 历元', ...
    below, above, tied), ...
    'Units', 'normalized', 'HorizontalAlignment', 'right', ...
    'VerticalAlignment', 'bottom', 'FontSize', 10, ...
    'BackgroundColor', [1 1 1 0.82], 'Margin', 4);

text(ax, 0.03, 0.97, sprintf('有效双 SPP 历元：%d', sum(valid)), ...
    'Units', 'normalized', 'VerticalAlignment', 'top', ...
    'FontSize', 10, 'BackgroundColor', [1 1 1 0.82], 'Margin', 4);

viz_save(fig, ctx, sprintf('fig06_%d_spp_include_exclude_scatter', ctx.year));
end

function value = prctile_local(values, percentile)
values = sort(values(isfinite(values)));
if isempty(values)
    value = NaN;
    return;
end
position = 1 + (numel(values) - 1) * percentile / 100;
lo = floor(position);
hi = ceil(position);
if lo == hi
    value = values(lo);
else
    value = values(lo) + (position - lo) * (values(hi) - values(lo));
end
end
