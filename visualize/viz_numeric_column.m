function values = viz_numeric_column(tbl, name)
%VIZ_NUMERIC_COLUMN Convert a CSV column to a double vector.

raw = tbl.(name);
if isnumeric(raw) || islogical(raw)
    values = double(raw);
elseif iscell(raw)
    values = str2double(string(raw));
else
    values = str2double(string(raw));
end
values = values(:);
end
