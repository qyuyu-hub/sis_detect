function plot_oc_details(ctx)
%PLOT_OC_DETAILS Detailed radial curves for the strongest OC suspects.

path = fullfile(ctx.fault_db_dir, ...
    sprintf('bds_suspected_faults_oc_suspect_windows_%d.csv', ctx.year));
windows = viz_read_csv(path);

if isempty(windows)
    fig = figure('Visible', 'off', 'Position', [80 80 1200 700]);
    text(0.5, 0.5, '没有 SISAoc 疑似窗口', 'Units', 'normalized', ...
        'HorizontalAlignment', 'center', 'FontSize', 16);
    viz_save(fig, ctx, sprintf('fig05_%d_oc_event_details', ctx.year));
    return;
end

ratio = viz_numeric_column(windows, 'max_radial_to_threshold_ratio');
[~, order] = sort(ratio, 'descend', 'MissingPlacement', 'last');
count = min(4, height(windows));
order = order(1:count);

fig = figure('Visible', 'off', 'Position', [50 50 1550 900]);
layout = tiledlayout(fig, 2, 2, 'TileSpacing', 'compact', 'Padding', 'compact');

for i = 1:count
    idx = order(i);
    ax = nexttile(layout);
    date_text = viz_date_key(windows.date_utc(idx));
    prn = string(windows.prn(idx));
    orbit_path = fullfile(ctx.orbit_diff_dir, ...
        sprintf('orbit_diff_%s_%s.csv', date_text, prn));

    if ~isfile(orbit_path)
        text(ax, 0.5, 0.5, '缺少 orbit\_diff 文件', ...
            'Units', 'normalized', 'HorizontalAlignment', 'center');
        title(ax, sprintf('%s %s', date_text, prn));
        continue;
    end

    orbit = viz_read_csv(orbit_path);
    epoch = viz_parse_utc(orbit.epoch_utc);
    start_time = viz_parse_utc(windows.start_utc(idx));
    end_time = viz_parse_utc(windows.end_utc(idx));
    plot_start = start_time - minutes(30);
    plot_end = end_time + minutes(30);
    in_plot = epoch >= plot_start & epoch <= plot_end;

    valid = true(size(epoch));
    if any(strcmp(orbit.Properties.VariableNames, 'valid'))
        valid = viz_logical_column(orbit, 'valid');
    end
    in_plot = in_plot & valid;
    if ~any(in_plot)
        text(ax, 0.5, 0.5, '窗口附近没有有效轨道历元', ...
            'Units', 'normalized', 'HorizontalAlignment', 'center');
        title(ax, sprintf('%s %s', date_text, prn));
        continue;
    end

    radial = viz_numeric_column(orbit, 'radial_m');
    radial_abs = abs(radial);
    x = datenum(epoch(in_plot));

    plot(ax, x, radial(in_plot), '-', 'Color', [0.30 0.55 0.80]);
    hold(ax, 'on');
    plot(ax, x, radial_abs(in_plot), '-', 'Color', ctx.colors.oc, ...
        'LineWidth', 1.8);

    threshold = viz_numeric_column(windows, 'threshold_m_at_max_ratio');
    threshold = threshold(idx);
    if isfinite(threshold)
        yline(ax, threshold, '--', 'OC 门限', ...
            'Color', ctx.colors.threshold, 'LineWidth', 1.2, ...
            'LabelHorizontalAlignment', 'left');
    end
    yline(ax, 0, '-', 'Color', [0.55 0.55 0.55]);

    viz_day_axis(ax, plot_start, plot_end);
    ylabel(ax, '径向误差 / m');
    xlabel(ax, 'UTC 时间');
    title(ax, sprintf('E%d | %s %s | 门限比 %.2f', ...
        windows.event_id(idx), date_text, prn, ratio(idx)));

    values = [radial(in_plot); radial_abs(in_plot)];
    if isfinite(threshold)
        values(end + 1) = threshold;
    end
    values = values(isfinite(values));
    if ~isempty(values)
        ylim(ax, [min([0; values]), max([0; values]) * 1.08 + 0.05]);
    end
    if i == 1
        legend(ax, {'径向误差', '|径向误差|', 'OC 门限'}, ...
            'Location', 'best', 'FontSize', 8);
    end
end

sgtitle(fig, sprintf('%s 年最强 SISAoc 疑似窗口径向误差细节', ...
    num2str(ctx.year)), 'FontWeight', 'bold', 'FontSize', 15);

viz_save(fig, ctx, sprintf('fig05_%d_oc_event_details', ctx.year));
end
