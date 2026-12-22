// Generators inside material graphs, preset delivery and the complete materials, run with run.ps1 on grooves.obj.
// grooves.obj is a strip along u: raised corners at .25 .35 .67 .73, creases at .27 .33 .65 .75, flat between.

int   phase        = 0;
int   checks       = 0;
int   failures     = 0;
int   export_count = 0;
char *export_name  = NULL;

// Exports are read on a grid, every other column is enough for the 13 texel wide corners
int grid_w = 1024;
int grid_h = 48;

slot_material_t *graph;
ui_node_t       *link;
slot_layer_t    *fill;

void check(int ok, char *name) {
	checks += 1;
	if (ok) {
		printf("  ok   %s", name);
	}
	else {
		failures += 1;
		printf("  FAIL %s", name);
	}
}

// Red channel of the exported base color, rows from 20% to 80%
f32_array_t *grab() {
	if (export_name != NULL) {
		script_texture_delete(export_name);
	}
	export_count += 1;
	char *dir = string("test_out\\e%d", export_count); // Windows names a texture after the last backslash
	iron_create_directory(dir);
	export_texture_run(dir, false);
	any_array_t *files = file_read_directory(dir);
	for (int i = 0; files != NULL && i < files->length; ++i) {
		char *name = files->buffer[i];
		if (ends_with(name, "_base.png")) {
			script_import_asset(string("%s\\%s", dir, name), false);
			gpu_texture_t *tex = script_get_texture(name);
			buffer_t      *b   = script_get_texture_pixels(tex);
			f32_array_t   *r   = f32_array_create(grid_w * grid_h);
			for (int y = 0; y < grid_h; ++y) {
				int row = tex->height * (0.2 + 0.6 * y / grid_h);
				for (int x = 0; x < grid_w; ++x) {
					int col                   = tex->width * x / grid_w;
					r->buffer[y * grid_w + x] = buffer_get_u8(b, (row * tex->width + col) * 4);
				}
			}
			export_name = name;
			return r;
		}
	}
	check(0, "export");
	return f32_array_create(grid_w * grid_h);
}

float at(f32_array_t *r, float u) {
	int   c = u * grid_w;
	float s = 0.0;
	for (int y = 0; y < grid_h; ++y) {
		for (int x = c - 3; x <= c + 3; ++x) {
			s += r->buffer[y * grid_w + x];
		}
	}
	return s / (grid_h * 7);
}

void report(char *name, f32_array_t *r) {
	printf("%s: .25 %.0f  .27 %.0f  .30 %.0f  .50 %.0f  .65 %.0f  .67 %.0f  .70 %.0f", name, at(r, 0.25), at(r, 0.27), at(r, 0.30), at(r, 0.50), at(r, 0.65),
	       at(r, 0.67), at(r, 0.70));
}

ui_node_t *group_node(char *name) {
	context_t        *c      = script_get_context();
	slot_material_t  *m      = c->material;
	ui_node_canvas_t *canvas = m->canvas;
	any_array_t      *nodes  = canvas->nodes;
	for (int i = 0; i < nodes->length; ++i) {
		ui_node_t *n = nodes->buffer[i];
		if (string_equals(n->type, "GROUP") && string_equals(n->name, name)) {
			return n;
		}
	}
	return NULL;
}

// The imported preset becomes the current material
void import_preset(char *file) {
	script_import_asset(string("..\\..\\assets\\materials\\%s", file), false);
}

void test_reuse_same() {
	check(script_material_group_get_node("Edge Wear", "GROUP_INPUT") != NULL, "import: group is there");
	check(script_material_group_get_node("Edge Wear.001", "GROUP_INPUT") == NULL, "import: same group is reused");
	script_material_group_create_node_at("Edge Wear", "VALUE", 0.0, 0.0);
	import_preset("edge_wear.arm");
}

void test_reuse_edited() {
	check(script_material_group_get_node("Edge Wear.001", "GROUP_INPUT") != NULL, "import: edited group is kept, a copy is added");
	check(script_material_group_get_node("Edge Wear", "VALUE") != NULL, "import: edited group is untouched");
	check(script_material_group_get_node("Edge Wear.001", "VALUE") == NULL, "import: the copy is the original");
	import_preset("edge_wear.arm");
}

