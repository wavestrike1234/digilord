// dl208_green.js - RE-201 style green plate (display only): rounded green panel with a thin light inner line.
// Sits in front of the section background but before the controls, so knobs, buttons and labels draw on top.
mgraphics.init();
mgraphics.relative_coords = 0;
mgraphics.autofill = 0;
inlets = 1;
outlets = 0;
function rr(x, y, w, h, r) {
	mgraphics.move_to(x + r, y);
	mgraphics.line_to(x + w - r, y);
	mgraphics.arc(x + w - r, y + r, r, -Math.PI / 2, 0);
	mgraphics.line_to(x + w, y + h - r);
	mgraphics.arc(x + w - r, y + h - r, r, 0, Math.PI / 2);
	mgraphics.line_to(x + r, y + h);
	mgraphics.arc(x + r, y + h - r, r, Math.PI / 2, Math.PI);
	mgraphics.line_to(x, y + r);
	mgraphics.arc(x + r, y + r, r, Math.PI, Math.PI * 1.5);
	mgraphics.close_path();
}
function paint() {
	var w = mgraphics.size[0], h = mgraphics.size[1];
	mgraphics.set_source_rgba(0.36, 0.58, 0.12, 1);
	rr(0, 0, w, h, 9);
	mgraphics.fill();
	mgraphics.set_source_rgba(0.86, 0.95, 0.78, 1);
	mgraphics.set_line_width(1);
	rr(3.5, 2.5, w - 7, h - 5, 7);
	mgraphics.stroke();
}
