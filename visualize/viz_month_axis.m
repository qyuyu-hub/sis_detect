function viz_month_axis(ax, start_date, end_date)
%VIZ_MONTH_AXIS Configure a calendar-axis with English month abbreviations.

xlim(ax, datenum([start_date, end_date]));
ticks = dateshift(start_date, 'start', 'month'):calmonths(1):end_date;
x_ticks = datenum(ticks);
xticks(ax, x_ticks);
xticklabels(ax, cellstr(datestr(x_ticks, 'mmm')));
end
