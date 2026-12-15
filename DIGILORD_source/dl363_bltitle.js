// dl208_bltitle.js - "Bass Line" title drawn as geometric Bauhaus-style monoline lettering
// (circles, half circles and straight strokes with round ends), so it looks the same on every machine.
// jsarguments: r g b   (ink colour)
mgraphics.init();
mgraphics.relative_coords = 0;
mgraphics.autofill = 0;
inlets = 1;
outlets = 0;

var R = jsarguments.length > 1 ? jsarguments[1] : 0.07;
var G = jsarguments.length > 2 ? jsarguments[2] : 0.07;
var Bc = jsarguments.length > 3 ? jsarguments[3] : 0.08;
var PI = Math.PI;
// glyphs in cap-height units, baseline y = 0, up is negative.
// ['L', x1, y1, x2, y2] = line, ['A', cx, cy, r, a0, a1, dir] = arc (dir 1 clockwise, -1 counter-clockwise)
var GL = {
	"B": [0.62, [["L", 0, -1, 0, 0], ["L", 0, -1, 0.37, -1], ["A", 0.37, -0.75, 0.25, -PI / 2, PI / 2, 1], ["L", 0.37, -0.5, 0, -0.5],
		["L", 0.37, -0.5, 0.37, -0.5], ["A", 0.37, -0.25, 0.25, -PI / 2, PI / 2, 1], ["L", 0.37, 0, 0, 0]]],
	"a": [0.62, [["A", 0.31, -0.31, 0.31, 0, 2 * PI, 1], ["L", 0.62, -0.62, 0.62, 0]]],
	"s": [0.42, [["A", 0.21, -0.465, 0.155, -PI / 4, -1.5 * PI, -1], ["A", 0.21, -0.155, 0.155, -PI / 2, 0.75 * PI, 1]]],
	"L": [0.48, [["L", 0, -1, 0, 0], ["L", 0, 0, 0.48, 0]]],
	"i": [0.0, [["L", 0, -0.62, 0, 0], ["L", 0, -0.86, 0, -0.85]]],
	"n": [0.56, [["L", 0, -0.62, 0, 0], ["A", 0.28, -0.34, 0.28, PI, 2 * PI, 1], ["L", 0.56, -0.34, 0.56, 0]]],
	"e": [0.62, [["L", 0, -0.31, 0.62, -0.31], ["A", 0.31, -0.31, 0.31, 0, -1.75 * PI, -1]]],
	" ": [0.3, []]
};
var TEXT = "Bass Line", GAP = 0.16, SW = 0.17;

function textwidth() {
	var w = 0, i;
	for (i = 0; i < TEXT.length; i++) w += (GL[TEXT[i]] ? GL[TEXT[i]][0] : 0.5) + (i < TEXT.length - 1 ? GAP : 0);
	return w;
}

function paint() {
	var W = mgraphics.size[0], H = mgraphics.size[1];
	var cap = Math.min(H * 0.78, (W - 8) / (textwidth() + SW));
	var x = (W - textwidth() * cap) / 2, base = H / 2 + cap / 2, i, k;
	mgraphics.set_source_rgba(R, G, Bc, 1);
	mgraphics.set_line_width(SW * cap);
	mgraphics.set_line_cap("round");
	mgraphics.set_line_join("round");
	for (i = 0; i < TEXT.length; i++) {
		var g = GL[TEXT[i]];
		if (!g) continue;
		for (k = 0; k < g[1].length; k++) {
			var o = g[1][k];
			if (o[0] == "L") {
				mgraphics.move_to(x + o[1] * cap, base + o[2] * cap);
				mgraphics.line_to(x + o[3] * cap + (o[1] == o[3] && o[2] == o[4] ? 0.01 : 0), base + o[4] * cap);
				mgraphics.stroke();
			} else {
				var cx = x + o[1] * cap, cy = base + o[2] * cap, r = o[3] * cap;
				mgraphics.move_to(cx + Math.cos(o[4]) * r, cy + Math.sin(o[4]) * r);
				if (o[6] > 0) mgraphics.arc(cx, cy, r, o[4], o[5]);
				else mgraphics.arc_negative(cx, cy, r, o[4], o[5]);
				mgraphics.stroke();
			}
		}
		x += (g[0] + GAP) * cap;
	}
}
function bang() { mgraphics.redraw(); }
