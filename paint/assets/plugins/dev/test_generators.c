// Mesh driven masks and generators, run with run.ps1 on grooves.obj, grooves_plate.obj or the default cube.
// grooves.obj is a strip along u: raised corners at .25 .35 .67 .73, creases at .27 .33 .65 .75, flat between.

int   phase        = 0;
int   checks       = 0;
int   failures     = 0;
int   export_count = 0;
char *export_name  = NULL;

// Exports are read on a grid, every other column is enough for the 13 texel wide corners
int grid_w = 1024;
int grid_h = 48;

slot_layer_t *white;
slot_layer_t *mask;

slot_material_t *cavity;
slot_material_t *other;
f32_array_t     *before;
slot_material_t *first_edge;
double           started;
double           first_bake;
double           idle;

char *project_file = "test_out\\generators.arm";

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

float highest(f32_array_t *r) {
	float m = 0.0;
	for (int i = 0; i < grid_w * grid_h; ++i) {
		if (r->buffer[i] > m) {
			m = r->buffer[i];
		}
	}
	return m;
}

float average(f32_array_t *r) {
	float s = 0.0;
	for (int i = 0; i < grid_w * grid_h; ++i) {
		s += r->buffer[i];
	}
	return s / (grid_w * grid_h);
}

// Standard deviation down one column
float spread_along(f32_array_t *r, float u) {
	int   c    = u * grid_w;
	float mean = 0.0;
	float var  = 0.0;
	for (int y = 0; y < grid_h; ++y) {
		mean += r->buffer[y * grid_w + c] / grid_h;
	}
	for (int y = 0; y < grid_h; ++y) {
		float d = r->buffer[y * grid_w + c] - mean;
		var += d * d / grid_h;
	}
	return sqrt(var);
}

float max_diff(f32_array_t *a, f32_array_t *b) {
	float m = 0.0;
	for (int i = 0; i < grid_w * grid_h; ++i) {
		float d = fabs(a->buffer[i] - b->buffer[i]);
		if (d > m) {
			m = d;
		}
	}
	return m;
}

void report(char *name, f32_array_t *r) {
	printf("%s: .25 %.0f  .27 %.0f  .30 %.0f  .50 %.0f  .65 %.0f  .67 %.0f  .70 %.0f", name, at(r, 0.25), at(r, 0.27), at(r, 0.30), at(r, 0.50), at(r, 0.65),
	       at(r, 0.67), at(r, 0.70));
}

// A white layer over a black one, a fill mask on the white one exports as the mask itself
void new_mask_scene() {
	script_layer_new_color(0xff000000, 1.0, 0.5, 0.0);
	white = script_layer_new_color(0xffffffff, 1.0, 0.5, 0.0);
}

ui_node_t *new_curvature(int convex) {
	ui_node_t *n = script_material_create_node("BAKE_CURVATURE");
	script_material_set_button(n, 0, convex);
	return n;
}

void build_convex() {
	script_material_create("convex");
	script_material_connect(new_curvature(1), 0, script_material_get_node("OUTPUT_MATERIAL_PBR"), 0);
	script_material_update();
}

void test_small_radius() {
	script_material_create("small radius");
	ui_node_t *n = new_curvature(0);
	script_material_connect(n, 0, script_material_get_node("OUTPUT_MATERIAL_PBR"), 0);
	script_material_set_float(n, 1, 1, 0.0);
	double t = sys_time();
	script_material_update();
	t = sys_time() - t;
	printf("curvature radius 0 %.2f s", t);
	check(t < 6.0, "curvature: radius 0 does not stall");
}

void build_cavity() {
	cavity = script_material_create("cavity");
	ui_node_t *sub = script_material_create_node("MATH");
	script_material_set_button(sub, 0, 1); // Subtract
	script_material_connect(new_curvature(0), 0, sub, 0);
	script_material_connect(new_curvature(1), 0, sub, 1);
	script_material_connect(sub, 0, script_material_get_node("OUTPUT_MATERIAL_PBR"), 0);
	script_material_update();
}

