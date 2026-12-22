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

	char *bad = "test_out\\bad.arm";
	check(script_export_preset("test_out\\preset_test.arm", "mask", "generator,test"), "preset: saved");
	check(!script_export_preset(bad, "nonsense", ""), "preset: unknown target refused");
	check(!iron_file_exists(bad), "preset: nothing written");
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
		test_cavity();
	}
	else if (phase == 5) {
		test_mesh_edit(); // Changes the mesh, keep last
	}
	else if (phase == 9) {
		test_mesh_edit_result();
	}
	else if (phase > 9) {
		finish();
		return;
	}
	script_notify_on_next_frame(step_grooves);
}

void main() {
	if (script_get_object("Plate") != NULL) {
		test_plate();
		finish();
	}
	else if (script_get_object("Grooves") != NULL) {
		step_grooves();
	}
	else {
		finish();
	}
}
