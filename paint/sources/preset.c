#include "global.h"

// Smart material presets: metadata stored as one JSON string under the
// preset_meta key of a material .arm container

static char *preset_target_names[]  = {"layer", "mask", "both"};
static char *preset_layer_outputs[] = {"base", "opac", "occ", "rough", "met", "nor", "emis", "height", "subs"};

static i32 preset_target(preset_meta_t *meta) {
	return meta->target >= PRESET_TARGET_LAYER && meta->target <= PRESET_TARGET_BOTH ? meta->target : PRESET_TARGET_BOTH;
}

preset_meta_t *preset_meta_create(void) {
	preset_meta_t *meta = calloc(1, sizeof(preset_meta_t));
	meta->version       = 1;
	meta->kind          = string_copy("material");
	meta->target        = PRESET_TARGET_BOTH;
	meta->tags          = string_copy("");
	meta->layer_refs    = any_array_create(0);
	return meta;
}

void preset_meta_free(preset_meta_t *meta) {
	if (meta == NULL) {
		return;
	}
	for (i32 i = 0; i < meta->layer_refs->length; ++i) {
		preset_layer_ref_t *ref = meta->layer_refs->buffer[i];
		free(ref->channel);
		free(ref->name);
		free(ref);
	}
	array_free(meta->layer_refs);
	free(meta->layer_refs);
	free(meta->kind);
	free(meta->tags);
	free(meta);
}

char *preset_meta_encode(preset_meta_t *meta) {
	json_encode_begin();
	json_encode_i32("version", meta->version);
	json_encode_string("kind", meta->kind);
	json_encode_string("target", preset_target_names[preset_target(meta)]);
	json_encode_string("tags", meta->tags);
	json_encode_bool("uses_bake_nodes", meta->uses_bake_nodes);
	json_encode_bool("contains_paint", meta->contains_paint);
	json_encode_bool("has_pixels", meta->has_pixels);
	json_encode_i32("layer_ref_count", (i32)meta->layer_refs->length);
	json_encode_begin_object_key("layer_refs");
	for (i32 i = 0; i < meta->layer_refs->length; ++i) {
		preset_layer_ref_t *ref = meta->layer_refs->buffer[i];
		json_encode_begin_object_key(i32_to_string(i));
		json_encode_i32("index", ref->index);
		json_encode_string("channel", ref->channel);
		json_encode_string("name", ref->name);
		json_encode_end_object();
	}
	json_encode_end_object();
	return json_encode_end();
}

static bool preset_map_bool(any_map_t *m, char *key) {
	char *s = any_map_get(m, key);
	return s != NULL && string_equals(s, "true");
}

preset_meta_t *preset_meta_decode(char *json) {
	if (json == NULL) {
		return NULL;
	}
	any_map_t     *m    = json_parse_to_map(json);
	preset_meta_t *meta = preset_meta_create();
	char          *s    = any_map_get(m, "version");
	if (s != NULL) {
		meta->version = parse_int(s);
	}
	s = any_map_get(m, "kind");
	if (s != NULL) {
		free(meta->kind);
		meta->kind = string_copy(s);
	}
	s = any_map_get(m, "target");
	for (i32 i = 0; s != NULL && i < 3; ++i) {
		if (string_equals(s, preset_target_names[i])) {
			meta->target = i;
		}
	}
	s = any_map_get(m, "tags");
	if (s != NULL) {
		free(meta->tags);
		meta->tags = string_copy(s);
	}
	meta->uses_bake_nodes = preset_map_bool(m, "uses_bake_nodes");
	meta->contains_paint  = preset_map_bool(m, "contains_paint");
	meta->has_pixels      = preset_map_bool(m, "has_pixels");
	s                     = any_map_get(m, "layer_ref_count");
	i32 count             = s != NULL ? parse_int(s) : 0;
	for (i32 i = 0; i < count; ++i) {
		char *index   = any_map_get(m, string_tmp("layer_refs.%d.index", i));
		char *channel = any_map_get(m, string_tmp("layer_refs.%d.channel", i));
		char *name    = any_map_get(m, string_tmp("layer_refs.%d.name", i));
		if (index == NULL || name == NULL) {
			break;
		}
		preset_layer_ref_t *ref = calloc(1, sizeof(preset_layer_ref_t));
		ref->index              = parse_int(index);
		ref->channel            = string_copy(channel != NULL ? channel : "");
		ref->name               = string_copy(name);
		any_array_push(meta->layer_refs, ref);
	}
	map_free(m); // The map owns neither its keys nor its values
	return meta;
}

