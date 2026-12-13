function plot_prn_valid_epochs(ctx)
%PLOT_PRN_VALID_EPOCHS Daily valid epochs for every BDS satellite over time.

path = fullfile(ctx.fault_db_dir, ...
    sprintf('bds_suspected_faults_prn_daily_%d.csv', ctx.year));
prn_daily = viz_read_csv(path);

labels = unique(string(prn_daily.prn), 'stable');
[~, order] = sort(viz_prn_number(labels));
labels = labels(order);

valid_epochs = viz_numeric_column(prn_daily, 'valid_epochs');
all_prn = string(prn_daily.prn);
all_dates = (datetime(ctx.year, 1, 1):caldays(1):datetime(ctx.year, 12, 31))';
date_text = string(all_dates, 'yyyy-MM-dd');
row_date = viz_date_key(prn_daily.date_utc);

values = nan(numel(all_dates), numel(labels));
for i = 1:height(prn_daily)
    date_index = find(date_text == row_date(i), 1);
    prn_index = find(labels == all_prn(i), 1);
    if ~isempty(date_index) && ~isempty(prn_index)
        values(date_index, prn_index) = valid_epochs(i);
    end
end

fig = figure('Visible', 'off', 'Position', [35 35 1780 840]);
ax = axes(fig);
hold(ax, 'on');
colors = viz_categorical_colors(numel(labels));
handles = gobjects(numel(labels), 1);
for i = 1:numel(labels)
    handles(i) = plot(ax, datenum(all_dates), values(:, i), '-', ...
        'Color', colors(i, :), 'LineWidth', 1.0);
end
hold(ax, 'off');

xlabel(ax, 'UTC 日期');
ylabel(ax, '当日有效历元数');
title(ax, sprintf('%s 年各北斗卫星逐日有效历元数', num2str(ctx.year)));
viz_month_axis(ax, all_dates(1), all_dates(end));
grid(ax, 'on');
legend(ax, handles, labels, 'Location', 'eastoutside', ...
    'NumColumns', 2, 'FontSize', 7, 'Box', 'off');

text(ax, 0.99, 0.96, ...
    sprintf('卫星数：%d | 总有效历元：%s', ...
    numel(labels), add_thousands_separator(sum(valid_epochs, 'omitnan'))), ...
    'Units', 'normalized', 'HorizontalAlignment', 'right', ...
    'VerticalAlignment', 'top', 'FontSize', 10, ...
    'BackgroundColor', [1 1 1 0.86], 'Margin', 4);

viz_save(fig, ctx, sprintf('fig01_%d_prn_valid_epochs', ctx.year));
end

function text_value = add_thousands_separator(value)
text_value = sprintf('%d', value);
positions = numel(text_value) - 3:-3:1;
for i = positions
    text_value = [text_value(1:i), ',', text_value(i + 1:end)]; %#ok<AGROW>
end
end
