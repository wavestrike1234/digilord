// bass LFO meters (v281): black panel, white labels, aqua bar like the sidechain meter. a(v) = LFO 1, b(v) = LFO 2 (-1..1).
mgraphics.init(); mgraphics.relative_coords = 0; mgraphics.autofill = 0;
inlets = 1; outlets = 0;
var V = [0, 0], LAB = ['LFO 1 > CUT', 'LFO 2 > RES'];
function paint() {
	var W = mgraphics.size[0], H = mgraphics.size[1], rh = H / 2, cx = W / 2, tw = W - 12, f, m;
	mgraphics.set_source_rgba(0.02, 0.055, 0.05, 1); mgraphics.rectangle(0, 0, W, H); mgraphics.fill();
	mgraphics.select_font_face('Arial Bold'); mgraphics.set_font_size(7);
	for (f = 0; f < 2; f++) {
		var y0 = f * rh, ty = y0 + 12, th = 6;
		mgraphics.set_source_rgba(1, 1, 1, 0.95); mgraphics.move_to(6, y0 + 9); mgraphics.show_text(LAB[f]);
		// track
		mgraphics.set_source_rgba(0.25, 0.7, 0.5, 0.08); mgraphics.rectangle(6, ty, tw, th); mgraphics.fill();
		// ticks
		mgraphics.set_source_rgba(0.85, 0.92, 0.9, 0.55); mgraphics.set_line_width(1);
		for (m = 0; m <= 4; m++) { var x = 6 + tw * m / 4; mgraphics.move_to(x, ty - 1); mgraphics.line_to(x, ty + (m == 2 ? 9 : 7)); mgraphics.stroke(); }
		// bar from the centre
		var l = Math.max(-1, Math.min(1, V[f])), w = l * tw / 2, x0 = l >= 0 ? cx : cx + w, ww = Math.abs(w);
		if (ww > 0.5) {
			var glow = mgraphics.pattern_create_linear(0, ty - 3, 0, ty + th + 3);
			glow.add_color_stop_rgba(0, 0.2, 0.9, 0.55, 0); glow.add_color_stop_rgba(0.5, 0.25, 0.95, 0.62, 0.4); glow.add_color_stop_rgba(1, 0.2, 0.9, 0.55, 0);
			mgraphics.set_source(glow); mgraphics.rectangle(x0, ty - 3, ww, th + 6); mgraphics.fill();
			var g = mgraphics.pattern_create_linear(0, ty, 0, ty + th);
			g.add_color_stop_rgba(0, 0.22, 0.78, 0.5, 1); g.add_color_stop_rgba(0.5, 0.62, 1, 0.82, 1); g.add_color_stop_rgba(1, 0.22, 0.78, 0.5, 1);
			mgraphics.set_source(g); mgraphics.rectangle(x0, ty, ww, th); mgraphics.fill();
			mgraphics.set_source_rgba(0, 0.12, 0.09, 0.4); mgraphics.set_line_width(0.7);
			for (var s = x0 + 1.4; s < x0 + ww; s += 2.4) { mgraphics.move_to(s, ty); mgraphics.line_to(s, ty + th); mgraphics.stroke(); }
		}
		// bright cursor
		mgraphics.set_source_rgba(0.85, 1, 0.92, 0.95); mgraphics.set_line_width(1.4);
		mgraphics.move_to(cx + w, ty - 2); mgraphics.line_to(cx + w, ty + th + 2); mgraphics.stroke();
	}
	mgraphics.set_source_rgba(0, 0, 0, 0.85); mgraphics.set_line_width(2); mgraphics.rectangle(1, 1, W - 2, H - 2); mgraphics.stroke();
	mgraphics.set_source_rgba(0.12, 0.3, 0.28, 0.5); mgraphics.set_line_width(1); mgraphics.rectangle(0.5, 0.5, W - 1, H - 1); mgraphics.stroke();
}
function a(c) { V[0] = c; mgraphics.redraw(); }
function b(c) { V[1] = c; mgraphics.redraw(); }
