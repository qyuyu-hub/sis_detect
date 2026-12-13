function plot_prn_orbit_3d_errors(ctx)
%PLOT_PRN_ORBIT_3D_ERRORS Annual 3D orbit-error time series by satellite.

data = load_annual_3d_errors(ctx);
labels = data.prns;
values = data.errors;
times = data.times;

all_dates = (datetime(ctx.year, 1, 1):caldays(1):datetime(ctx.year, 12, 31))';
daily_mean = nan(numel(all_dates), numel(labels));
for i = 1:numel(labels)
    valid = isfinite(values{i}) & ~isnat(times{i});
    day_values = dateshift(times{i}(valid), 'start', 'day');
    errors = values{i}(valid);
    if isempty(errors)
        continue;
    end
    [unique_days, ~, groups] = unique(day_values);
    means = accumarray(groups, errors, [], @mean);
    [tf, date_index] = ismember(unique_days, all_dates);
    daily_mean(date_index(tf), i) = means(tf);
end

fig = figure('Visible', 'off', 'Position', [35 35 1800 860]);
ax = axes(fig);
hold(ax, 'on');
colors = viz_categorical_colors(numel(labels));
handles = gobjects(numel(labels), 1);
for i = 1:numel(labels)
    handles(i) = plot(ax, datenum(all_dates), daily_mean(:, i), '-', ...
        'Color', colors(i, :), 'LineWidth', 1.0);
end
hold(ax, 'off');

xlabel(ax, 'UTC 日期');
ylabel(ax, '轨道三维位置误差 / m');
title(ax, sprintf('%s 年各北斗卫星逐日平均轨道三维位置误差', ...
    num2str(ctx.year)));
viz_month_axis(ax, datetime(ctx.year, 1, 1), datetime(ctx.year, 12, 31));
grid(ax, 'on');
legend(ax, handles, labels, 'Location', 'eastoutside', ...
    'NumColumns', 2, 'FontSize', 7, 'Box', 'off');

text(ax, 0.99, 0.96, ...
    sprintf('文件：%d | 有效历元：%d', ...
    data.file_count, data.epoch_count), ...
    'Units', 'normalized', 'HorizontalAlignment', 'right', ...
    'VerticalAlignment', 'top', 'FontSize', 10, ...
    'BackgroundColor', [1 1 1 0.86], 'Margin', 4);

viz_save(fig, ctx, sprintf('fig02_%d_prn_orbit_3d_errors', ctx.year));
end
