function values = viz_date_key(raw)
%VIZ_DATE_KEY Convert datetime/text dates to YYYY-MM-DD project keys.

if isdatetime(raw)
    values = string(raw, 'yyyy-MM-dd');
else
    text_values = string(raw);
    values = strings(size(text_values));
    for i = 1:numel(text_values)
        parsed = viz_parse_utc(text_values(i));
        if isnat(parsed)
            values(i) = text_values(i);
        else
            values(i) = string(parsed, 'yyyy-MM-dd');
        end
    end
end
values = values(:);
end