preset_meta_t *preset_meta_read(buffer_t *b) {
	char          *json = armpack_get_string(b, "preset_meta");
	preset_meta_t *meta = preset_meta_decode(json);
	free(json);
	return meta;
}

// Metadata of an .arm file. path must already be resolved (absolute or relative to the process cwd)
preset_meta_t *preset_meta_read_file(char *path) {
	buffer_t      *b    = iron_file_map(path);
	preset_meta_t *meta = NULL;
	if (b != NULL) {
		meta = preset_meta_read(b);
		iron_file_unmap(b);
	}
	else if (iron_file_exists(path)) { // Files are not mapped on Android and wasm
		b = iron_load_blob(path);
		if (b != NULL) {
			meta = preset_meta_read(b);
			iron_delete_blob(b);
		}
	}
	return meta;
}

bool preset_meta_exists(char *path) {
	preset_meta_t *meta = starts_with(path, "cloud") ? NULL : preset_meta_read_file(path);
	bool           res  = meta != NULL;
	preset_meta_free(meta);
	return res;
}

static char *preset_layer_channel(ui_node_canvas_t *canvas, ui_node_t *n) {
	if (string_equals(n->type, "LAYER_MASK")) {
		return "mask";
	}
	i32 socket = -1;
	for (i32 i = 0; i < canvas->links->length; ++i) {
		ui_node_link_t *l = canvas->links->buffer[i];
		if (l->from_id == n->id && (socket == -1 || l->from_socket < socket)) {
			socket = l->from_socket; // Lowest linked output, not first in array order
		}
	}
	return socket >= 0 && socket < 9 ? preset_layer_outputs[socket] : "";
}

static void preset_scan_canvas(preset_meta_t *meta, ui_node_canvas_t *canvas) {
	for (i32 i = 0; i < canvas->nodes->length; ++i) {
		ui_node_t *n = canvas->nodes->buffer[i];
		if (string_equals(n->type, "TEX_BAKE")) {
			meta->uses_bake_nodes = true;
		}
		if (!string_equals(n->type, "LAYER") && !string_equals(n->type, "LAYER_MASK")) {
			continue;
		}
		i32 index = (i32)n->buttons->buffer[0]->default_value->buffer[0];
		if (index < 0 || index >= g_project->_->layers->length) {
			continue; // Outside the layer stack
		}
		bool known = false;
		for (i32 j = 0; j < meta->layer_refs->length; ++j) {
			known |= ((preset_layer_ref_t *)meta->layer_refs->buffer[j])->index == index;
		}
		if (known) {
			continue; // One ref per distinct index
		}
		preset_layer_ref_t *ref = calloc(1, sizeof(preset_layer_ref_t));
		ref->index              = index;
		ref->channel            = string_copy(preset_layer_channel(canvas, n));
		ref->name               = string_copy(g_project->_->layers->buffer[index]->name);
		any_array_push(meta->layer_refs, ref);
	}
}

void preset_meta_scan(preset_meta_t *meta, ui_node_canvas_t *canvas) {
	preset_scan_canvas(meta, canvas);
	ui_node_canvas_t_array_t *groups = (ui_node_canvas_t_array_t *)any_array_create(0);
	ui_nodes_traverse_group(groups, canvas);
	for (i32 i = 0; i < groups->length; ++i) {
		preset_scan_canvas(meta, groups->buffer[i]);
	}
	// The group canvases are clones and have no free helper in the codebase
	array_free(groups);
	free(groups);
}