void test_curvature() {
	new_mask_scene();
	build_convex();
	mask           = script_layer_new_mask(white, 2);
	f32_array_t *r = grab();
	report("convex", r);
	check(at(r, 0.25) > 120 && at(r, 0.67) > 120, "curvature: raised corners");
	check(at(r, 0.27) < 40 && at(r, 0.65) < 40, "curvature: creases stay dark");
}

void test_cavity() {
	new_mask_scene();
	build_cavity();
	mask           = script_layer_new_mask(white, 2);
	f32_array_t *r = grab();
	report("cavity", r);
	check(at(r, 0.27) > 120 && at(r, 0.65) > 120, "cavity: creases");
	check(at(r, 0.25) < 20 && at(r, 0.67) < 20, "cavity: raised corners stay dark");
	check(at(r, 0.50) < 5, "cavity: flat is black");
}

ui_node_t *build_occlusion() {
	script_material_create("occlusion");
	ui_node_t *n = script_material_create_node("BAKE_OCCLUSION");
	script_material_connect(n, 0, script_material_get_node("OUTPUT_MATERIAL_PBR"), 0);
	return n;
}

void test_occlusion() {
	new_mask_scene();
	ui_node_t *n = build_occlusion();
	check(n != NULL, "occlusion: node exists");
	double t0 = sys_time();
	script_material_update();
	double first = sys_time() - t0;
	mask         = script_layer_new_mask(white, 2);
	t0           = sys_time();
	script_material_update();
	double second = sys_time() - t0;
	printf("occlusion bake %.3f s, unchanged %.3f s", first, second);
	f32_array_t *r = grab();
	report("occlusion", r);
	check(at(r, 0.30) < 180, "occlusion: groove floor is darker");
	check(at(r, 0.50) > 245 && at(r, 0.70) > 245, "occlusion: flat and ridge top are open");
	check(second < first * 0.5, "occlusion: unchanged settings do not rebake");
	script_material_set_float(n, 1, 0, 0.0);
	script_material_update();
	script_layer_update(mask);
	check(at(grab(), 0.30) > 250, "occlusion: strength 0 is open");
}

// Convex curvature inside a group, its radius is a value of the group
void test_group() {
	new_mask_scene();
	script_material_create("group");
	check(script_material_group_create("Test Group") == 1, "group: created");
	check(script_material_group_create("Test Group") == 0, "group: duplicate name refused");
	check(script_material_group_create_node_at("Test Group", "GROUP_INPUT", 0.0, 0.0) == NULL, "group: second input node refused");
	script_material_group_add_input("Test Group", "VALUE", "Radius", 0.2, 1.0, 1.0);
	script_material_group_add_output("Test Group", "VALUE", "Mask");
	ui_node_t *c = script_material_group_create_node_at("Test Group", "BAKE_CURVATURE", 250.0, 200.0);
	script_material_set_button(c, 0, 1);
	script_material_group_connect("Test Group", script_material_group_get_node("Test Group", "GROUP_INPUT"), 0, c, 1);
	script_material_group_connect("Test Group", c, 0, script_material_group_get_node("Test Group", "GROUP_OUTPUT"), 0);
	ui_node_t *n = script_material_create_group_node_at("Test Group", 100.0, 100.0);
	check(n != NULL && n->inputs->length == 1 && n->outputs->length == 1, "group: sockets on the instance");
	script_material_connect(n, 0, script_material_get_node("OUTPUT_MATERIAL_PBR"), 0);
	script_material_update();
	mask            = script_layer_new_mask(white, 2);
	f32_array_t *r1 = grab();
	report("group", r1);
	check(at(r1, 0.25) > 120 && at(r1, 0.27) < 40, "group: renders through the group");
	script_material_set_float(n, 1, 0, 0.3);
	script_material_update();
	script_layer_update(mask);
	check(max_diff(r1, grab()) > 20, "group: value reaches the bake");
	script_material_group_add_input("Test Group", "VALUE", "Late", 0.0, 1.0, 0.5);
	check(n->inputs->length == 2, "group: placed instances get new sockets");
	ui_node_socket_t *radius = n->inputs->buffer[0];
	f32_array_t      *v      = radius->default_value;
	check(v->buffer[0] > 0.29 && v->buffer[0] < 0.31, "group: new sockets keep the values of the others");

	char *bad = "test_out\\bad.arm";
	check(script_export_preset("test_out\\preset_test.arm", "mask", "generator,test"), "preset: saved");
	check(!script_export_preset(bad, "nonsense", ""), "preset: unknown target refused");
	check(!iron_file_exists(bad), "preset: nothing written");
	void *reader = malloc(256); // An open reader locks the file
	check(iron_file_reader_open(reader, "test_out\\preset_test.arm", 0), "preset: file locked");
	check(!script_export_preset("test_out\\preset_test.arm", "mask", "generator,again"), "preset: failed overwrite is reported");
	iron_file_reader_close(reader);
	check(script_export_preset("test_out\\preset_test.arm", "mask", "generator,again"), "preset: overwrites once unlocked");
}

