#include "../global.h"

// Occlusion Texture bake on the cpu, walks the texels with the helpers of make_curvature.c

#define MAKE_OCCLUSION_RAYS      32
#define MAKE_OCCLUSION_MAX_RES   1024
#define MAKE_OCCLUSION_LEAF_SIZE 4
#define MAKE_OCCLUSION_MAX_DEPTH 32 // Halves the triangle count below this, so the traversal stack is bounded
#define MAKE_OCCLUSION_STACK     128

typedef struct make_occlusion_node {
	f32 lo[3];
	f32 hi[3];
	i32 first; // First triangle of a leaf, first child otherwise
	i32 count; // 0 when not a leaf
} make_occlusion_node_t;

typedef struct make_occlusion_scene {
	make_curvature_mesh_t  mesh;
	make_occlusion_node_t *nodes;
	i32                    node_count;
	i32                   *tris; // Triangles in leaf order
	i32                    tri_count;
	f32                   *pos; // World position per texel
	f32                    strength;
	f32                    distance;
	f32                    bias;
} make_occlusion_scene_t;

typedef struct make_occlusion_settings {
	u64 key;
	f32 strength;
	f32 radius;
	i32 res_x;
	i32 res_y;
} make_occlusion_settings_t;

static any_map_t *make_occlusion_baked = NULL; // Preview id -> settings the image was baked with

static f32 make_occlusion_centroid(make_occlusion_scene_t *s, i32 tri, i32 axis) {
	f32 *P = s->mesh.p + tri * 9;
	return (P[axis] + P[3 + axis] + P[6 + axis]) / 3.0;
}

static void make_occlusion_split(make_occlusion_scene_t *s, i32 id, i32 depth) {
	make_occlusion_node_t *n = &s->nodes[id];
	f32                    lo[3], hi[3]; // Centroid bounds
	for (i32 k = 0; k < 3; ++k) {
		n->lo[k] = lo[k] = 1e30;
		n->hi[k] = hi[k] = -1e30;
	}
	for (i32 i = n->first; i < n->first + n->count; ++i) {
		f32 *P = s->mesh.p + s->tris[i] * 9;
		for (i32 k = 0; k < 3; ++k) {
			n->lo[k] = fminf(n->lo[k], fminf(P[k], fminf(P[3 + k], P[6 + k])));
			n->hi[k] = fmaxf(n->hi[k], fmaxf(P[k], fmaxf(P[3 + k], P[6 + k])));
			f32 c    = make_occlusion_centroid(s, s->tris[i], k);
			lo[k]    = fminf(lo[k], c);
			hi[k]    = fmaxf(hi[k], c);
		}
	}
	if (n->count <= MAKE_OCCLUSION_LEAF_SIZE) {
		return;
	}

	i32 axis = 0;
	for (i32 k = 1; k < 3; ++k) {
		if (hi[k] - lo[k] > hi[axis] - lo[axis]) {
			axis = k;
		}
	}
	f32 middle = (lo[axis] + hi[axis]) * 0.5;
	i32 i      = n->first;
	i32 j      = n->first + n->count - 1;
	while (i <= j) {
		if (make_occlusion_centroid(s, s->tris[i], axis) < middle) {
			i++;
		}
		else {
			i32 t      = s->tris[i];
			s->tris[i] = s->tris[j];
			s->tris[j] = t;
			j--;
		}
	}
	i32 left = i - n->first;
	if (left == 0 || left == n->count || depth >= MAKE_OCCLUSION_MAX_DEPTH) {
		left = n->count / 2;
	}

	i32 child = s->node_count;
	s->node_count += 2;
	s->nodes[child].first     = n->first;
	s->nodes[child].count     = left;
	s->nodes[child + 1].first = n->first + left;
	s->nodes[child + 1].count = n->count - left;
	n->first                  = child;
	n->count                  = 0;
	make_occlusion_split(s, child, depth + 1);
	make_occlusion_split(s, child + 1, depth + 1);
}

