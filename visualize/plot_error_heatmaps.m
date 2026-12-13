function plot_error_heatmaps(ctx)
%PLOT_ERROR_HEATMAPS Date-by-PRN heatmaps for T/N and OC channels.

path = fullfile(ctx.fault_db_dir, ...
    sprintf('bds_suspected_faults_prn_daily_%d.csv', ctx.year));
prn_daily = viz_read_csv(path);

prn_labels = unique(string(prn_daily.prn), 'stable');
[~, order] = sort(viz_prn_number(prn_labels));
prn_labels = prn_labels(order);

start_date = datetime(ctx.year, 1, 1);
end_date = datetime(ctx.year, 12, 31);
all_dates = (start_date:caldays(1):end_date)';
date_text = string(all_dates, 'yyyy-MM-dd');

tn = viz_numeric_column(prn_daily, 'max_error_to_sisaoe_ratio');
oc = viz_numeric_column(prn_daily, 'max_radial_to_sisaoc_ratio') / 4.42;

[tf_date, date_index] = ismember(viz_date_key(prn_daily.date_utc), date_text);
original_prn = string(prn_daily.prn);
[tf_prn, prn_index] = ismember(original_prn, prn_labels);
valid = tf_date & tf_prn;

tn_matrix = accumarray([date_index(valid), prn_index(valid)], ...
    tn(valid), [numel(all_dates), numel(prn_labels)], @max, NaN);
oc_matrix = accumarray([date_index(valid), prn_index(valid)], ...
    oc(valid), [numel(all_dates), numel(prn_labels)], @max, NaN);

fig = figure('Visible', 'off', 'Position', [50 50 1550 880]);
tiledlayout(fig, 1, 2, 'TileSpacing', 'compact', 'Padding', 'compact');

ax1 = nexttile;
draw_heatmap(ax1, tn_matrix, prn_labels, all_dates, ctx.colors.tn, ...
    'T/N: ETN / SISAoe', 1.0);

ax2 = nexttile;
draw_heatmap(ax2, oc_matrix, prn_labels, all_dates, ctx.colors.oc, ...
    'OC: |R| / (4.42 SISAoc)', 1.0);

sgtitle(fig, sprintf('%s 年北斗卫星逐日异常门限比热图', num2str(ctx.year)), ...
    'FontWeight', 'bold', 'FontSize', 15);

viz_save(fig, ctx, sprintf('fig02_%d_tn_oc_heatmaps', ctx.year));
end

function draw_heatmap(ax, matrix, prn_labels, dates, accent, title_text, threshold)
imagesc(ax, 1:numel(prn_labels), datenum(dates), matrix);
axis(ax, 'xy');
xlim(ax, [0.5, numel(prn_labels) + 0.5]);
set(ax, 'Color', [0.96 0.96 0.96]);
alpha_data = double(isfinite(matrix));
set(findobj(ax, 'Type', 'image'), 'AlphaData', alpha_data);

colormap(ax, make_colormap(accent));
finite_values = matrix(isfinite(matrix));
if isempty(finite_values)
    c_limits = [0 1];
else
    upper = prctile_local(finite_values, 98);
    c_limits = [0, max(threshold * 1.05, upper)];
end
if c_limits(2) <= c_limits(1)
    c_limits = c_limits(1) + [0 1];
end
caxis(ax, c_limits);
cb = colorbar(ax);
ylabel(cb, '门限比');

xticks(ax, 1:numel(prn_labels));
xticklabels(ax, prn_labels);
xtickangle(ax, 90);
xlabel(ax, 'BDS PRN');
ylabel(ax, 'UTC 日期');
title(ax, title_text);
viz_month_yaxis(ax, dates(1), dates(end));
end

function cmap = make_colormap(accent)
white = [1 1 1];
mid = 0.5 * white + 0.5 * accent;
dark = 0.55 * accent;
cmap = [white; mid; accent; dark];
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