// A group with a text value, its characters are stored in place of numbers
void test_reuse_copy() {
	check(script_material_group_get_node("Edge Wear.002", "GROUP_INPUT") == NULL, "import: the copy is reused too");
	check(group_node("Edge Wear.001") != NULL, "import: the material uses the copy");

	script_material_create("Text");
	script_material_group_create("Text Group");
	script_material_group_add_output("Text Group", "VALUE", "Mask");
	ui_node_t *t = script_material_group_create_node_at("Text Group", "TEX_TEXT", 0.0, 0.0);
	check(t != NULL, "import: text node");
	if (t != NULL) {
		script_material_set_text(t, 0, "Some words");
	}
	ui_node_t *n = script_material_create_group_node_at("Text Group", 0.0, 0.0);
	script_material_connect(n, 0, script_material_get_node("OUTPUT_MATERIAL_PBR"), 0);
	script_export_preset("test_out\\text.arm", "mask", "generator,test");
	script_material_add_preset("test_out\\text.arm");
	check(script_material_group_get_node("Text Group.001", "GROUP_INPUT") == NULL, "import: group with text is reused");
	if (t != NULL) {
		script_material_set_text(t, 0, "Other words");
	}
	script_material_add_preset("test_out\\text.arm");
	check(script_material_group_get_node("Text Group.001", "GROUP_INPUT") != NULL, "import: other text is another group");
}

// Every import of a cut off file is refused, decoding one would read past its end
void test_damaged() {
	context_t       *c = script_get_context();
	slot_material_t *m = c->material;
	buffer_t        *b = script_load_blob("..\\..\\assets\\materials\\edge_wear.arm");
	for (int i = 0; i < 40; ++i) {
		int length = i < 20 ? i * 37 + 1 : b->length * (i - 19) / 21;
		iron_file_save_bytes("test_out\\cut.arm", b, length);
		script_import_asset("test_out\\cut.arm", false);
		script_material_add_preset("test_out\\cut.arm");
	}
	check(c->material == m, "damaged: 40 cut off files are refused");
	import_preset("edge_wear.arm");
	check(c->material != m, "damaged: the whole file is imported");
}

// Files to add: a tagged preset without a group, an ordinary material, a damaged preset, an open group
void write_presets() {
	script_material_create("Plain");
	script_export_preset("test_out\\no_group.arm", "mask", "generator,test");
	script_export_preset("test_out\\plain.arm", "layer", "test");
	buffer_t *b = script_load_blob("..\\..\\assets\\materials\\edge_wear.arm");
	iron_file_save_bytes("test_out\\damaged.arm", b, 200);
}

int nodes_in(slot_material_t *m) {
	ui_node_canvas_t *canvas = m->canvas;
	any_array_t      *nodes  = canvas->nodes;
	return nodes->length;
}

// Materials are Default, Plain and Graph here, nothing was imported yet
void test_add() {
	write_presets();
	script_material_create("Graph");
	context_t *c = script_get_context();
	graph        = c->material;
	int before   = nodes_in(graph);
	ui_node_t *n = script_material_add_preset("..\\..\\assets\\materials\\edge_wear.arm");
	check(n != NULL && string_equals(n->type, "GROUP") && string_equals(n->name, "Edge Wear"), "add: generator is a group node");
	check(n != NULL && n->inputs->length == 4 && n->outputs->length == 1, "add: group node has its values");
	check(c->material == graph && script_get_material("Edge Wear") == NULL, "add: no material is created");
	check(nodes_in(graph) == before + 1, "add: node is in the edited graph");
	script_material_add_preset("..\\..\\assets\\materials\\edge_wear.arm");
	check(script_material_group_get_node("Edge Wear.001", "GROUP_INPUT") == NULL, "add: twice shares the group");
	check(script_material_add_preset("test_out\\no_group.arm") == NULL, "add: preset without a group is refused");
	check(script_material_add_preset("test_out\\damaged.arm") == NULL, "add: damaged file is refused");
	check(script_material_add_preset("test_out\\missing.arm") == NULL, "add: missing file is refused");
	check(nodes_in(graph) == before + 2 && c->material == graph, "add: refusals change nothing");
	link = script_material_add_preset("test_out\\plain.arm");
	check(link != NULL && string_equals(link->type, "MATERIAL"), "add: other presets are a material node");
	check(nodes_in(graph) == before + 3, "add: material node is in the edited graph");
}

