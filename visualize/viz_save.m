function paths = viz_save(fig, ctx, stem)
%VIZ_SAVE Save a figure as high-resolution PNG and editable MATLAB FIG.

viz_apply_theme(fig, ctx);
set(fig, 'PaperPositionMode', 'auto');
drawnow;

png_path = fullfile(ctx.pic_dir, [stem '.png']);
fig_path = fullfile(ctx.pic_dir, [stem '.fig']);

print(fig, png_path, '-dpng', sprintf('-r%d', ctx.dpi));
savefig(fig, fig_path);
close(fig);

paths.png = png_path;
paths.fig = fig_path;
end
