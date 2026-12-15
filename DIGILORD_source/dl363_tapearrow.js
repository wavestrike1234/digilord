// TAPE section hint: one arrow pointing down at the centre of the cassette, "VARISPEED / TAPE STOP" to its right
// (drag the cassette down to slow / stop the tape). jsarguments[1] = arrow x in this box (the cassette's centre).
mgraphics.init();
mgraphics.relative_coords = 0;
mgraphics.autofill = 0;
var AX = jsarguments.length > 1 ? Number(jsarguments[1]) : 46;
function paint() {
	var h = box.rect[3] - box.rect[1], x = AX;
	mgraphics.set_source_rgba(0.16, 0.15, 0.14, 1.0);
	mgraphics.set_line_width(1.2);
	mgraphics.move_to(x, 2); mgraphics.line_to(x, h - 4); mgraphics.stroke();
	mgraphics.move_to(x - 3.2, h - 5.5); mgraphics.line_to(x, h - 0.5); mgraphics.line_to(x + 3.2, h - 5.5);
	mgraphics.close_path(); mgraphics.fill();
	mgraphics.select_font_face("Arial Bold");
	mgraphics.set_font_size(7.5);
	mgraphics.move_to(x + 7, h * 0.5 + 1);
	mgraphics.show_text("VARISPEED / TAPE STOP");
}
