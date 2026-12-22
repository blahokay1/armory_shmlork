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
}

void step() {
	phase += 1;
	if (phase == 1) {
		import_preset("edge_wear.arm");
	}
	else if (phase == 3) {
		import_preset("edge_wear.arm");
	}
	else if (phase == 5) {
		test_reuse_same();
	}
	else if (phase == 7) {
		test_reuse_edited();
	}
	else if (phase > 7) {
		printf("%d checks, %d failures", checks, failures);
		printf("[done]");
		return;
	}
	script_notify_on_next_frame(step);
}

void main() {
	step();
}
