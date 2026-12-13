function colors = viz_categorical_colors(count)
%VIZ_CATEGORICAL_COLORS Distinct colors for many satellite series.

if exist('turbo', 'file') == 2
    colors = turbo(count);
elseif exist('parula', 'file') == 2
    colors = parula(count);
else
    colors = hsv(count);
end
end