void preset_resolve_layer_refs(preset_meta_t *meta, ui_node_canvas_t_array_t *canvases) {
	if (meta == NULL || meta->layer_refs->length == 0) {
		return;
	}
	i32_imap_t *map = i32_imap_create();
	for (i32 i = 0; i < meta->layer_refs->length; ++i) {
		preset_layer_ref_t *ref     = meta->layer_refs->buffer[i];
		i32                 found   = -1;
		i32                 matches = 0;
		for (i32 j = 0; j < g_project->_->layers->length; ++j) {
			if (string_equals(g_project->_->layers->buffer[j]->name, ref->name)) {
				found = j;
				matches++;
			}
		}
		if (matches == 1) {
			i32_imap_set(map, ref->index, found);
		}
		else {
			console_toast(string("%s: %s (%s %d, %s)", matches == 0 ? tr("Preset layer not found") : tr("Preset layer name is ambiguous"), ref->name,
			                     tr("index"), ref->index, ref->channel));
		}
	}
	for (i32 i = 0; i < canvases->length; ++i) {
		tab_layers_remap_layer_pointers(canvases->buffer[i]->nodes, map); // One pass, never per ref
	}
	i32_imap_free(map);
}

bool preset_can_drop(char *path, bool on_mask) {
	if (starts_with(path, "cloud") || !path_is_project(path)) {
		return true;
	}
	preset_meta_t *meta = preset_meta_read_file(path);
	if (meta == NULL) {
		return true;
	}
	char *error = NULL;
	if (!string_equals(meta->kind, "material")) {
		error = tr("Preset kind is not supported");
	}
	else if (on_mask && meta->target == PRESET_TARGET_LAYER) {
		error = tr("Preset can only be dropped on layers");
	}
	else if (!on_mask && meta->target == PRESET_TARGET_MASK) {
		error = tr("Preset can only be dropped on masks");
	}
	preset_meta_free(meta);
	if (error != NULL) {
		console_toast(error);
	}
	return error == NULL;
}

// Tagged generator, its node group can be added to any material graph
bool preset_is_generator(preset_meta_t *meta) {
	if (meta == NULL || !string_equals(meta->kind, "material")) {
		return false;
	}
	any_array_t *tags = string_split(meta->tags, ",");
	bool         res  = false;
	for (i32 i = 0; i < tags->length; ++i) {
		char *tag = tags->buffer[i];
		while (*tag == ' ') {
			++tag;
		}
		i32 len = string_length(tag);
		while (len > 0 && tag[len - 1] == ' ') {
			--len;
		}
		res |= len == string_length("generator") && starts_with(tag, "generator");
	}
	string_split_free(tags);
	return res;
}

static int preset_compare_paths(const void *a, const void *b) {
	return strcmp(*(char **)a, *(char **)b);
}

// Paths of the generators on the shelf, by name
string_array_t *preset_generators(void) {
	preset_shelf_ensure();
	string_array_t *res   = string_array_create(0);
	char           *shelf = preset_shelf_path();
	any_array_t    *files = file_read_directory(shelf);
	for (i32 i = 0; files != NULL && i < files->length; ++i) {
		char *path = string("%s%s%s", shelf, PATH_SEP, (char *)files->buffer[i]);
		if (path_is_project(path)) {
			preset_meta_t *meta = preset_meta_read_file(path);
			if (preset_is_generator(meta)) {
				string_array_push(res, path); // Keeps the path
				path = NULL;
			}
			preset_meta_free(meta);
		}
		free(path);
	}
	free(shelf);
	qsort(res->buffer, res->length, sizeof(char *), preset_compare_paths);
	return res;
}

