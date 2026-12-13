function plot_spp_case_series(ctx)
%PLOT_SPP_CASE_SERIES Three-case epoch-level SPP error time series.

summary_path = fullfile(ctx.spp_dir, ...
    sprintf('spp_fault_db_suspects_%d_summary.csv', ctx.year));
epoch_path = fullfile(ctx.spp_dir, ...
    sprintf('spp_fault_db_suspects_%d_epochs.csv', ctx.year));

summary = viz_read_csv(summary_path);
epochs = viz_read_csv(epoch_path);
computed = strcmpi(string(summary.status), "computed");
summary = summary(computed, :);

fig = figure('Visible', 'off', 'Position', [35 35 1650 1000]);
layout = tiledlayout(fig, 3, 3, 'TileSpacing', 'compact', 'Padding', 'compact');

if isempty(summary)
    ax = nexttile(layout, [1 9]);
    text(ax, 0.5, 0.5, '没有 computed 事件', ...
        'Units', 'normalized', 'HorizontalAlignment', 'center', ...
        'FontSize', 16);
    viz_save(fig, ctx, sprintf('fig09_%d_spp_case_timeseries', ctx.year));
    return;
end

selected = select_cases(summary, 3);
metric_columns = {
    {'include_error_3d_m', 'exclude_error_3d_m'}, '三维误差 / m'
    {'include_horizontal_error_m', 'exclude_horizontal_error_m'}, '水平误差 / m'
    {'include_vertical_error_m', 'exclude_vertical_error_m'}, '垂直误差 / m'
};

for case_index = 1:numel(selected)
    idx = selected(case_index);
    layer = string(summary.event_layer(idx));
    event_id = string(summary.event_id(idx));
    station_id = string(summary.station_id(idx));
    prn = string(summary.suspect_prn(idx));
    date_text = viz_date_key(summary.date_utc(idx));

    event_mask = string(epochs.event_layer) == layer & ...
                 string(epochs.event_id) == event_id & ...
                 string(epochs.station_id) == station_id;
    event_epochs = epochs(event_mask, :);

    include_valid = viz_logical_column(event_epochs, 'include_valid');
    exclude_valid = viz_logical_column(event_epochs, 'exclude_valid');
    pair_valid = include_valid & exclude_valid;
    event_epochs = event_epochs(pair_valid, :);
    time = viz_parse_utc(event_epochs.epoch_utc);

    for metric_index = 1:size(metric_columns, 1)
        ax = nexttile(layout, (metric_index - 1) * 3 + case_index);
        if isempty(event_epochs)
            text(ax, 0.5, 0.5, '没有有效双 SPP 历元', ...
                'Units', 'normalized', 'HorizontalAlignment', 'center');
            continue;
        end

        columns = metric_columns{metric_index, 1};
        include_error = viz_numeric_column(event_epochs, columns{1});
        exclude_error = viz_numeric_column(event_epochs, columns{2});
        x = datenum(time);

        plot(ax, x, include_error, '-o', ...
            'Color', ctx.colors.include, 'LineWidth', 1.5, ...
            'MarkerSize', 3.2, 'MarkerFaceColor', ctx.colors.include);
        hold(ax, 'on');
        plot(ax, x, exclude_error, '-^', ...
            'Color', ctx.colors.exclude, 'LineWidth', 1.5, ...
            'MarkerSize', 3.2, 'MarkerFaceColor', ctx.colors.exclude);
        hold(ax, 'off');

        viz_day_axis(ax, min(time), max(time));
        xlabel(ax, 'UTC 时间');
        ylabel(ax, metric_columns{metric_index, 2});
        grid(ax, 'on');

        if metric_index == 1
            title(ax, sprintf('案例 %d | %s %s', case_index, date_text, prn));
        end
        if metric_index == 1 && case_index == 1
            legend(ax, {'包含目标星', '排除目标星'}, ...
                'Location', 'best', 'FontSize', 8);
        end
    end

    fprintf('Case %d: %s | event %s | %s | %s | epochs=%d\n', ...
        case_index, layer, event_id, date_text, prn, height(event_epochs));
end

sgtitle(fig, sprintf('%s 年典型 SPP 事件逐历元误差（包含 vs 排除目标星）', ...
    num2str(ctx.year)), 'FontWeight', 'bold', 'FontSize', 15);

viz_save(fig, ctx, sprintf('fig09_%d_spp_case_timeseries', ctx.year));
end

function selected = select_cases(summary, count)
position_difference = viz_numeric_column(summary, ...
    'mean_position_difference_3d_m');
[~, order] = sort(position_difference, 'descend', 'MissingPlacement', 'last');
layers = string(summary.event_layer);

selected = [];
for i = 1:numel(order)
    if ~isempty(selected) && ...
            layers(order(i)) == layers(selected(1)) && numel(selected) == 1
        continue;
    end
    selected(end + 1) = order(i); %#ok<AGROW>
    if numel(selected) >= count
        break;
    end
end

if numel(selected) < count
    for i = 1:numel(order)
        if ~any(selected == order(i))
            selected(end + 1) = order(i); %#ok<AGROW>
            if numel(selected) >= count
                break;
            end
        end
    end
end
end
