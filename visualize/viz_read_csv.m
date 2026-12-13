function tbl = viz_read_csv(path)
%VIZ_READ_CSV Read project CSV with an explicit comma delimiter.

tbl = readtable(path, ...
    'Delimiter', ',', ...
    'VariableNamingRule', 'preserve');
end
