// dl208_jswitch.js - JUNO style 2-position black slide switch.
// Click to flip. Drives a hidden live.tab; values from it come back in and only redraw.
// jsarguments: top_index bottom_index   (parameter index sent for each position; default 0 1)
mgraphics.init();
mgraphics.relative_coords = 0;
mgraphics.autofill = 0;
inlets = 1;
outlets = 1;

var TOPI = jsarguments.length > 1 ? jsarguments[1] : 0;
var BOTI = jsarguments.length > 2 ? jsarguments[2] : 1;
var POS = 0;   // 0 = top, 1 = bottom

function paint() {
	var w = mgraphics.size[0], h = mgraphics.size[1];
	// bezel and slot
	mgraphics.set_source_rgba(0.38, 0.38, 0.4, 1);
	mgraphics.rectangle(0.5, 0.5, w - 1, h - 1); mgraphics.fill();
	mgraphics.set_source_rgba(0.02, 0.02, 0.025, 1);
	mgraphics.rectangle(2, 2, w - 4, h - 4); mgraphics.fill();
	// lever
	var lh = (h - 4) * 0.55, ly = POS ? h - 2 - lh : 2;
	var g = mgraphics.pattern_create_linear(0, ly, 0, ly + lh);
	g.add_color_stop_rgba(0, 0.3, 0.3, 0.32, 1);
	g.add_color_stop_rgba(0.5, 0.12, 0.12, 0.13, 1);
	g.add_color_stop_rgba(1, 0.05, 0.05, 0.055, 1);
	mgraphics.set_source(g);
	mgraphics.rectangle(2.5, ly, w - 5, lh); mgraphics.fill();
	mgraphics.set_source_rgba(1, 1, 1, 0.22);
	mgraphics.set_line_width(0.8);
	for (var i = 1; i < 4; i++) {
		var yy = ly + lh * i / 4;
		mgraphics.move_to(3.5, yy); mgraphics.line_to(w - 3.5, yy); mgraphics.stroke();
	}
}

function onclick(x, y) { POS = POS ? 0 : 1; mgraphics.redraw(); outlet(0, POS ? BOTI : TOPI); }
function msg_int(v) { POS = (v == BOTI) ? 1 : 0; mgraphics.redraw(); }
function msg_float(v) { msg_int(Math.round(v)); }
function set(v) { msg_int(Math.round(v)); }
function bang() { outlet(0, POS ? BOTI : TOPI); }
