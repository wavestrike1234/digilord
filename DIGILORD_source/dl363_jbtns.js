// dl208_jbtns.js - JUNO style push buttons with red LEDs above them.
// jsarguments: mode b1 b2 ...
//   mode "radio": one of N lit, outputs the index; "toggle": single button, outputs 0/1
//   each button: c = cream with LED, o = orange with LED, C = cream without LED, O = orange without LED
// Values from the hidden parameter object come back in and only redraw (no output).
mgraphics.init();
mgraphics.relative_coords = 0;
mgraphics.autofill = 0;
inlets = 1;
outlets = 1;

var MODE = jsarguments.length > 1 ? String(jsarguments[1]) : "radio";
var BT = [];
for (var a = 2; a < jsarguments.length; a++) BT.push(String(jsarguments[a]));
if (!BT.length) BT = ["c"];
var NB = BT.length, SEL = 0, PRESS = -1;
var REL = new Task(function () { PRESS = -1; mgraphics.redraw(); }, this);

function paint() {
	var w = mgraphics.size[0], h = mgraphics.size[1], bw = w / NB, i;
	var ledy = 4, by = 10, bh = h - by - 1;
	for (i = 0; i < NB; i++) {
		var t = BT[i], x = i * bw, lit = (MODE == "toggle") ? SEL == 1 : SEL == i;
		var orange = (t == "o" || t == "O"), led = (t == "c" || t == "o");
		if (led) {
			var lx = x + bw / 2;
			if (lit) {
				var g = mgraphics.pattern_create_radial(lx, ledy, 0, lx, ledy, 6);
				g.add_color_stop_rgba(0, 1, 0.2, 0.15, 0.6);
				g.add_color_stop_rgba(1, 1, 0.2, 0.15, 0);
				mgraphics.set_source(g); mgraphics.rectangle(lx - 6, ledy - 6, 12, 12); mgraphics.fill();
				mgraphics.set_source_rgba(1, 0.25, 0.18, 1);
			} else {
				mgraphics.set_source_rgba(0.32, 0.04, 0.04, 1);
			}
			mgraphics.arc(lx, ledy, 2.1, 0, Math.PI * 2); mgraphics.fill();
		}
		// key cap
		var bx = x + 1, bww = bw - 2, dn = (PRESS == i) ? 1 : 0;
		mgraphics.set_source_rgba(0, 0, 0, 0.55);
		mgraphics.rectangle(bx + 0.6, by + 1.2, bww, bh - 1); mgraphics.fill();
		if (orange) mgraphics.set_source_rgba(1.0, 0.62, 0.16, 1); else mgraphics.set_source_rgba(0.93, 0.91, 0.85, 1);
		mgraphics.rectangle(bx, by + dn, bww, bh - 1); mgraphics.fill();
		mgraphics.set_source_rgba(1, 1, 1, 0.45);
		mgraphics.rectangle(bx, by + dn, bww, 1.2); mgraphics.fill();
		mgraphics.set_source_rgba(0, 0, 0, 0.25);
		mgraphics.rectangle(bx, by + dn + bh - 2.2, bww, 1.2); mgraphics.fill();
	}
}

function hit(x) { return Math.max(0, Math.min(NB - 1, Math.floor(x / (mgraphics.size[0] / NB)))); }
function onclick(x, y) {
	var i = hit(x);
	PRESS = i;
	if (MODE == "toggle") { SEL = SEL ? 0 : 1; outlet(0, SEL); }
	else if (i != SEL) { SEL = i; outlet(0, SEL); }
	mgraphics.redraw();
	REL.cancel(); REL.schedule(110);
}

function msg_int(v) { SEL = (MODE == "toggle") ? (v ? 1 : 0) : Math.max(0, Math.min(NB - 1, v)); mgraphics.redraw(); }
function msg_float(v) { msg_int(Math.round(v)); }
function set(v) { msg_int(Math.round(v)); }
function bang() { outlet(0, SEL); }
