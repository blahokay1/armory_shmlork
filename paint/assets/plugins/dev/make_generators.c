// Writes the generator presets to paint/assets/materials, from paint:
// .\assets\plugins\dev\run.ps1 -Script assets\plugins\dev\make_generators.c
// Then rebuild to package them. A generator is one group wired to Base Color. A complete material places two of the
// generator groups and a surface group. The Materials tab shows the values of every group.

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

// Complete materials: a base surface, worn along the edges, dirt on top

// a + (b - a) * t, all of them sockets
ui_node_t *blend(ui_node_t *a, int a_socket, ui_node_t *b, int b_socket, int t_socket, float x, float y) {
	ui_node_t *d = math(SUBTRACT, 0, b, b_socket, 0.0, a, a_socket, 0.0, x, y);
	ui_node_t *m = math(MULTIPLY, 0, d, 0, 0.0, in, t_socket, 0.0, x + 180.0, y);
	return math(ADD, 0, m, 0, 0.0, a, a_socket, 0.0, x + 360.0, y);
}

ui_node_t *blend_color(ui_node_t *a, int a_socket, int b_socket, int t_socket, float x, float y) {
	ui_node_t *n = script_material_group_create_node_at(group, "MIX_RGB", x, y);
	link(in, t_socket, n, 0);
	link(a, a_socket, n, 1);
	link(in, b_socket, n, 2);
	return n;
}

char *base_name;
char *worn_name;
char *dirt_name;
int   colors;

void surface_begin(char *material, char *surface, char *base, char *worn, char *dirt) {
	base_name = base;
	worn_name = worn;
	dirt_name = dirt;
	colors    = 0;
	group     = surface;
	script_material_create(material);
	script_material_group_create(surface);
	in  = script_material_group_get_node(surface, "GROUP_INPUT");
	out = script_material_group_get_node(surface, "GROUP_OUTPUT");
	script_material_group_add_output(surface, "RGBA", "Color");
	script_material_group_add_output(surface, "VALUE", "Roughness");
	script_material_group_add_output(surface, "VALUE", "Metallic");
	value(string("%s Mask", worn), 0.0, 1.0, 0.0);
	value(string("%s Mask", dirt), 0.0, 1.0, 0.0);
}

// Base, worn and dirt in this order
void surface_color(float r, float g, float b) {
	char *name = colors == 0 ? base_name : colors == 1 ? worn_name : dirt_name;
	script_material_group_add_input(group, "RGBA", string("%s Color", name), 0.0, 1.0, 0.0);
	script_material_set_color(in, 0, 2 + colors, r, g, b, 1.0);
	colors += 1;
}

void surface_roughness(float base, float worn, float dirt) {
	value(string("%s Roughness", base_name), 0.0, 1.0, base);
	value(string("%s Roughness", worn_name), 0.0, 1.0, worn);
	value(string("%s Roughness", dirt_name), 0.0, 1.0, dirt);
}

// The dirt is never metal
void surface_end(char *worn_generator, char *dirt_generator, float base_metal, float worn_metal, char *file, char *tags) {
	ui_node_t *c = blend_color(in, 2, 3, 0, 300.0, 0.0);
	link(blend_color(c, 0, 4, 1, 500.0, 0.0), 0, out, 0);
	ui_node_t *r = blend(in, 5, in, 6, 0, 300.0, 250.0);
	link(blend(r, 0, in, 7, 1, 860.0, 250.0), 0, out, 1);
	ui_node_t *m     = math(MULTIPLY, 0, in, 0, 0.0, NULL, 0, worn_metal - base_metal, 300.0, 500.0);
	ui_node_t *metal = math(ADD, 0, m, 0, 0.0, NULL, 0, base_metal, 480.0, 500.0);
	ui_node_t *clean = math(SUBTRACT, 0, NULL, 0, 1.0, in, 1, 0.0, 480.0, 700.0);
	link(math(MULTIPLY, 1, metal, 0, 0.0, clean, 0, 0.0, 660.0, 500.0), 0, out, 2);
	out->x = 1500.0;

	ui_node_t *w = script_material_create_group_node_at(worn_generator, 0.0, 0.0);
	ui_node_t *d = script_material_create_group_node_at(dirt_generator, 0.0, 300.0);
	ui_node_t *s = script_material_create_group_node_at(group, 250.0, 600.0);
	ui_node_t *o = script_material_get_node("OUTPUT_MATERIAL_PBR");
	o->x         = 500.0;
	o->y         = 300.0;
	script_material_connect(w, 0, s, 0);
	script_material_connect(d, 0, s, 1);
	script_material_connect(s, 0, o, 0); // Base Color
	script_material_connect(s, 1, o, 3); // Roughness
	script_material_connect(s, 2, o, 4); // Metallic
	script_material_update();
	if (script_export_preset(string("%s\\%s", dir, file), "layer", tags)) {
		printf("  ok   %s", file);
	}
	else {
		printf("  FAIL %s", file);
	}
}

void worn_painted_metal() {
	surface_begin("Worn Painted Metal", "Painted Metal", "Paint", "Metal", "Dirt");
	surface_color(0.10, 0.22, 0.35);
	surface_color(0.56, 0.55, 0.53);
	surface_color(0.06, 0.045, 0.03);
	surface_roughness(0.45, 0.30, 0.90);
	surface_end("Edge Wear", "Cavity Dirt", 0.0, 1.0, "worn_painted_metal.arm", "material,metal,paint,worn");
}

void aged_bronze() {
	surface_begin("Aged Bronze", "Bronze", "Bronze", "Polished", "Patina");
	surface_color(0.42, 0.26, 0.10);
	surface_color(0.72, 0.48, 0.22);
	surface_color(0.13, 0.36, 0.29);
	surface_roughness(0.45, 0.20, 0.85);
	surface_end("Curvature Wear", "Cavity Dirt", 1.0, 1.0, "aged_bronze.arm", "material,metal,bronze,aged");
}

void grimy_plastic() {
	surface_begin("Grimy Plastic", "Plastic", "Plastic", "Rubbed", "Grime");
	surface_color(0.55, 0.08, 0.05);
	surface_color(0.70, 0.22, 0.17);
	surface_color(0.07, 0.06, 0.05);
	surface_roughness(0.40, 0.25, 0.90);
	surface_end("Curvature Wear", "AO Grunge", 0.0, 0.0, "grimy_plastic.arm", "material,plastic,grime,worn");
}

void main() {
	iron_create_directory(dir);
	curvature_wear();
	edge_wear();
	cavity_dirt();
	ao_grunge();
	worn_painted_metal(); // These place the groups of the generators above
	aged_bronze();
	grimy_plastic();
	printf("[done]");
}
