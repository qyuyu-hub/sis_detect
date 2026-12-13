function viz_boxplot_groups(ax, values, labels, colors, y_label)
%VIZ_BOXPLOT_GROUPS Draw grouped box plots with deterministic jitter.

hold(ax, 'on');
use_boxchart = exist('boxchart', 'file') == 2;

for i = 1:numel(values)
    v = values{i}(:);
    v = v(isfinite(v));
    if isempty(v)
        continue;
    end

    if use_boxchart
        boxchart(ax, i * ones(size(v)), v, ...
            'BoxFaceColor', colors(i, :), ...
            'BoxFaceAlpha', 0.28, ...
            'MarkerStyle', '.', ...
            'MarkerColor', colors(i, :));
    else
        q = local_quantile(v, [0.05 0.25 0.50 0.75 0.95]);
        patch(ax, i + [-0.22 0.22 0.22 -0.22], ...
            [q(2) q(2) q(4) q(4)], colors(i, :), ...
            'FaceAlpha', 0.24, 'EdgeColor', colors(i, :));
        plot(ax, i + [-0.25 0.25], [q(3) q(3)], ...
            'Color', colors(i, :), 'LineWidth', 2);
        plot(ax, i * [1 1], [q(2) q(1)], '-', 'Color', colors(i, :));
        plot(ax, i * [1 1], [q(4) q(5)], '-', 'Color', colors(i, :));
        plot(ax, i + [-0.10 0.10], [q(1) q(1)], '-', 'Color', colors(i, :));
        plot(ax, i + [-0.10 0.10], [q(5) q(5)], '-', 'Color', colors(i, :));
    end

    old_state = rng;
    cleanup = onCleanup(@() rng(old_state));
    rng(1000 + i, 'twister');
    jitter = 0.12 * (rand(size(v)) - 0.5);
    scatter(ax, i + jitter, v, 14, colors(i, :), 'filled', ...
        'MarkerFaceAlpha', 0.20, 'MarkerEdgeAlpha', 0.05);
    clear cleanup;
end

xlim(ax, [0.5, numel(values) + 0.5]);
xticks(ax, 1:numel(values));
xticklabels(ax, labels);
ylabel(ax, y_label);
grid(ax, 'on');
hold(ax, 'off');
end

function q = local_quantile(values, probabilities)
sorted_values = sort(values(:));
n = numel(sorted_values);
q = zeros(size(probabilities));
for i = 1:numel(probabilities)
    position = 1 + (n - 1) * probabilities(i);
    lower_index = floor(position);
    upper_index = ceil(position);
    if lower_index == upper_index
        q(i) = sorted_values(lower_index);
    else
        weight = position - lower_index;
        q(i) = (1 - weight) * sorted_values(lower_index) + ...
               weight * sorted_values(upper_index);
    end
end
end