static void make_occlusion_build(make_occlusion_scene_t *s) {
	s->tris = malloc(sizeof(i32) * math_max(s->mesh.count, 1));
	for (i32 t = 0; t < s->mesh.count; ++t) {
		f32 *P     = s->mesh.p + t * 9;
		f32  e1[3] = {P[3] - P[0], P[4] - P[1], P[5] - P[2]};
		f32  e2[3] = {P[6] - P[0], P[7] - P[1], P[8] - P[2]};
		f32  c[3]  = {e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2], e1[0] * e2[1] - e1[1] * e2[0]};
		if (c[0] * c[0] + c[1] * c[1] + c[2] * c[2] > 0.0) { // Has an area
			s->tris[s->tri_count++] = t;
		}
	}
	s->nodes          = calloc(math_max(s->tri_count * 2, 1), sizeof(make_occlusion_node_t));
	s->node_count     = 1;
	s->nodes[0].count = s->tri_count;
	if (s->tri_count > 0) {
		make_occlusion_split(s, 0, 0);
	}
}

static bool make_occlusion_hits_triangle(f32 *P, f32 *o, f32 *d, f32 distance) {
	f32 e1[3] = {P[3] - P[0], P[4] - P[1], P[5] - P[2]};
	f32 e2[3] = {P[6] - P[0], P[7] - P[1], P[8] - P[2]};
	f32 p[3]  = {d[1] * e2[2] - d[2] * e2[1], d[2] * e2[0] - d[0] * e2[2], d[0] * e2[1] - d[1] * e2[0]};
	f32 det   = e1[0] * p[0] + e1[1] * p[1] + e1[2] * p[2];
	if (det == 0.0) {
		return false;
	}
	f32 inv  = 1.0 / det;
	f32 s[3] = {o[0] - P[0], o[1] - P[1], o[2] - P[2]};
	f32 u    = (s[0] * p[0] + s[1] * p[1] + s[2] * p[2]) * inv;
	if (u < 0.0 || u > 1.0) {
		return false;
	}
	f32 q[3] = {s[1] * e1[2] - s[2] * e1[1], s[2] * e1[0] - s[0] * e1[2], s[0] * e1[1] - s[1] * e1[0]};
	f32 v    = (d[0] * q[0] + d[1] * q[1] + d[2] * q[2]) * inv;
	if (v < 0.0 || u + v > 1.0) {
		return false;
	}
	f32 t = (e2[0] * q[0] + e2[1] * q[1] + e2[2] * q[2]) * inv;
	return t > 0.0 && t < distance;
}

static bool make_occlusion_blocked(make_occlusion_scene_t *s, f32 *o, f32 *d) {
	if (s->tri_count == 0) {
		return false;
	}
	f32 inv[3] = {1.0 / d[0], 1.0 / d[1], 1.0 / d[2]};
	i32 stack[MAKE_OCCLUSION_STACK];
	i32 top      = 0;
	stack[top++] = 0;
	while (top > 0) {
		make_occlusion_node_t *n     = &s->nodes[stack[--top]];
		f32                    enter = 0.0;
		f32                    leave = s->distance;
		for (i32 k = 0; k < 3; ++k) {
			f32 a = (n->lo[k] - o[k]) * inv[k];
			f32 b = (n->hi[k] - o[k]) * inv[k];
			enter = fmaxf(enter, fminf(a, b));
			leave = fminf(leave, fmaxf(a, b));
		}
		if (enter > leave) {
			continue;
		}
		if (n->count == 0) {
			stack[top++] = n->first;
			stack[top++] = n->first + 1;
			continue;
		}
		for (i32 i = n->first; i < n->first + n->count; ++i) {
			if (make_occlusion_hits_triangle(s->mesh.p + s->tris[i] * 9, o, d, s->distance)) {
				return true;
			}
		}
	}
	return false;
}