// The imported preset becomes the current material
void import_preset(char *file) {
	script_import_asset(string("..\\..\\assets\\materials\\%s", file), false);
}

f32_array_t *preset_mask(char *name) {
	new_mask_scene();
	mask           = script_layer_new_mask(white, 2);
	f32_array_t *r = grab();
	report(name, r);
	return r;
}

void check_amount_zero(char *name) {
	ui_node_t *g = script_material_get_node("GROUP");
	check(g != NULL, string("%s: is a group", name));
	if (g == NULL) {
		return;
	}
	ui_node_socket_t *s = g->inputs->buffer[0];
	check(string_equals(s->name, "Amount"), string("%s: amount comes first", name));
	script_material_set_float(g, 1, 0, 0.0);
	script_material_update();
	script_layer_update(mask);
	check(highest(grab()) == 0, string("%s: amount 0 is black", name));
}

void test_curvature_wear() {
	f32_array_t *r = preset_mask("curvature wear");
	check(at(r, 0.25) > 100 && at(r, 0.25) > at(r, 0.27) * 3, "curvature wear: raised edges");
	check(at(r, 0.50) < 6, "curvature wear: flat stays clean");
	check_amount_zero("curvature wear");
}

void test_edge_wear() {
	f32_array_t *r = preset_mask("edge wear");
	check(at(r, 0.25) > 40 && at(r, 0.25) > at(r, 0.27) * 3, "edge wear: raised edges");
	check(spread_along(r, 0.25) > 20, "edge wear: broken up along the edge");
	check(at(r, 0.50) < 6, "edge wear: flat stays clean");
	check_amount_zero("edge wear");
}

void test_cavity_dirt() {
	f32_array_t *r = preset_mask("cavity dirt");
	check(at(r, 0.27) > 60 && at(r, 0.27) > at(r, 0.25) * 3, "cavity dirt: creases");
	check(at(r, 0.50) < 6, "cavity dirt: flat stays clean");
	check_amount_zero("cavity dirt");
}

void test_ao_grunge() {
	f32_array_t *r = preset_mask("ao grunge");
	check(at(r, 0.30) > 40 && at(r, 0.30) > at(r, 0.50) * 3, "ao grunge: sheltered");
	check(at(r, 0.50) < 6, "ao grunge: flat stays clean");
	check_amount_zero("ao grunge");
}

void test_twice_first() {
	context_t *c = script_get_context();
	first_edge   = c->material;
	before     = preset_mask("edge wear, first");
	import_preset("edge_wear.arm");
}

void test_twice_second() {
	context_t *c = script_get_context();
	check(c->material != first_edge, "dropped twice: a second material");
	script_material_set_float(script_material_get_node("GROUP"), 1, 0, 0.0);
	script_material_update();
	script_material_set(first_edge);
	script_material_update();
	script_layer_update(mask);
	check(max_diff(before, grab()) <= 1, "dropped twice: the first keeps its values");
}

void test_reopen_save() {
	before = grab();
	project_filepath_set(project_file);
	project_save(false);
}

void test_reopen_result() {
	check(max_diff(before, grab()) <= 2, "reopened project looks the same");
	check(highest(before) > 40, "reopened project has a mask to compare");
}

