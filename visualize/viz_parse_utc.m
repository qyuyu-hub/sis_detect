function values = viz_parse_utc(raw)
%VIZ_PARSE_UTC Parse project UTC strings without requiring a timezone toolbox.

if isdatetime(raw)
    values = raw;
    return;
end

text_values = string(raw);
values = NaT(size(text_values));

for i = 1:numel(text_values)
    text = strtrim(erase(text_values(i), " UTC"));
    if strlength(text) == 0 || ismissing(text)
        continue;
    end

    text = regexprep(text, '\.\d+$', '');
    try
        if contains(text, " ")
            values(i) = datetime(text, 'InputFormat', 'yyyy-MM-dd HH:mm:ss');
        else
            values(i) = datetime(text, 'InputFormat', 'yyyy-MM-dd');
        end
    catch
        try
            values(i) = datetime(text);
        catch
            values(i) = NaT;
        end
    end
end
end
