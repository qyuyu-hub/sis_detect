function data = load_annual_3d_errors(ctx)
%LOAD_ANNUAL_3D_ERRORS Aggregate annual 3D orbit-error time series by PRN.

cache_path = fullfile(ctx.cache_dir, ...
    sprintf('orbit_3d_timeseries_%d.mat', ctx.year));
pattern = fullfile(ctx.orbit_diff_dir, ...
    sprintf('orbit_diff_%d-*.csv', ctx.year));
files = dir(pattern);

if isempty(files)
    error('No orbit_diff files found for %d in %s', ...
        ctx.year, ctx.orbit_diff_dir);
end

latest_file_time = max([files.datenum]);
if exist(cache_path, 'file')
    cache_info = dir(cache_path);
    if cache_info.datenum >= latest_file_time
        loaded = load(cache_path);
        data = loaded.data;
        fprintf('Loaded 3D error time-series cache: %s\n', cache_path);
        return;
    end
end

header = first_line(fullfile(files(1).folder, files(1).name));
columns = strsplit(header, ',');
error_index = find(strcmp(columns, 'position_error_3d_m'), 1);
week_index = find(strcmp(columns, 'bdt_week'), 1);
sow_index = find(strcmp(columns, 'bdt_sow'), 1);
if isempty(error_index) || isempty(week_index) || isempty(sow_index)
    error('Required time/error columns are missing in %s', files(1).name);
end

values_map = containers.Map('KeyType', 'char', 'ValueType', 'any');
times_map = containers.Map('KeyType', 'char', 'ValueType', 'any');
for i = 1:numel(files)
    file_path = fullfile(files(i).folder, files(i).name);
    token = regexp(files(i).name, '_(C\d+)\.csv$', 'tokens', 'once');
    if isempty(token)
        continue;
    end
    prn = token{1};

    matrix = readmatrix(file_path, 'Delimiter', ',', 'NumHeaderLines', 1);
    if size(matrix, 2) < max([error_index, week_index, sow_index])
        continue;
    end

    errors = matrix(:, error_index);
    bdt_seconds = matrix(:, week_index) * 7 * 86400 + matrix(:, sow_index);
    valid = isfinite(errors) & isfinite(bdt_seconds);
    errors = errors(valid);
    bdt_seconds = bdt_seconds(valid);
    if isempty(errors)
        continue;
    end

    if isKey(values_map, prn)
        values_map(prn) = [values_map(prn); errors];
        times_map(prn) = [times_map(prn); bdt_seconds];
    else
        values_map(prn) = errors;
        times_map(prn) = bdt_seconds;
    end

    if mod(i, 500) == 0
        fprintf('  3D error aggregation: %d/%d files\n', i, numel(files));
    end
end

prns = string(keys(values_map));
[~, order] = sort(viz_prn_number(prns));
prns = prns(order);
errors = cell(1, numel(prns));
times = cell(1, numel(prns));
for i = 1:numel(prns)
    prn_key = char(prns(i));
    [sorted_bdt, order] = sort(times_map(prn_key));
    sorted_errors = values_map(prn_key);
    times{i} = datetime(2006, 1, 1) + seconds(sorted_bdt - 4);
    errors{i} = sorted_errors(order);
end

data = struct();
data.year = ctx.year;
data.prns = prns;
data.errors = errors;
data.times = times;
data.file_count = numel(files);
data.epoch_count = sum(cellfun(@numel, errors));
data.generated_at = datetime('now');
save(cache_path, 'data', '-v7.3');
fprintf('Saved 3D error time-series cache: %s\n', cache_path);
end

function line = first_line(path)
fid = fopen(path, 'r');
if fid < 0
    error('Cannot open %s', path);
end
cleanup = onCleanup(@() fclose(fid));
line = fgetl(fid);
if ~ischar(line)
    error('Cannot read header from %s', path);
end
end