// grooves_plate.obj: a plate hovers over the flat part at .45 to .55
void test_plate() {
	new_mask_scene();
	build_occlusion();
	script_material_update();
	mask           = script_layer_new_mask(white, 2);
	f32_array_t *r = grab();
	report("plate", r);
	check(at(r, 0.50) < 128, "occlusion: other objects cast");
	check(at(r, 0.10) > 245, "occlusion: zero-area triangle is harmless");
	object_t *o = script_get_object("Plate");
	o->transform->loc.y -= 0.25; // Lifted off the strip, obj up is -y. Far moves would grow the bounds and the radius
	transform_build_matrix(o->transform);
	script_material_update();
	script_layer_update(mask);
	r = grab();
	report("plate moved", r);
	check(at(r, 0.50) > 245, "occlusion: follows object placement");
	o->transform->loc.y += 0.25;
	transform_build_matrix(o->transform);
	script_material_update();
	script_layer_update(mask);
	check(at(grab(), 0.50) < 128, "occlusion: plate is back");
	script_object_remove(o);
}

void step_plate() {
	phase += 1;
	if (phase == 4) { // The import refreshes fills by itself in the first frames
		test_plate();
	}
	else if (phase == 9) {
		before = grab();
		check(at(before, 0.50) > 245, "occlusion: removed object stops casting");
		// The first import was scaled by its parent, this one is not and lands beside the first place
		script_append_mesh_obj("o Late\nv 0.45 -0.05 0\nv 0.55 -0.05 0\nv 0.55 -0.05 1\nv 0.45 -0.05 1\nvt 0 0\nvt 0.001 0\nvt 0.001 0.001\n"
		                       "vt 0 0.001\nvn 0 -1 0\nf 1/1/1 2/2/1 3/3/1\nf 1/1/1 3/3/1 4/4/1\n");
	}
	else if (phase == 14) {
		f32_array_t *r = grab();
		check(max_diff(before, r) > 5, "import: mask follows the new object");
		script_material_update();
		script_layer_update(mask);
		check(max_diff(r, grab()) <= 2, "import: same as a forced rebake");
		object_t *g = script_get_object("Grooves");
		object_t *p = g->parent;
		object_t *o = script_get_object("Late");
		o->transform->scale.x = p->transform->scale.x;
		o->transform->scale.y = p->transform->scale.y;
		o->transform->scale.z = p->transform->scale.z;
		transform_build_matrix(o->transform);
		script_object_origin_to_geometry(o); // Reports the move
	}
	else if (phase == 19) {
		f32_array_t *r = grab();
		report("moved plate", r);
		check(at(r, 0.50) < 128, "move: object casts at its new place");
		finish();
		return;
	}
	script_notify_on_next_frame(step_plate);
}

// Continues from test_cavity, the hook runs on a later frame
void test_mesh_edit() {
	before = grab();
	other  = script_material_create("other");
	object_t    *o    = script_get_object("Grooves");
	any_array_t *objs = ops_mesh_get_hierarchy(o->ext);
	ops_mesh_subdivide(objs);
	ops_mesh_subdivide(objs);
	for (int i = 0; i < 4; ++i) {
		ops_mesh_smooth(objs);
	}
}

void test_mesh_edit_result() {
	f32_array_t *after = grab();
	report("edited", after);
	check(max_diff(before, after) > 50, "mesh edit: mask follows the mesh");
	context_t *c = script_get_context();
	check(c->material == other, "mesh edit: selection kept");
	script_material_set(cavity);
	script_material_update();
	script_layer_update(mask);
	check(max_diff(after, grab()) <= 2, "mesh edit: same as a forced rebake");
}

void finish() {
	printf("%d checks, %d failures", checks, failures);
	printf("[done]");
}

