function values = viz_logical_column(tbl, name)
%VIZ_LOGICAL_COLUMN Robustly parse MATLAB readtable logical-like text.

raw = tbl.(name);
if islogical(raw)
    values = raw(:);
    return;
end
if isnumeric(raw)
    values = raw(:) ~= 0;
    return;
end

text_values = lower(strtrim(string(raw)));
values = ismember(text_values(:), ["true", "1", "yes"]);
end
