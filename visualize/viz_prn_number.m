function values = viz_prn_number(prn)
%VIZ_PRN_NUMBER Convert C19/C20 style PRN labels to numeric values.

values = str2double(extractAfter(string(prn), 1));
end