void step_grooves() {
	phase += 1;
	if (phase == 1) {
		test_occlusion();
	}
	else if (phase == 2) {
		test_curvature();
	}
	else if (phase == 3) {
		test_group();
	}
	else if (phase == 4) {
		import_preset("curvature_wear.arm");
	}
	else if (phase == 6) {
		test_curvature_wear();
		import_preset("edge_wear.arm");
	}
	else if (phase == 8) {
		test_edge_wear();
		import_preset("cavity_dirt.arm");
	}
	else if (phase == 10) {
		test_cavity_dirt();
		import_preset("ao_grunge.arm");
	}
	else if (phase == 12) {
		test_ao_grunge();
		import_preset("edge_wear.arm");
	}
	else if (phase == 14) {
		test_twice_first();
	}
	else if (phase == 16) {
		test_twice_second();
		test_reopen_save();
	}
	else if (phase == 18) {
		script_project_open(project_file);
	}
	else if (phase == 24) {
		test_reopen_result();
	}
	else if (phase == 25) {
		test_cavity();
		test_mesh_edit(); // Changes the mesh, keep last
	}
	else if (phase == 29) {
		test_mesh_edit_result();
	}
	else if (phase == 30) {
		test_material_tool();
	}
	else if (phase == 34) {
		test_material_tool_result();
	}
	else if (phase == 38) {
		started = sys_time();
	}
	else if (phase == 68) {
		idle = sys_time() - started;
		test_feedback();
	}
	else if (phase == 78) {
		started = sys_time();
	}
	else if (phase == 108) {
		test_feedback_result();
	}
	else if (phase == 109) {
		test_small_radius();
	}
	else if (phase > 109) {
		finish();
		return;
	}
	script_notify_on_next_frame(step_grooves);
}

// Smooth again with the Material tool active, it previews on a plane and must not swallow the refill
void test_material_tool() {
	context_t *c = script_get_context();
	script_material_set(other);
	before      = grab();
	c->tool     = TOOL_TYPE_MATERIAL;
	object_t *o = script_get_object("Grooves");
	for (int i = 0; i < 8; ++i) {
		ops_mesh_smooth(ops_mesh_get_hierarchy(o->ext));
	}
}

void test_material_tool_result() {
	context_t *c       = script_get_context();
	check(c->tool == TOOL_TYPE_MATERIAL, "material tool: still active");
	c->tool            = TOOL_TYPE_BRUSH;
	f32_array_t *after = grab();
	check(max_diff(before, after) > 5, "material tool: mask follows the mesh");
	script_material_set(cavity);
	script_material_update();
	script_layer_update(mask);
	check(max_diff(after, grab()) <= 2, "material tool: same as a forced rebake");
}

// A selected material that fills nothing is still painted with. Runs on the cube before any fill exists.
void test_paint_material() {
	build_occlusion();
	double t = sys_time();
	script_material_update();
	first_bake = sys_time() - t;
	context_t     *c  = script_get_context();
	mesh_object_t *mo = c->paint_object;
	ops_mesh_subdivide(ops_mesh_get_hierarchy(mo)); // Keeps the shape
}

void test_paint_material_result() {
	double t = sys_time();
	script_material_update();
	t = sys_time() - t;
	printf("paint material bake %.3f s, after the edit %.3f s", first_bake, t);
	check(t < first_bake * 0.5, "paint material: already baked after the edit");
}

// The mesh is displaced by a layer that is filled from the shape of the mesh. Has to come to rest.
void test_feedback() {
	build_convex();
	slot_layer_t  *l  = script_layer_new_fill();
	object_t      *o  = script_get_object("Grooves");
	mesh_object_t *mo = o->ext;
	ui_node_t     *d  = script_mesh_create_node_at(mo, "MESH_DISPLACE", 200.0, 0.0);
	script_material_set_button(d, 0, script_layer_index(l));
	script_material_set_float(d, 1, 1, 0.01);
	script_mesh_connect(mo, script_mesh_get_node(mo, "MESH_INPUT"), 0, d, 0);
	script_mesh_connect(mo, d, 0, script_mesh_get_node(mo, "MESH_OUTPUT"), 0);
	script_mesh_update(mo);
}

void test_feedback_result() {
	double t = sys_time() - started;
	printf("30 frames at rest %.2f s, before %.2f s", t, idle);
	check(t < idle * 2.0 + 0.5, "feedback: displaced by its own curvature comes to rest");
}

