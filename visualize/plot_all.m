function plot_all()
%PLOT_ALL Generate the core BDS SIS evaluation figures.

ctx = viz_context();
steps = {
    @plot_prn_valid_epochs
    @plot_prn_orbit_3d_errors
    @plot_suspect_fault_periods
};

success_count = 0;
failure_count = 0;

for i = 1:numel(steps)
    name = func2str(steps{i});
    fprintf('[%d/%d] %s\n', i, numel(steps), name);
    try
        feval(steps{i}, ctx);
        success_count = success_count + 1;
    catch error_info
        failure_count = failure_count + 1;
        warning('%s failed: %s', name, error_info.message);
        if ~isempty(error_info.stack)
            fprintf('  at %s:%d\n', error_info.stack(1).name, error_info.stack(1).line);
        end
    end
end

fprintf('Visualization complete: %d succeeded, %d failed.\n', ...
    success_count, failure_count);
fprintf('Output directory: %s\n', ctx.pic_dir);
end