void test_add_result() {
	context_t *c = script_get_context();
	check(c->material == graph, "add: the edited material stays selected");
	ui_node_button_t *but   = link->buttons->buffer[0];
	f32_array_t      *value = but->default_value;
	check(value->buffer[0] == 3.0, "add: material node points at the import");
}

// A tuned value of the preset is kept, not the default of its group
void test_add_values() {
	script_material_set_float(script_material_get_node("GROUP"), 1, 0, 0.25);
	script_export_preset("test_out\\tuned.arm", "mask", "generator,test");
	script_material_create("Tuned");
	ui_node_t *n = script_material_add_preset("test_out\\tuned.arm");
	check(n == NULL, "add: a group that is not wired to the output is refused");
	script_material_set(graph);
	script_material_connect(script_material_get_node("GROUP"), 0, script_material_get_node("OUTPUT_MATERIAL_PBR"), 0);
	script_export_preset("test_out\\tuned.arm", "mask", "generator,test");
	script_material_set(script_get_material("Tuned"));
	n = script_material_add_preset("test_out\\tuned.arm");
	check(n != NULL, "add: tuned preset");
	if (n != NULL) {
		ui_node_socket_t *s = n->inputs->buffer[0];
		f32_array_t      *v = s->default_value;
		check(v->buffer[0] == 0.25, "add: values come from the preset");
	}
}

int near(float a, float b, float range) {
	return a > b - range && a < b + range;
}

// Gray colors instead of the real ones, the export is read from the red channel only
void test_material(char *name, char *surface, float sheltered) {
	ui_node_t *s = group_node(surface);
	check(s != NULL && s->inputs->length == 8 && s->outputs->length == 3, string("%s: surface group", name));
	if (s == NULL) {
		return;
	}
	script_material_set_color(s, 1, 2, 0.5, 0.5, 0.5, 1.0);
	script_material_set_color(s, 1, 3, 1.0, 1.0, 1.0, 1.0);
	script_material_set_color(s, 1, 4, 0.0, 0.0, 0.0, 1.0);
	script_material_update();
	fill           = script_layer_new_fill();
	f32_array_t *r = grab();
	report(name, r);
	check(near(at(r, 0.50), 128, 8), string("%s: flat shows the base", name));
	check(at(r, 0.25) > at(r, 0.50) + 15, string("%s: edges show the worn surface", name));
	check(at(r, sheltered) < at(r, 0.50) - 15, string("%s: sheltered parts show the dirt", name));
}

f32_array_t *surface_output(char *surface, int socket) {
	script_material_connect(group_node(surface), socket, script_material_get_node("OUTPUT_MATERIAL_PBR"), 0);
	script_material_update();
	script_layer_update(fill);
	return grab();
}

void test_painted_metal() {
	test_material("painted metal", "Painted Metal", 0.27);
	if (group_node("Painted Metal") == NULL) {
		return;
	}
	f32_array_t *m = surface_output("Painted Metal", 2);
	report("metallic", m);
	check(at(m, 0.50) < 6 && at(m, 0.25) > at(m, 0.50) + 15, "painted metal: only bare edges are metal");
	f32_array_t *r = surface_output("Painted Metal", 1);
	report("roughness", r);
	check(near(at(r, 0.50), 115, 8) && at(r, 0.27) > at(r, 0.50) + 15, "painted metal: dirt is rough");
	check(script_material_group_get_node("Cavity Dirt.001", "GROUP_INPUT") == NULL, "painted metal: shares the generators");
}

int size(char *file) {
	buffer_t *b = script_load_blob(file);
	return b != NULL ? b->length : -1;
}