// Average inside one face of the default cube, u .07 to .26, v .4 to .6
float face(f32_array_t *r) {
	float s = 0.0;
	int   n = 0;
	for (int y = grid_h * 0.34; y < grid_h * 0.66; ++y) {
		for (int x = grid_w * 0.07; x < grid_w * 0.26; ++x) {
			s += r->buffer[y * grid_w + x];
			n += 1;
		}
	}
	return s / n;
}

any_array_t *paint_hierarchy() {
	context_t     *c  = script_get_context();
	mesh_object_t *mo = c->paint_object;
	return ops_mesh_get_hierarchy(mo);
}

void build_edited_scene() {
	new_mask_scene();
	build_cavity();
	script_material_set(cavity);
	mask   = script_layer_new_mask(white, 2);
	before = grab();
	other  = script_material_create("other");
}

// The mask changed with the mesh, and forcing a rebake changes nothing more
void check_edit(char *name) {
	f32_array_t *after = grab();
	printf("%s: changed by %.0f", name, max_diff(before, after));
	check(max_diff(before, after) > 5, string("%s: mask follows the mesh", name));
	slot_layer_t *l = mask;
	script_material_set(cavity);
	script_material_update();
	script_layer_update(l);
	before = grab();
	check(max_diff(after, before) <= 2, string("%s: same as a forced rebake", name));
	script_material_set(other);
}

// Default cube, all edges and no creases
void step_cube() {
	phase += 1;
	if (phase == 4) {
		test_paint_material();
	}
	else if (phase == 8) {
		test_paint_material_result();
	}
	else if (phase == 9) {
		import_preset("curvature_wear.arm");
	}
	else if (phase == 11) {
		f32_array_t *r = preset_mask("curvature wear");
		check(highest(r) > 100, "cube: curvature wear on the edges");
		check(face(r) < 2, "cube: curvature wear leaves the faces clean");
		import_preset("edge_wear.arm");
	}
	else if (phase == 13) {
		check(highest(preset_mask("edge wear")) > 100, "cube: edge wear on the edges");
		import_preset("cavity_dirt.arm");
	}
	else if (phase == 15) {
		check(average(preset_mask("cavity dirt")) < 10, "cube: no cavities");
		import_preset("ao_grunge.arm");
	}
	else if (phase == 17) {
		check(average(preset_mask("ao grunge")) < 10, "cube: nothing sheltered");
		build_edited_scene();
		script_timeline_resume();
	}
	else if (phase == 19) {
		for (int i = 0; i < 6; ++i) {
			ops_mesh_smooth(paint_hierarchy());
		}
	}
	else if (phase == 23) {
		check(max_diff(before, grab()) <= 2, "playback: fills wait while playing");
		script_timeline_pause();
	}
	else if (phase == 28) {
		check_edit("playback");
		ops_mesh_uv_unwrap(paint_hierarchy());
	}
	else if (phase == 33) {
		check_edit("unwrap");
		ops_mesh_subdivide(paint_hierarchy());
		ops_mesh_subdivide(paint_hierarchy());
	}
	else if (phase == 38) {
		before = grab();
		script_set_tools(TOOLS_SCULPT);
	}
	else if (phase == 41) {
		context_t *c     = script_get_context();
		c->brush_sculpt  = SCULPT_TYPE_DRAW;
		c->brush_radius  = 0.5;
		c->brush_opacity = 1.0;
		context_select_tool(TOOL_TYPE_BRUSH);
		for (int i = 0; i < 8; ++i) {
			script_paint(0.4 + i * 0.025, 0.5);
		}
		script_paint_end();
		slot_layer_t *l = c->layer;
		check(l->texpaint_sculpt != NULL, "sculpt: layer to apply");
		check(script_layer_apply_sculpt(l), "sculpt: applied");
		script_set_tools(TOOLS_PAINT);
	}
	else if (phase == 47) {
		check_edit("sculpt");
		finish();
		return;
	}
	script_notify_on_next_frame(step_cube);
}

void main() {
	if (script_get_object("Plate") != NULL) {
		step_plate();
	}
	else if (script_get_object("Grooves") != NULL) {
		step_grooves();
	}
	else {
		step_cube();
	}
}
