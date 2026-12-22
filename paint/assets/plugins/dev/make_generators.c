// Writes the generator presets to paint/assets/materials, from paint:
// .\assets\plugins\dev\run.ps1 -Script assets\plugins\dev\make_generators.c
// Then rebuild to package them. Each preset is one group wired to Base Color, so the Materials tab shows its values.

char      *dir = "..\\..\\assets\\materials"; // Runs in build/out
char      *group;
ui_node_t *in;
ui_node_t *out;

int ADD      = 0; // Operations of the Math node
int SUBTRACT = 1;
int MULTIPLY = 2;
int POWER    = 4;
int MAXIMUM  = 11;

void begin(char *name) {
	group = name;
	script_material_create(name);
	script_material_group_create(name);
	in  = script_material_group_get_node(name, "GROUP_INPUT");
	out = script_material_group_get_node(name, "GROUP_OUTPUT");
	script_material_group_add_output(name, "VALUE", "Mask");
}

// Group inputs in order, their index is the socket to link from
void value(char *name, float min, float max, float def) {
	script_material_group_add_input(group, "VALUE", name, min, max, def);
}

void link(ui_node_t *from, int from_socket, ui_node_t *to, int to_socket) {
	script_material_group_connect(group, from, from_socket, to, to_socket);
}

// a op b, a missing node is replaced by the constant
ui_node_t *math(int op, int clamp, ui_node_t *a, int a_socket, float a_const, ui_node_t *b, int b_socket, float b_const, float x, float y) {
	ui_node_t *n = script_material_group_create_node_at(group, "MATH", x, y);
	script_material_set_button(n, 0, op);
	script_material_set_button(n, 1, clamp);
	script_material_set_float(n, 1, 0, a_const);
	script_material_set_float(n, 1, 1, b_const);
	if (a != NULL) {
		link(a, a_socket, n, 0);
	}
	if (b != NULL) {
		link(b, b_socket, n, 1);
	}
	return n;
}

// The bake reads Radius straight from the group input, maths in between would be ignored.
// It returns curvature ^ (0.5 / radius), which washes out wide radii. The power takes that back, so Radius only
// sets the width. Flat areas stay below 0.09.
ui_node_t *curvature(int convex, int radius_socket, float x, float y) {
	ui_node_t *n = script_material_group_create_node_at(group, "BAKE_CURVATURE", x, y);
	script_material_set_button(n, 0, convex);
	script_material_set_float(n, 1, 0, 0.5); // Strength, no gain before the power
	link(in, radius_socket, n, 1);
	ui_node_t *p = math(POWER, 0, n, 0, 0.0, in, radius_socket, 1.0, x + 180.0, y);
	return math(MULTIPLY, 1, p, 0, 0.0, NULL, 0, 2.0, x + 360.0, y);
}

ui_node_t *occlusion(int radius_socket, float x, float y) {
	ui_node_t *n = script_material_group_create_node_at(group, "BAKE_OCCLUSION", x, y);
	link(in, radius_socket, n, 1);
	return n;
}

// Noise over the bounds of the model, no uv seams, stretched to 0 to 1. scale_socket -1 takes the constant.
ui_node_t *noise(int scale_socket, float scale, float x, float y) {
	ui_node_t *n = script_material_group_create_node_at(group, "TEX_NOISE", x, y);
	script_material_set_float(n, 1, 1, scale);
	script_material_set_float(n, 1, 2, 4.0); // Detail
	script_material_set_button(n, 2, 1);     // Normalize
	if (scale_socket >= 0) {
		link(in, scale_socket, n, 1);
	}
	ui_node_t *d = math(SUBTRACT, 0, n, 0, 0.0, NULL, 0, 0.3, x + 180.0, y);
	return math(MULTIPLY, 1, d, 0, 0.0, NULL, 0, 2.5, x + 360.0, y);
}

// a + (b - a) * t
ui_node_t *mix(float a, ui_node_t *b, int t_socket, float x, float y) {
	ui_node_t *d = math(SUBTRACT, 0, b, 0, 0.0, NULL, 0, a, x, y);
	ui_node_t *m = math(MULTIPLY, 0, d, 0, 0.0, in, t_socket, 0.0, x + 180.0, y);
	return math(ADD, 0, m, 0, 0.0, NULL, 0, a, x + 360.0, y);
}

// clamp((n - black) * (1 + 4 * contrast))
ui_node_t *levels(ui_node_t *n, float black, int contrast_socket, float x, float y) {
	ui_node_t *c    = math(MULTIPLY, 0, in, contrast_socket, 0.0, NULL, 0, 4.0, x, y + 200.0);
	ui_node_t *gain = math(ADD, 0, c, 0, 0.0, NULL, 0, 1.0, x + 180.0, y + 200.0);
	ui_node_t *d    = math(SUBTRACT, 0, n, 0, 0.0, NULL, 0, black, x, y);
	return math(MULTIPLY, 1, d, 0, 0.0, gain, 0, 0.0, x + 360.0, y);
}