char *preset_shelf_path(void) {
	return string("%smaterials", (char *)iron_internal_save_path());
}

bool preset_is_shelf_path(char *path) {
	char *shelf = string_tmp("%smaterials", (char *)iron_internal_save_path());
	return string_equals(path, shelf) || string_equals(path, string_tmp("%s%s", shelf, PATH_SEP));
}

// Presets that come with the app, data file and name on the shelf. Built by assets/plugins/dev/make_generators.c
static char *preset_bundled[][2] = {
    {"curvature_wear.arm", "Curvature Wear.arm"},
    {"edge_wear.arm", "Edge Wear.arm"},
    {"cavity_dirt.arm", "Cavity Dirt.arm"},
    {"ao_grunge.arm", "AO Grunge.arm"},
    {"worn_painted_metal.arm", "Worn Painted Metal.arm"},
    {"aged_bronze.arm", "Aged Bronze.arm"},
    {"grimy_plastic.arm", "Grimy Plastic.arm"},
};

// The first ones, shelves made before there was a record have or had them
static i32 preset_bundled_first = 4;

static bool preset_shelf_copy_bundled(char *shelf, i32 i) {
	char *path  = string("%s%s%s", shelf, PATH_SEP, preset_bundled[i][1]);
	bool  saved = iron_file_exists(path); // Never replace a file of the user
	if (!saved) {
		char     *file = string("materials/%s", preset_bundled[i][0]);
		buffer_t *b    = data_get_blob(file); // Release builds embed the data files
		if (b != NULL) {
			saved = iron_file_save_bytes(path, b, 0);
			if (!saved) {
				iron_delete_file(path); // A part of it would pass for a file of the user
			}
			data_delete_blob(file);
		}
		free(file);
	}
	free(path);
	return saved;
}

static bool preset_shelf_is_recorded(char *record, char *name) {
	i32 length = string_length(name);
	for (char *line = record; line != NULL && *line != '\0'; line = strchr(line, '\n') != NULL ? strchr(line, '\n') + 1 : NULL) {
		if (starts_with(line, name) && (line[length] == '\r' || line[length] == '\n' || line[length] == '\0')) {
			return true;
		}
	}
	return false;
}

// Copies the bundled presets this shelf never got, each one once so that deleted presets stay deleted.
// The record of the copied ones is kept next to the shelf folder.
void preset_shelf_deliver(char *shelf) {
	char *record_path = string("%spresets_delivered.txt", path_base_dir(shelf));
	char *record      = NULL;
	bool  exists      = iron_is_directory(shelf);
	if (!exists) {
		iron_create_directory(shelf);
	}
	else if (iron_file_exists(record_path)) {
		buffer_t *b = iron_load_blob(record_path);
		if (b != NULL) {
			record = calloc(1, b->length + 1);
			memcpy(record, b->buffer, b->length);
			iron_delete_blob(b);
		}
	}

	char *res     = string_copy("");
	bool  changed = !exists || record == NULL;
	for (i32 i = 0; i < (i32)(sizeof(preset_bundled) / sizeof(preset_bundled[0])); ++i) {
		char *name      = preset_bundled[i][0];
		bool  delivered = record != NULL ? preset_shelf_is_recorded(record, name) : exists && i < preset_bundled_first;
		if (!delivered) {
			delivered = preset_shelf_copy_bundled(shelf, i);
			changed |= delivered;
		}
		if (delivered) {
			char *next = string("%s%s\n", res, name);
			free(res);
			res = next;
		}
	}
	if (changed) {
		buffer_t b = {.buffer = (u8 *)res, .length = string_length(res)};
		iron_file_save_bytes(record_path, &b, 0);
	}
	free(res);
	free(record);
	free(record_path);
}

void preset_shelf_ensure(void) {
	char *path = preset_shelf_path();
	preset_shelf_deliver(path);
	free(path);
}

