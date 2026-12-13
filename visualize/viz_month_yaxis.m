function viz_month_yaxis(ax, start_date, end_date)
%VIZ_MONTH_YAXIS Configure a calendar Y-axis with month abbreviations.

ylim(ax, datenum([start_date, end_date]));
ticks = dateshift(start_date, 'start', 'month'):calmonths(1):end_date;
y_ticks = datenum(ticks);
yticks(ax, y_ticks);
yticklabels(ax, cellstr(datestr(y_ticks, 'mmm')));
end