static f32 make_occlusion_random(u32 *seed) {
	*seed ^= *seed << 13;
	*seed ^= *seed >> 17;
	*seed ^= *seed << 5;
	return (*seed & 0xffffff) / 16777216.0;
}

// Share of the sky above the texel that is open, 1 is fully open
static f32 make_occlusion_texel(void *data, f32 *p, f32 *n, f32 *face_n, i32 index) {
	make_occlusion_scene_t *s = data;
	memcpy(s->pos + index * 3, p, sizeof(f32) * 3);

	f32 a[3] = {fabsf(n[0]) > 0.9 ? 0.0 : 1.0, fabsf(n[0]) > 0.9 ? 1.0 : 0.0, 0.0};
	f32 t[3] = {a[1] * n[2] - a[2] * n[1], a[2] * n[0] - a[0] * n[2], a[0] * n[1] - a[1] * n[0]};
	make_curvature_norm(t);
	f32 b[3] = {n[1] * t[2] - n[2] * t[1], n[2] * t[0] - n[0] * t[2], n[0] * t[1] - n[1] * t[0]};
	f32 o[3] = {p[0] + face_n[0] * s->bias, p[1] + face_n[1] * s->bias, p[2] + face_n[2] * s->bias};

	// Spiral with a random start per texel, cosine weighted
	u32 seed    = (u32)(index + 1) * 2654435761u;
	f32 shift_r = make_occlusion_random(&seed);
	f32 shift_a = make_occlusion_random(&seed);
	i32 counted = 0;
	i32 blocked = 0;
	for (i32 i = 0; i < MAKE_OCCLUSION_RAYS; ++i) {
		f32 r2 = (i + shift_r) / MAKE_OCCLUSION_RAYS;
		f32 r  = sqrtf(r2);
		f32 z  = sqrtf(1.0 - r2);
		f32 an = (shift_a + i * 0.61803399) * 6.28318531;
		f32 x  = r * cosf(an);
		f32 y  = r * sinf(an);
		f32 d[3];
		for (i32 k = 0; k < 3; ++k) {
			d[k] = t[k] * x + b[k] * y + n[k] * z;
		}
		if (d[0] * face_n[0] + d[1] * face_n[1] + d[2] * face_n[2] <= 0.0) {
			continue; // Smooth normals lean over the edge of the flat triangle
		}
		counted++;
		blocked += make_occlusion_blocked(s, o, d);
	}
	f32 res = counted > 0 ? 1.0 - (f32)blocked / counted * s->strength : 1.0;
	return fminf(fmaxf(res, 0.0), 1.0);
}

// Averages the covered texels around each covered one. Neighbours far apart on the model are from another uv island.
static void make_occlusion_blur(make_occlusion_scene_t *s, f32 *out, u8 *mask, i32 w, i32 h) {
	f32  limit = s->mesh.diag * 0.02;
	f32 *src   = malloc(sizeof(f32) * w * h);
	memcpy(src, out, sizeof(f32) * w * h);
	for (i32 y = 0; y < h; ++y) {
		for (i32 x = 0; x < w; ++x) {
			i32 i = y * w + x;
			if (!mask[i]) {
				continue;
			}
			f32 *p     = s->pos + i * 3;
			f32  sum   = 0.0;
			i32  count = 0;
			for (i32 yy = math_max(y - 1, 0); yy <= math_min(y + 1, h - 1); ++yy) {
				for (i32 xx = math_max(x - 1, 0); xx <= math_min(x + 1, w - 1); ++xx) {
					i32  j = yy * w + xx;
					f32 *q = s->pos + j * 3;
					if (!mask[j] || fabsf(p[0] - q[0]) + fabsf(p[1] - q[1]) + fabsf(p[2] - q[2]) > limit) {
						continue;
					}
					sum += src[j];
					count++;
				}
			}
			out[i] = count > 0 ? sum / count : src[i];
		}
	}
	free(src);
}