typedef struct {
	char          *path;
	preset_meta_t *meta;
} preset_shelf_entry_t;

static any_array_t *_preset_shelf_cache = NULL;

preset_meta_t *preset_shelf_meta(char *path) {
	if (_preset_shelf_cache == NULL) {
		_preset_shelf_cache = any_array_create(0);
	}
	for (i32 i = 0; i < _preset_shelf_cache->length; ++i) {
		preset_shelf_entry_t *e = _preset_shelf_cache->buffer[i];
		if (string_equals(e->path, path)) {
			return e->meta;
		}
	}
	preset_meta_t *meta = path_is_project(path) ? preset_meta_read_file(path) : NULL;
	if (meta == NULL) {
		meta = preset_meta_create(); // A file without metadata is an ordinary material
	}
	preset_shelf_entry_t *e = calloc(1, sizeof(preset_shelf_entry_t));
	e->path                 = string_copy(path);
	e->meta                 = meta;
	any_array_push(_preset_shelf_cache, e);
	return meta;
}

void preset_shelf_clear_cache(void) {
	if (_preset_shelf_cache == NULL) {
		return;
	}
	for (i32 i = 0; i < _preset_shelf_cache->length; ++i) {
		preset_shelf_entry_t *e = _preset_shelf_cache->buffer[i];
		free(e->path);
		preset_meta_free(e->meta);
		free(e);
	}
	array_free(_preset_shelf_cache);
	free(_preset_shelf_cache);
	_preset_shelf_cache = NULL;
}

char *preset_target_label(preset_meta_t *meta) {
	i32 target = preset_target(meta);
	return target == PRESET_TARGET_LAYER ? tr("Layer") : target == PRESET_TARGET_MASK ? tr("Mask") : tr("Both");
}

bool preset_matches_search(char *path, char *search) {
	preset_meta_t *meta   = preset_shelf_meta(path);
	i32            target = preset_target(meta);
	char          *words  = target == PRESET_TARGET_BOTH ? "layer mask both" : preset_target_names[target]; // Both is in every target search
	char          *text   = string_tmp("%s %s %s", words, preset_target_label(meta), meta->tags);
	return string_index_of(to_lower_case(text), to_lower_case(search)) >= 0;
}

static char      *_preset_save_name;
static char      *_preset_save_tags;
static i32        _preset_save_target;
static char      *_preset_save_info;

static bool preset_is_reserved_name(char *name) {
	char *reserved[] = {"CON", "PRN", "AUX", "NUL", "COM1", "COM2", "COM3", "COM4", "COM5", "COM6", "COM7", "COM8", "COM9",
	                    "LPT1", "LPT2", "LPT3", "LPT4", "LPT5", "LPT6", "LPT7", "LPT8", "LPT9"};
	for (i32 i = 0; i < (i32)(sizeof(reserved) / sizeof(reserved[0])); ++i) {
		if (string_equals(to_upper_case(name), reserved[i])) {
			return true;
		}
	}
	return false;
}

static char *preset_file_name(char *name) {
	char *res = string_copy(name);
	for (char *c = res; *c != '\0'; ++c) {
		if ((unsigned char)*c < 32 || strchr("\\/:*?\"<>|", *c) != NULL) {
			*c = '_';
		}
	}
	i32 len = string_length(res);
	while (len > 0 && (res[len - 1] == ' ' || res[len - 1] == '\t')) {
		res[--len] = '\0'; // Trim in place
	}
	if (string_equals(res, "")) {
		free(res);
		return string_copy("untitled");
	}
	if (preset_is_reserved_name(res)) {
		char *safe = string("_%s", res); // CON.arm is still a reserved device name
		free(res);
		return safe;
	}
	return res;
}

static char *preset_available_path(char *base) {
	char *path = string("%s.arm", base);
	for (i32 i = 2; iron_file_exists(path); ++i) {
		free(path);
		path = string("%s_%d.arm", base, i);
	}
	return path;
}

