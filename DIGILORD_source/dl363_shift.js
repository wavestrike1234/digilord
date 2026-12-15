// dl208_shift.js - SEQUENCE SHIFT strip for the piano roll.
// Drag the handle left (earlier) or right (later): every 5 px is one step and the sequence moves live.
// Let go and the handle springs back to the centre. A plain click on the left/right arrow moves one step.
// Output: the step change (e.g. 1 or -1), meant for [prepend rollshift].
mgraphics.init();
mgraphics.relative_coords = 0;
mgraphics.autofill = 0;
inlets = 1;
outlets = 1;

var PX = 5, MAXS = 32;
var X0 = 0, OFF = 0, DRAG = 0, MOVED = 0;

function paint() {
	var w = mgraphics.size[0], h = mgraphics.size[1], cx = w / 2, i;
	// track
	mgraphics.set_source_rgba(0.95, 0.92, 0.81, 1);
	mgraphics.rectangle(0.5, 0.5, w - 1, h - 1); mgraphics.fill();
	mgraphics.set_source_rgba(0.45, 0.44, 0.42, 1);
	mgraphics.set_line_width(1);
	mgraphics.rectangle(0.5, 0.5, w - 1, h - 1); mgraphics.stroke();
	// step ticks
	for (i = -MAXS; i <= MAXS; i++) {
		var x = cx + i * PX;
		if (x < 12 || x > w - 12) continue;
		mgraphics.set_source_rgba(0.3, 0.28, 0.25, i == 0 ? 0.9 : (i % 4 == 0 ? 0.45 : 0.18));
		var t = i == 0 ? 7 : (i % 4 == 0 ? 4 : 2);
		mgraphics.move_to(Math.round(x) + 0.5, h - 2 - t); mgraphics.line_to(Math.round(x) + 0.5, h - 2); mgraphics.stroke();
	}
	// arrows
	mgraphics.set_source_rgba(0.12, 0.12, 0.12, 0.85);
	mgraphics.move_to(3, h / 2); mgraphics.line_to(9, h / 2 - 4); mgraphics.line_to(9, h / 2 + 4); mgraphics.close_path(); mgraphics.fill();
	mgraphics.move_to(w - 3, h / 2); mgraphics.line_to(w - 9, h / 2 - 4); mgraphics.line_to(w - 9, h / 2 + 4); mgraphics.close_path(); mgraphics.fill();
	// handle
	var hx = Math.max(12, Math.min(w - 12, cx + OFF * PX));
	mgraphics.set_source_rgba(DRAG ? 0.91 : 0.3, DRAG ? 0.38 : 0.28, DRAG ? 0.2 : 0.25, 1);
	mgraphics.rectangle(hx - 3, 3, 6, h - 6); mgraphics.fill();
	// readout while dragging
	if (DRAG && OFF != 0) {
		mgraphics.select_font_face("Arial Bold");
		mgraphics.set_font_size(7.5);
		var s = (OFF > 0 ? "+" : "") + OFF, m = mgraphics.text_measure(s);
		var tx = OFF > 0 ? hx - m[0] - 5 : hx + 5;
		mgraphics.set_source_rgba(0.12, 0.12, 0.12, 1);
		mgraphics.move_to(tx, h / 2 + 3); mgraphics.show_text(s);
	}
}

function onclick(x, y) { X0 = x; OFF = 0; DRAG = 1; MOVED = 0; mgraphics.redraw(); }
function ondrag(x, y, but) {
	if (!but) {               // released
		if (!MOVED) {
			var w = mgraphics.size[0];
			if (X0 < w / 2 - 10) outlet(0, -1);
			else if (X0 > w / 2 + 10) outlet(0, 1);
		}
		DRAG = 0; OFF = 0; mgraphics.redraw();
		return;
	}
	var s = Math.max(-MAXS, Math.min(MAXS, Math.round((x - X0) / PX)));
	if (s != OFF) { outlet(0, s - OFF); OFF = s; MOVED = 1; mgraphics.redraw(); }
}
