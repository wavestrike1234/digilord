// dl208_jpanel.js - JUNO panel art (display only): red section bars with white titles, red strips along the
// bottom, and thin grey dividers between sections. Drawn here so sizes are exact.
// jsarguments: x w title x w title ...   (title "-" = no bar; a divider follows every section but the last)
mgraphics.init();
mgraphics.relative_coords = 0;
mgraphics.autofill = 0;
inlets = 1;
outlets = 0;

var SEC = [];
for (var a = 1; a + 2 < jsarguments.length + 0; a += 3)
	SEC.push([Number(jsarguments[a]), Number(jsarguments[a + 1]), String(jsarguments[a + 2])]);

var BAR_Y = 2, BAR_H = 13, STRIP_Y = 133, STRIP_H = 3;

function paint() {
	var h = mgraphics.size[1], i;
	mgraphics.select_font_face("Arial Bold");
	mgraphics.set_font_size(9);
	for (i = 0; i < SEC.length; i++) {
		var x = SEC[i][0], w = SEC[i][1], t = SEC[i][2];
		if (t != "-") {
			mgraphics.set_source_rgba(0.84, 0.11, 0.13, 1);
			mgraphics.rectangle(x, BAR_Y, w, BAR_H); mgraphics.fill();
			mgraphics.rectangle(x, STRIP_Y, w, STRIP_H); mgraphics.fill();
			var m = mgraphics.text_measure(t);
			mgraphics.set_source_rgba(1, 1, 1, 1);
			mgraphics.move_to(x + (w - m[0]) / 2, BAR_Y + BAR_H / 2 + m[1] / 2 - 2.5);
			mgraphics.show_text(t);
		}
		if (i < SEC.length - 1) {
			mgraphics.set_source_rgba(0.72, 0.72, 0.74, 1);
			mgraphics.rectangle(x + w, BAR_Y, 1, STRIP_Y + STRIP_H + 4 - BAR_Y); mgraphics.fill();
		}
	}
}
function bang() { mgraphics.redraw(); }
