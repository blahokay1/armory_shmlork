// Screenshots of the values in the Materials tab, to look at: test_out/params_one.png and test_out/params.png in build/out

int   phase = 0;
char *dir   = "..\\..\\assets\\materials";

void step() {
	phase += 1;
	if (phase == 1) {
		script_import_asset(string("%s\\cavity_dirt.arm", dir), false);
		script_import_asset(string("%s\\edge_wear.arm", dir), false);
	}
	else if (phase == 5) {
		script_screenshot("test_out\\params_one.png");
	}
	else if (phase == 10) {
		// Created last but highest in the graph, the values are listed from top to bottom
		script_material_create_group_node_at("Cavity Dirt", 100.0, 900.0);
		ui_node_t *n = script_material_create_group_node_at("Edge Wear", 100.0, 500.0);
		script_material_set_float(n, 1, 1, 5.0);
		script_material_update();
	}
	else if (phase == 15) {
		script_screenshot("test_out\\params.png");
	}
	else if (phase == 22) {
		printf("[done]");
		return;
	}
	script_notify_on_next_frame(step);
}

void main() {
	step();
}
