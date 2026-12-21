#include "global.h"

// Smart material presets: metadata stored as one JSON string under the
// preset_meta key of a material .arm container

static char *preset_target_names[] = {"layer", "mask", "both"};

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
	json_encode_string("target", preset_target_names[meta->target]);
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
	map_free(m);
	return meta;
}

preset_meta_t *preset_meta_read(buffer_t *b) {
	char          *json = armpack_get_string(b, "preset_meta");
	preset_meta_t *meta = preset_meta_decode(json);
	free(json);
	return meta;
}

preset_meta_t *preset_meta_read_file(char *path) {
	buffer_t *b = iron_file_map(path);
	if (b == NULL) {
		return NULL;
	}
	preset_meta_t *meta = preset_meta_read(b);
	iron_file_unmap(b);
	return meta;
}