// Mesh key plus the placement of every object
static u64 make_occlusion_key() {
	u64                    key  = make_curvature_objects_key();
	mesh_object_t_array_t *objs = g_project->_->paint_objects;
	for (i32 i = 0; i < objs->length; ++i) {
		u32 bits[16];
		memcpy(bits, &objs->buffer[i]->base->transform->world, sizeof(bits));
		for (i32 k = 0; k < 16; ++k) {
			key = (key ^ bits[k]) * 1099511628211ull;
		}
	}
	return key;
}

void make_occlusion_bake(ui_node_t *node, ui_node_canvas_t *group, ui_node_t_array_t *parents, char *id) {
	ui_node_canvas_t         *canvas = group != NULL ? group : g_context->material->canvas;
	make_occlusion_settings_t settings;
	memset(&settings, 0, sizeof(settings));
	settings.key      = make_occlusion_key();
	settings.strength = make_curvature_input(node, 0, canvas, parents, parents->length);
	settings.radius   = make_curvature_input(node, 1, canvas, parents, parents->length);
	settings.res_x    = math_min(math_floor(config_get_texture_res_x()), MAKE_OCCLUSION_MAX_RES);
	settings.res_y    = math_min(math_floor(config_get_texture_res_y()), MAKE_OCCLUSION_MAX_RES);
	i32 w             = settings.res_x;
	i32 h             = settings.res_y;

	// Settings the existing image was baked with
	if (make_occlusion_baked == NULL) {
		make_occlusion_baked = any_map_create();
	}
	make_occlusion_settings_t *baked = any_map_get(make_occlusion_baked, id);
	gpu_texture_t             *image = any_map_get(g_context->node_previews, id);
	any_array_push(g_context->node_previews_used, id);
	if (image != NULL && image->width == w && image->height == h && baked != NULL && memcmp(baked, &settings, sizeof(settings)) == 0) {
		return;
	}
	if (baked == NULL) {
		baked = calloc(1, sizeof(make_occlusion_settings_t));
		any_map_set(make_occlusion_baked, string_copy(id), baked);
	}
	memcpy(baked, &settings, sizeof(settings));

	make_occlusion_scene_t s = {.strength = settings.strength};
	make_curvature_read_mesh(&s.mesh, true);
	s.distance = s.mesh.diag * settings.radius;
	s.bias     = s.mesh.diag * 0.001;
	s.pos      = calloc(w * h * 3, sizeof(f32));
	make_occlusion_build(&s);

	f32                  *out     = calloc(w * h, sizeof(f32));
	u8                   *mask    = calloc(w * h, 1);
	make_curvature_eval_t e       = {.out = out, .mask = mask, .texel = &make_occlusion_texel, .data = &s};
	i32                   threads = math_max(1, math_min(iron_hardware_threads(), MAKE_CURVATURE_MAX_THREADS));
	i32                  *start;
	i32                  *tris = make_curvature_buckets(&s.mesh, h, &start);
	make_curvature_job_t  jobs[MAKE_CURVATURE_MAX_THREADS];
	for (i32 i = 0; i < threads; ++i) {
		jobs[i] = (make_curvature_job_t){.mesh = &s.mesh, .tris = tris, .start = start, .eval = &e, .w = w, .h = h, .index = i, .count = threads};
	}
	make_curvature_run(jobs, threads, make_curvature_raster_thread);
	free(tris);
	free(start);

	make_occlusion_blur(&s, out, mask, w, h);
	make_occlusion_blur(&s, out, mask, w, h);
	make_curvature_dilate(out, mask, w, h, math_max(g_config->dilate_radius, 4), jobs, threads);
	make_curvature_upload(out, w, h, id);

	free(out);
	free(mask);
	free(s.pos);
	free(s.nodes);
	free(s.tris);
	make_curvature_free_mesh(&s.mesh);
}