// Amount is always the first value
void end(ui_node_t *mask, char *file, char *tags) {
	ui_node_t *m = math(MULTIPLY, 1, mask, 0, 0.0, in, 0, 0.0, 1700.0, 200.0);
	link(m, 0, out, 0);
	out->x       = 1900.0;
	ui_node_t *g = script_material_create_group_node_at(group, 100.0, 200.0);
	script_material_connect(g, 0, script_material_get_node("OUTPUT_MATERIAL_PBR"), 0);
	script_material_update();
	if (script_export_preset(string("%s\\%s", dir, file), "mask", tags)) {
		printf("  ok   %s", file);
	}
	else {
		printf("  FAIL %s", file);
	}
}

void curvature_wear() {
	begin("Curvature Wear");
	value("Amount", 0.0, 1.0, 1.0);
	value("Radius", 0.2, 6.0, 4.0);
	value("Contrast", 0.0, 1.0, 0.3);
	end(levels(curvature(1, 1, 250.0, 100.0), 0.09, 2, 800.0, 100.0), "curvature_wear.arm", "generator,wear,curvature");
}

void edge_wear() {
	begin("Edge Wear");
	value("Amount", 0.0, 1.0, 1.0);
	value("Radius", 0.2, 6.0, 2.0);
	value("Breakup", 0.0, 1.0, 0.6);
	value("Breakup Scale", 1.0, 40.0, 12.0);
	// The edge has to beat this limit. Strong noise lifts it above 1 and chips the edge away, flat areas never pass.
	ui_node_t *n     = math(MULTIPLY, 0, noise(3, 12.0, 250.0, 400.0), 0, 0.0, NULL, 0, 2.5, 800.0, 400.0);
	ui_node_t *limit = math(MAXIMUM, 0, mix(0.09, n, 2, 250.0, 600.0), 0, 0.0, NULL, 0, 0.09, 800.0, 600.0);
	ui_node_t *d     = math(SUBTRACT, 0, curvature(1, 1, 250.0, 100.0), 0, 0.0, limit, 0, 0.0, 980.0, 100.0);
	end(math(MULTIPLY, 1, d, 0, 0.0, NULL, 0, 6.0, 1160.0, 100.0), "edge_wear.arm", "generator,wear,edge");
}

void cavity_dirt() {
	begin("Cavity Dirt");
	value("Amount", 0.0, 1.0, 1.0);
	value("Radius", 0.2, 6.0, 3.0);
	value("Contrast", 0.0, 1.0, 0.3);
	value("Breakup", 0.0, 1.0, 0.4);
	ui_node_t *cavity = math(SUBTRACT, 0, curvature(0, 1, 250.0, 0.0), 0, 0.0, curvature(1, 1, 250.0, 200.0), 0, 0.0, 800.0, 100.0);
	ui_node_t *dirt   = levels(cavity, 0.04, 2, 980.0, 0.0);
	ui_node_t *spots  = mix(1.0, noise(-1, 8.0, 250.0, 500.0), 3, 800.0, 500.0);
	end(math(MULTIPLY, 0, dirt, 0, 0.0, spots, 0, 0.0, 1520.0, 200.0), "cavity_dirt.arm", "generator,dirt,cavity");
}

void ao_grunge() {
	begin("AO Grunge");
	value("Amount", 0.0, 1.0, 1.0);
	value("Radius", 0.02, 0.5, 0.1);
	value("Contrast", 0.0, 1.0, 0.3);
	value("Breakup", 0.0, 1.0, 0.5);
	value("Breakup Scale", 1.0, 40.0, 6.0);
	ui_node_t *covered = math(SUBTRACT, 0, NULL, 0, 1.0, occlusion(1, 250.0, 100.0), 0, 0.0, 430.0, 100.0);
	ui_node_t *grime   = levels(covered, 0.04, 2, 980.0, 0.0);
	ui_node_t *spots   = mix(1.0, noise(4, 6.0, 250.0, 500.0), 3, 800.0, 500.0);
	end(math(MULTIPLY, 0, grime, 0, 0.0, spots, 0, 0.0, 1520.0, 200.0), "ao_grunge.arm", "generator,dirt,ao,grunge");
}

void main() {
	iron_create_directory(dir);
	curvature_wear();
	edge_wear();
	cavity_dirt();
	ao_grunge();
	printf("[done]");
}
