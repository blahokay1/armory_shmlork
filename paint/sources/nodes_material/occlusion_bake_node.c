#include "../global.h"

char *occlusion_bake_node_value(ui_node_t *node, ui_node_socket_t *socket) {
	char *tex_name = string_tmp("texbake_%s", make_material_node_preview_id(node, NULL));
	node_shader_add_texture(parser_material_kong, tex_name, string_tmp("_%s", tex_name));
	char *store = parser_material_store_var_name(node);
	parser_material_write(parser_material_kong, string_tmp("float %s_res = sample(%s, sampler_linear, %s).r;", store, tex_name,
	                                                       parser_material_atlas_uv ? "tex_coord_atlas" : "tex_coord"));
	return string_tmp("%s_res", store);
}

void occlusion_bake_node_init() {

	ui_node_t *occlusion_bake_node_def = ui_node_create((
	    ui_node_t){.id     = 0,
		           .name   = _tr("Occlusion Texture"),
		           .type   = "BAKE_OCCLUSION", // extension
		           .x      = 0,
		           .y      = 0,
		           .color  = 0xff4982a0,
		           .inputs = any_array_create_from_raw(
	                   (void *[]){
	                       ui_node_socket_create((ui_node_socket_t){.id            = 0,
						                                            .node_id       = 0,
						                                            .name          = _tr("Strength"),
						                                            .type          = "VALUE",
						                                            .color         = 0xffa1a1a1,
						                                            .default_value = f32_array_create_x(1.0),
						                                            .min           = 0.0,
						                                            .max           = 2.0,
						                                            .precision     = 100,
						                                            .display       = 0}),
	                       ui_node_socket_create((ui_node_socket_t){.id            = 0,
						                                            .node_id       = 0,
						                                            .name          = _tr("Radius"), // Fraction of the bounding box diagonal
						                                            .type          = "VALUE",
						                                            .color         = 0xffa1a1a1,
						                                            .default_value = f32_array_create_x(0.1),
						                                            .min           = 0.0,
						                                            .max           = 1.0,
						                                            .precision     = 100,
						                                            .display       = 0}),
	                   },
	                   2),
		           .outputs = any_array_create_from_raw(
	                   (void *[]){
	                       ui_node_socket_create((ui_node_socket_t){.id            = 0,
						                                            .node_id       = 0,
						                                            .name          = _tr("Value"),
						                                            .type          = "VALUE",
						                                            .color         = 0xffa1a1a1,
						                                            .default_value = f32_array_create_x(1.0),
						                                            .min           = 0.0,
						                                            .max           = 1.0,
						                                            .precision     = 100,
						                                            .display       = 0}),
	                   },
	                   1),
		           .buttons = any_array_create_from_raw((void *[]){}, 0),
		           .width   = 0,
		           .flags   = 0});

	any_array_push(nodes_material_texture, occlusion_bake_node_def);
	any_map_set(parser_material_node_values, "BAKE_OCCLUSION", occlusion_bake_node_value);
}
