function ctx = viz_context()
%VIZ_CONTEXT Return shared paths, colors and typography settings.

this_dir = fileparts(mfilename('fullpath'));
project_root = fileparts(this_dir);

ctx.project_root = project_root;
ctx.output_root = fullfile(project_root, 'output');
ctx.fault_db_dir = fullfile(ctx.output_root, 'fault_db');
ctx.orbit_diff_dir = fullfile(ctx.output_root, 'orbit_diff');
ctx.spp_dir = fullfile(ctx.output_root, 'spp');
ctx.pic_dir = fullfile(this_dir, 'pic');
ctx.cache_dir = fullfile(this_dir, 'cache');
ctx.year = 2025;
ctx.dpi = 300;
ctx.font_name = 'Microsoft YaHei';

ctx.colors.tn = [0.00 0.45 0.74];
ctx.colors.oc = [0.85 0.33 0.10];
ctx.colors.valid = [0.20 0.65 0.35];
ctx.colors.failed = [0.80 0.15 0.15];
ctx.colors.threshold = [0.25 0.25 0.25];
ctx.colors.include = [0.85 0.33 0.10];
ctx.colors.exclude = [0.00 0.45 0.74];
ctx.colors.grid = [0.82 0.82 0.82];

if ~exist(ctx.pic_dir, 'dir')
    mkdir(ctx.pic_dir);
end
if ~exist(ctx.cache_dir, 'dir')
    mkdir(ctx.cache_dir);
end
end