// Saves the current material as a preset, false when the file could not be written
bool preset_export(char *path, i32 target, char *tags) {
	preset_meta_t *meta = preset_meta_create();
	meta->target        = target;
	free(meta->tags);
	meta->tags = string_copy(tags != NULL ? tags : "");
	preset_meta_scan(meta, g_context->material->canvas);
	char *json = preset_meta_encode(meta);
	bool saved = export_arm_run_material_with_meta(path, json);
	free(json);
	preset_meta_free(meta);
	return saved;
}

// PRESET_TARGET_ value of layer, mask or both, -1 when unknown
i32 preset_target_from_name(char *name) {
	for (i32 i = 0; name != NULL && i < 3; ++i) {
		if (string_equals(name, preset_target_names[i])) {
			return i;
		}
	}
	return -1;
}

static void preset_save_on_next_frame(void *_) {
	preset_shelf_ensure();
	char *shelf = preset_shelf_path();
	char *file  = preset_file_name(_preset_save_name);
	char *base  = string("%s%s%s", shelf, PATH_SEP, file);
	free(shelf);
	free(file);
	char *path = preset_available_path(base);
	free(base);
	bool saved          = preset_export(path, _preset_save_target, _preset_save_tags);
	tab_browser_refresh = true;
	console_toast(saved ? tr("Preset saved") : tr("Preset could not be saved"));
	free(path);
	free(_preset_save_name);
	free(_preset_save_tags);
	free(_preset_save_info);
	_preset_save_name = NULL;
	_preset_save_tags = NULL;
	_preset_save_info = NULL;
}

static void preset_save_box_draw(void) {
	ui_text_input(&_preset_save_name, tr("Name"), UI_ALIGN_LEFT, true, true);
	ui_text_input(&_preset_save_tags, tr("Tags"), UI_ALIGN_LEFT, true, true);
	string_array_t *targets = (string_array_t *)any_array_create_from_raw_tmp((void *[]){tr("Layer"), tr("Mask"), tr("Both")}, 3);
	ui_inline_radio(&_preset_save_target, targets, UI_ALIGN_LEFT);
	if (!string_equals(_preset_save_info, "")) {
		ui_text(_preset_save_info, UI_ALIGN_LEFT, 0x00000000);
	}
	ui_row2();
	if (ui_icon_button(tr("Cancel"), ICON_CLOSE, UI_ALIGN_CENTER)) {
		ui_box_hide();
	}
	if (ui_icon_button(tr("Save"), ICON_CHECK, UI_ALIGN_CENTER)) {
		ui_box_hide();
		sys_notify_on_next_frame(&preset_save_on_next_frame, NULL);
	}
}

void preset_save_show(void) {
	preset_meta_t *meta = preset_meta_create();
	preset_meta_scan(meta, g_context->material->canvas);
	free(_preset_save_name);
	free(_preset_save_tags);
	free(_preset_save_info);
	_preset_save_name   = string_copy(g_context->material->canvas->name);
	_preset_save_tags   = string_copy("");
	_preset_save_target = PRESET_TARGET_BOTH;
	_preset_save_info   = string_copy("");
	if (meta->uses_bake_nodes) {
		free(_preset_save_info);
		_preset_save_info = string("%s\n", tr("Contains bake nodes"));
	}
	for (i32 i = 0; i < meta->layer_refs->length; ++i) {
		preset_layer_ref_t *ref  = meta->layer_refs->buffer[i];
		char               *prev = _preset_save_info;
		_preset_save_info        = string("%s%s: %s\n", prev, tr("Needs layer"), ref->name);
		free(prev);
	}
	i32 lines = (meta->uses_bake_nodes ? 1 : 0) + meta->layer_refs->length;
	preset_meta_free(meta);
	ui_box_show_custom(&preset_save_box_draw, 400, 260 + lines * 20, NULL, true, tr("Save as Preset"));
}
