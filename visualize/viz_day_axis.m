function viz_day_axis(ax, start_time, end_time)
%VIZ_DAY_AXIS Configure an intraday axis with HH:MM labels.

xlim(ax, datenum([start_time, end_time]));
x_ticks = linspace(datenum(start_time), datenum(end_time), 5);
xticks(ax, x_ticks);
xticklabels(ax, cellstr(datestr(x_ticks, 'HH:MM')));
end