void write_text(char *file, char *text) {
	iron_file_save_bytes(file, sys_string_to_buffer(text), string_length(text));
}

// Shelves in test_out, never the one of the user
void test_shelf() {
	iron_create_directory("test_out\\shelf_new");
	char *edge   = "test_out\\shelf_new\\materials\\Edge Wear.arm";
	char *cavity = "test_out\\shelf_new\\materials\\Cavity Dirt.arm";
	script_preset_shelf_deliver("test_out\\shelf_new\\materials");
	check(iron_file_exists(edge) && iron_file_exists(cavity), "shelf: new shelf is filled");
	check(size(edge) == size("..\\..\\assets\\materials\\edge_wear.arm"), "shelf: files are complete");
	iron_delete_file(edge);
	script_preset_shelf_deliver("test_out\\shelf_new\\materials");
	check(!iron_file_exists(edge), "shelf: deleted preset stays deleted");

	iron_create_directory("test_out\\shelf_old");
	iron_create_directory("test_out\\shelf_old\\materials");
	script_preset_shelf_deliver("test_out\\shelf_old\\materials");
	check(!iron_file_exists("test_out\\shelf_old\\materials\\Edge Wear.arm"), "shelf: older shelf gets no old presets back");
	check(!iron_file_exists("test_out\\shelf_old\\materials\\AO Grunge.arm"), "shelf: older shelf gets none of the first four");
	check(iron_file_exists("test_out\\shelf_old\\materials\\Worn Painted Metal.arm") && iron_file_exists("test_out\\shelf_old\\materials\\Aged Bronze.arm") &&
	          iron_file_exists("test_out\\shelf_old\\materials\\Grimy Plastic.arm"),
	      "shelf: older shelf gets the materials");
	check(iron_file_exists("test_out\\shelf_old\\presets_delivered.txt"), "shelf: older shelf is recorded");

	iron_create_directory("test_out\\shelf_own");
	iron_create_directory("test_out\\shelf_own\\materials");
	char *own = "test_out\\shelf_own\\materials\\Cavity Dirt.arm";
	write_text("test_out\\shelf_own\\presets_delivered.txt", "edge_wear.arm\r\ncurvature_wear.arm\r\n");
	write_text(own, "x");
	script_preset_shelf_deliver("test_out\\shelf_own\\materials");
	check(size(own) == 1, "shelf: the user's own file is kept");
	check(iron_file_exists("test_out\\shelf_own\\materials\\AO Grunge.arm"), "shelf: new preset is delivered");
	check(!iron_file_exists("test_out\\shelf_own\\materials\\Edge Wear.arm"), "shelf: recorded preset is not");
	iron_delete_file(own);
	script_preset_shelf_deliver("test_out\\shelf_own\\materials");
	check(!iron_file_exists(own), "shelf: a skipped preset does not come later");
}

void step() {
	phase += 1;
	if (phase == 1) {
		test_add();
	}
	else if (phase == 4) {
		test_add_result();
		test_add_values();
	}
	else if (phase == 6) {
		import_preset("edge_wear.arm");
	}
	else if (phase == 8) {
		import_preset("edge_wear.arm");
	}
	else if (phase == 10) {
		test_reuse_same();
	}
	else if (phase == 12) {
		test_reuse_edited();
	}
	else if (phase == 14) {
		test_reuse_copy();
		test_damaged();
		test_shelf();
	}
	else if (phase == 17) {
		import_preset("cavity_dirt.arm");
		import_preset("worn_painted_metal.arm");
	}
	else if (phase == 20) {
		test_painted_metal();
		import_preset("aged_bronze.arm");
	}
	else if (phase == 23) {
		test_material("aged bronze", "Bronze", 0.27);
		import_preset("grimy_plastic.arm");
	}
	else if (phase == 26) {
		test_material("grimy plastic", "Plastic", 0.30);
	}
	else if (phase > 26) {
		printf("%d checks, %d failures", checks, failures);
		printf("[done]");
		return;
	}
	script_notify_on_next_frame(step);
}

void main() {
	step();
}
