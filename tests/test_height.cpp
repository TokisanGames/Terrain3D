// Copyright © 2023-2026 Cory Petkovsek, Roope Palmroos, and Contributors.

#include "map_sampler.h"
#include "terrain_3d.h"
#include "terrain_3d_data.h"
#include "terrain_3d_util.h"
#include "tests.h"

// Tests the height lookups in Terrain3DData against reference implementations below, which read
// the maps through the Godot API the slow, straightforward way, as Terrain3DData did before it had
// the region pointer table and MapSampler. Results must match exactly.
// Requires a loaded terrain with regions, eg. the demo.

namespace {

struct Reference {
	Terrain3D *terrain = nullptr;
	Dictionary regions;
	PackedInt32Array region_map;
	int region_size = 0;
	real_t vertex_spacing = 1.f;
};

Reference make_reference(Terrain3D *p_terrain) {
	Reference ref;
	ref.terrain = p_terrain;
	ref.regions = p_terrain->get_data()->get_regions_all();
	ref.region_map = p_terrain->get_data()->get_region_map();
	ref.region_size = p_terrain->get_region_size();
	ref.vertex_spacing = p_terrain->get_vertex_spacing();
	return ref;
}

Vector2i ref_world_to_vgrid(const Reference &p_ref, const Vector3 &p_pos) {
	return Vector2i(Math::floor(p_pos.x / p_ref.vertex_spacing), Math::floor(p_pos.z / p_ref.vertex_spacing));
}

Color ref_get_pixel(const Reference &p_ref, const MapType p_map_type, const Vector2i &p_vgrid) {
	const Vector2i region_loc = V2I_DIVIDE_FLOOR(p_vgrid, p_ref.region_size);
	Ref<Terrain3DRegion> region = p_ref.regions.get(region_loc, Variant());
	if (region.is_null() || region->is_deleted()) {
		return COLOR_NAN;
	}
	Ref<Image> map = region->get_map(p_map_type);
	if (map.is_null()) {
		return COLOR_NAN;
	}
	return map->get_pixel(Math::posmod(p_vgrid.x, p_ref.region_size), Math::posmod(p_vgrid.y, p_ref.region_size));
}

bool ref_has_region_vgrid(const Reference &p_ref, const Vector2i &p_vgrid) {
	Ref<Terrain3DRegion> region = p_ref.regions.get(V2I_DIVIDE_FLOOR(p_vgrid, p_ref.region_size), Variant());
	return region.is_valid() && !region->is_deleted();
}

bool ref_has_region(const Reference &p_ref, const Vector3 &p_pos) {
	const Vector2i region_loc = V2I_DIVIDE_FLOOR(ref_world_to_vgrid(p_ref, p_pos), p_ref.region_size);
	const int map_index = Terrain3DData::get_region_map_index(region_loc);
	return map_index >= 0 && p_ref.region_map[map_index] > 0;
}

real_t ref_get_region_blend(const Reference &p_ref, const Vector2 &p_uv2) {
	const Ref<Terrain3DMaterial> material = p_ref.terrain->get_material();
	if (!material.is_valid()) {
		return 0.f;
	}
	Variant var_rb = material->get("region_blend");
	if (var_rb.get_type() == Variant::NIL) {
		return 0.f;
	}
	const real_t region_blend = var_rb;
	auto check_region = [&](const Vector2 &uv2) -> real_t {
		int idx = Terrain3DData::get_region_map_index(Vector2i(Math::floor(uv2.x), Math::floor(uv2.y)));
		return (idx >= 0 && p_ref.region_map[idx] > 0) ? 1.f : 0.f;
	};
	Vector2 uv2 = p_uv2 - Vector2(0.5011f, 0.5011f);
	real_t a = check_region(uv2 + Vector2(0.0f, 1.0f));
	real_t b = check_region(uv2 + Vector2(1.0f, 1.0f));
	real_t c = check_region(uv2 + Vector2(1.0f, 0.0f));
	real_t d = check_region(uv2 + Vector2(0.0f, 0.0f));
	real_t blend_factor = 2.0f + 126.0f * (1.0f - region_blend);
	Vector2 f = Vector2(uv2.x - Math::floor(uv2.x), uv2.y - Math::floor(uv2.y));
	f.x = CLAMP(f.x, real_t(1e-8f), real_t(1.0f - 1e-8f));
	f.y = CLAMP(f.y, real_t(1e-8f), real_t(1.0f - 1e-8f));
	Vector2 w = Vector2(1.f / (1.f + Math::exp(blend_factor * Math::log((1.f - f.x) / f.x))),
			1.f / (1.f + Math::exp(blend_factor * Math::log((1.f - f.y) / f.y))));
	real_t blend = Math::lerp(Math::lerp(d, c, w.x), Math::lerp(a, b, w.x), w.y);
	return (1.f - blend) * 2.f;
}

real_t ref_get_modified_height(const Reference &p_ref, const Vector2i &p_vgrid) {
	float control = ref_get_pixel(p_ref, TYPE_CONTROL, p_vgrid).r;
	if (is_hole(control)) {
		return NAN;
	}
	real_t height = ref_get_pixel(p_ref, TYPE_HEIGHT, p_vgrid).r;
	const Ref<Terrain3DMaterial> material = p_ref.terrain->get_material();
	if (material.is_valid()) {
		const Terrain3DMaterial::WorldBackground bg_mode = material->get_world_background();
		if (bg_mode == Terrain3DMaterial::WorldBackground::FLAT || bg_mode == Terrain3DMaterial::WorldBackground::NOISE) {
			Variant var_gl = material->get("ground_level");
			Variant var_rb = material->get("region_blend");
			if (var_gl.get_type() == Variant::NIL || var_rb.get_type() == Variant::NIL) {
				return height;
			}
			const real_t ground_level = var_gl;
			const real_t region_texel_size = 1.f / real_t(p_ref.region_size);
			Vector2 uv2 = Vector2(p_vgrid) * region_texel_size;
			height = Math::lerp(height, ground_level, smoothstep(0.f, 1.f, ref_get_region_blend(p_ref, uv2)));
		}
	}
	return height;
}

real_t ref_get_surface_height(const Reference &p_ref, const Vector3 &p_pos) {
	Vector3 pos = p_pos;
	const real_t step = p_ref.vertex_spacing;
	pos.y = 0.f;
	Vector3 pos_round = pos.snapped(Vector3(step, 0.f, step));
	if ((pos - pos_round).length_squared() < 0.0001f) {
		return ref_get_modified_height(p_ref, ref_world_to_vgrid(p_ref, pos_round));
	}
	Vector2i v00 = ref_world_to_vgrid(p_ref, pos);
	real_t ht00 = ref_get_modified_height(p_ref, v00);
	Vector2i v01 = v00 + Vector2i(0, 1);
	real_t ht01 = ref_get_modified_height(p_ref, v01);
	Vector2i v10 = v00 + Vector2i(1, 0);
	real_t ht10 = ref_get_modified_height(p_ref, v10);
	Vector2i v11 = v00 + Vector2i(1, 1);
	real_t ht11 = ref_get_modified_height(p_ref, v11);
	return bilerp(ht00, ht01, ht10, ht11, Vector2(v00), Vector2(v11), v3v2(pos / step));
}

Vector3 ref_get_normal(const Reference &p_ref, const Vector3 &p_pos) {
	if (!ref_has_region(p_ref, p_pos) || is_hole(ref_get_pixel(p_ref, TYPE_CONTROL, ref_world_to_vgrid(p_ref, p_pos)).r)) {
		return V3_NAN;
	}
	const real_t step = p_ref.vertex_spacing;
	real_t h = ref_get_surface_height(p_ref, p_pos);
	if (!std::isfinite(h)) {
		return V3_NAN;
	}
	real_t hx = ref_get_surface_height(p_ref, p_pos + Vector3(step, 0.f, 0.f));
	if (!std::isfinite(hx)) {
		return V3_NAN;
	}
	real_t hz = ref_get_surface_height(p_ref, p_pos + Vector3(0.f, 0.f, step));
	if (!std::isfinite(hz)) {
		return V3_NAN;
	}
	Vector3 normal(h - hx, step, h - hz);
	normal.normalize();
	return normal;
}

real_t ref_get_mesh_vertex_height(const Reference &p_ref, const int32_t p_lod, const Terrain3DData::HeightFilter p_filter, const Vector2i &p_vgrid) {
	real_t height = ref_get_modified_height(p_ref, p_vgrid);
	if (p_filter == Terrain3DData::HEIGHT_FILTER_NEAREST || std::isnan(height)) {
		return height;
	}
	const int half = (1 << CLAMP(p_lod, 0, 8)) / 2;
	for (int32_t dx = -half; dx < half; ++dx) {
		for (int32_t dz = -half; dz < half; ++dz) {
			real_t h = ref_get_modified_height(p_ref, p_vgrid + Vector2i(dx, dz));
			if (std::isnan(h)) {
				return NAN;
			}
			height = MIN(height, h);
		}
	}
	return height;
}

// Returns true if p_point is the first place the ray meets the surface, or V3_MAX if it doesn't
bool ref_is_intersection(const Reference &p_ref, const Vector3 &p_src_pos, const Vector3 &p_direction, const Vector3 &p_point) {
	const Vector3 direction = p_direction.normalized();
	const real_t height = ref_get_surface_height(p_ref, p_src_pos);
	if (direction.y < -.99999f && std::isfinite(height)) {
		return p_point == Vector3(p_src_pos.x, height, p_src_pos.z);
	}
	if (height > p_src_pos.y) {
		return p_point == V3_MAX;
	}
	// Nothing is hit before the point
	const real_t tolerance = 0.02f;
	const real_t distance = p_point == V3_MAX ? 4000.f : p_src_pos.distance_to(p_point);
	for (real_t d = 0.f; d < distance - tolerance; d += .25f) {
		const Vector3 pos = p_src_pos + direction * d;
		if (pos.y < ref_get_surface_height(p_ref, pos) - tolerance) { // False if NAN
			return false;
		}
	}
	if (p_point == V3_MAX) {
		return true;
	}
	// The point is on the ray, and just past it is the surface
	const Vector3 past = p_point + direction * tolerance;
	return p_point.distance_to(p_src_pos + direction * distance) < tolerance && past.y <= ref_get_surface_height(p_ref, past) + tolerance;
}

bool same(const real_t p_a, const real_t p_b) {
	return p_a == p_b || (std::isnan(p_a) && std::isnan(p_b));
}

bool same(const Vector3 &p_a, const Vector3 &p_b) {
	return same(p_a.x, p_b.x) && same(p_a.y, p_b.y) && same(p_a.z, p_b.z);
}

// Compares bits, as control values can have the bit pattern of NaN
bool same_bits(const Color &p_a, const Color &p_b) {
	return as_uint(p_a.r) == as_uint(p_b.r) && as_uint(p_a.g) == as_uint(p_b.g) &&
			as_uint(p_a.b) == as_uint(p_b.b) && as_uint(p_a.a) == as_uint(p_b.a);
}

// Deterministic random numbers, so failures are reproducible
struct Random {
	uint32_t state = 12345;
	uint32_t next() {
		state = state * 1664525u + 1013904223u;
		return state >> 8;
	}
	real_t randf() { return real_t(next()) / real_t(1 << 24); }
	int randi(const int p_max) { return int(next() % uint32_t(p_max)); }
};

// Vertices to test: region edges and corners, where neighbors and world background blending
// matter, a sparse grid inside regions, and a margin outside of regions.
TypedArray<Vector2i> get_test_vertices(const Reference &p_ref, Random &p_rand) {
	TypedArray<Vector2i> vertices;
	const int size = p_ref.region_size;
	const int border = 8;
	Array locations = p_ref.regions.keys();
	for (const Vector2i &region_loc : locations) {
		const Vector2i origin = region_loc * size;
		for (int z = -border; z < size + border; z++) {
			for (int x = -border; x < size + border; x++) {
				const bool edge = x < border || z < border || x >= size - border || z >= size - border;
				if (edge || p_rand.randi(97) == 0) {
					vertices.push_back(origin + Vector2i(x, z));
				}
			}
		}
	}
	return vertices;
}

struct Mismatches {
	String name;
	int count = 0;
	int tested = 0;

	void check(const bool p_same, const Variant &p_where, const Variant &p_expected, const Variant &p_got) {
		tested++;
		if (!p_same) {
			if (count < 5) {
				UtilityFunctions::print("  ", name, " mismatch at ", p_where, ": expected ", p_expected, ", got ", p_got);
			}
			count++;
		}
	}
	void report() {
		EXPECT_TRUE(count == 0);
		if (count > 0) {
			UtilityFunctions::print("  ", name, ": ", count, " of ", tested, " lookups differ");
		}
	}
};

void compare_heights(Terrain3D *p_terrain, const String &p_label) {
	Terrain3DData *data = p_terrain->get_data();
	const Reference ref = make_reference(p_terrain);
	Random rand;
	const TypedArray<Vector2i> vertices = get_test_vertices(ref, rand);
	const real_t vs = ref.vertex_spacing;

	Mismatches modified{ p_label + String(" get_modified_height") };
	Mismatches surface{ p_label + String(" get_surface_height") };
	Mismatches normal{ p_label + String(" get_normal") };
	Mismatches mesh_vertex{ p_label + String(" get_mesh_vertex_height") };
	Mismatches sampler_modified{ p_label + String(" MapSampler::get_modified_height") };
	Mismatches control{ p_label + String(" MapSampler::get_control") };
	Mismatches pixel{ p_label + String(" MapSampler::get_pixel") };
	Mismatches intersection{ p_label + String(" get_intersection") };

	MapSampler sampler(data);
	for (int i = 0; i < vertices.size(); i++) {
		const Vector2i vgrid = vertices[i];
		const real_t expected = ref_get_modified_height(ref, vgrid);
		modified.check(same(expected, data->get_modified_height(vgrid)), vgrid, expected, data->get_modified_height(vgrid));
		const real_t sampled = sampler.get_modified_height(vgrid);
		sampler_modified.check(same(expected, sampled), vgrid, expected, sampled);
		const bool exp_valid = ref_has_region_vgrid(ref, vgrid);
		const uint32_t exp_control = exp_valid ? as_uint(float(ref_get_pixel(ref, TYPE_CONTROL, vgrid).r)) : 0;
		uint32_t got_control = 0;
		const bool got_valid = sampler.get_control(vgrid, got_control);
		control.check(exp_valid == got_valid && exp_control == got_control, vgrid, int64_t(exp_control), int64_t(got_control));
		// Pixels must match Image::get_pixel() exactly, for every map
		for (const MapType map_type : { TYPE_HEIGHT, TYPE_CONTROL, TYPE_COLOR }) {
			const Color exp_pixel = ref_get_pixel(ref, map_type, vgrid);
			const Color got_pixel = sampler.get_pixel(map_type, vgrid);
			pixel.check(same_bits(exp_pixel, got_pixel), vgrid, exp_pixel, got_pixel);
		}

		// Every 16th vertex, test interpolated positions, normals, and mesh vertices
		if (i % 16 != 0) {
			continue;
		}
		const Vector3 on_vertex(vgrid.x * vs, 0.f, vgrid.y * vs);
		const Vector3 between = on_vertex + Vector3(rand.randf() * vs, 0.f, rand.randf() * vs);
		for (const Vector3 &pos : { on_vertex, between }) {
			const real_t exp_surface = ref_get_surface_height(ref, pos);
			const real_t got_surface = data->get_surface_height(pos);
			surface.check(same(exp_surface, got_surface), pos, exp_surface, got_surface);
			const Vector3 exp_normal = ref_get_normal(ref, pos);
			const Vector3 got_normal = data->get_normal(pos);
			normal.check(same(exp_normal, got_normal), pos, exp_normal, got_normal);
		}
		const int lod = rand.randi(4);
		const Terrain3DData::HeightFilter filter = Terrain3DData::HeightFilter(rand.randi(2));
		const real_t exp_mesh = ref_get_mesh_vertex_height(ref, lod, filter, vgrid);
		const real_t got_mesh = sampler.get_mesh_vertex_height(lod, filter, vgrid);
		mesh_vertex.check(same(exp_mesh, got_mesh), vgrid, exp_mesh, got_mesh);
	}

	// Raymarched intersections from above the terrain, including straight down
	for (int i = 0; i < 40; i++) {
		const Vector2i vgrid = vertices[rand.randi(vertices.size())];
		const Vector3 src(vgrid.x * vs, 0.f, vgrid.y * vs);
		const real_t ground = ref_get_surface_height(ref, src);
		const Vector3 src_pos = src + Vector3(0.f, (std::isfinite(ground) ? ground : 0.f) + 2.f + rand.randf() * 60.f, 0.f);
		const Vector3 direction = (i % 8 == 0) ? Vector3(0.f, -1.f, 0.f) : Vector3(rand.randf() - .5f, -.2f - rand.randf(), rand.randf() - .5f);
		const Vector3 got = p_terrain->get_intersection(src_pos, direction, false);
		intersection.check(ref_is_intersection(ref, src_pos, direction, got), src_pos, "the first point on the surface", got);
	}

	// Bulk reads of rects of various sizes, spanning region edges and empty space
	Mismatches bulk{ p_label + String(" get_modified_heights") };
	Array locations = ref.regions.keys();
	for (int i = 0; i < 12 && !locations.is_empty(); i++) {
		const Vector2i region_loc = locations[rand.randi(locations.size())];
		const int width = (i == 0) ? 1 : 1 + rand.randi(ref.region_size + 1);
		const int height = (i == 0) ? 1 : 1 + rand.randi(ref.region_size + 1);
		const Vector2i position = region_loc * ref.region_size + Vector2i(rand.randi(ref.region_size), rand.randi(ref.region_size)) - Vector2i(width, height) / 2;
		const Rect2i rect(position, Vector2i(width, height));
		const PackedRealArray heights = data->get_modified_heights(rect);
		bulk.check(heights.size() == width * height, rect, width * height, heights.size());
		if (heights.size() != width * height) {
			continue;
		}
		for (int z = 0; z < height; z++) {
			for (int x = 0; x < width; x++) {
				const Vector2i vgrid = position + Vector2i(x, z);
				const real_t expected = ref_get_modified_height(ref, vgrid);
				bulk.check(same(expected, heights[z * width + x]), vgrid, expected, heights[z * width + x]);
			}
		}
	}
	bulk.check(data->get_modified_heights(Rect2i(0, 0, 0, 5)).is_empty(), "empty rect", 0, 0);

	UtilityFunctions::print("  ", p_label, ": compared ", modified.tested, " vertices, ", surface.tested, " positions, ",
			bulk.tested, " bulk vertices");
	modified.report();
	sampler_modified.report();
	surface.report();
	normal.report();
	mesh_vertex.report();
	bulk.report();
	control.report();
	pixel.report();
	intersection.report();
}

// Punches holes at random vertices in regions and returns their positions and original control values
Dictionary add_holes(Terrain3D *p_terrain, const int p_count) {
	Terrain3DData *data = p_terrain->get_data();
	const int size = p_terrain->get_region_size();
	const real_t vs = p_terrain->get_vertex_spacing();
	TypedArray<Vector2i> locations = data->get_region_locations();
	Dictionary originals;
	Random rand;
	rand.state = 999;
	for (int i = 0; i < p_count && locations.size() > 0; i++) {
		const Vector2i region_loc = locations[rand.randi(locations.size())];
		// Favor region edges
		const int x = (i % 2 == 0) ? rand.randi(size) : (rand.randi(2) == 0 ? rand.randi(3) : size - 1 - rand.randi(3));
		const int z = rand.randi(size);
		const Vector3 pos = Vector3((region_loc.x * size + x) * vs, 0.f, (region_loc.y * size + z) * vs);
		if (!originals.has(pos)) {
			originals[pos] = data->get_pixel(TYPE_CONTROL, pos);
		}
		data->set_control_hole(pos, true);
	}
	return originals;
}

// Fills a region's color map with random values, then checks every pixel the sampler and
// Terrain3DData read against Image::get_pixel(). The map is restored after.
void test_color_pixels(Terrain3D *p_terrain) {
	Terrain3DData *data = p_terrain->get_data();
	const Vector2i region_loc = data->get_region_locations()[0];
	Ref<Terrain3DRegion> region = data->get_region(region_loc);
	Ref<Image> map = region->get_map(TYPE_COLOR);
	EXPECT_TRUE(map.is_valid());
	if (map.is_null()) {
		return;
	}
	const Ref<Image> original = map->duplicate();
	const int size = p_terrain->get_region_size();
	Random rand;
	rand.state = 4321;
	PackedByteArray bytes;
	bytes.resize(size * size * 4);
	for (int i = 0; i < bytes.size(); i++) {
		bytes.set(i, uint8_t(rand.randi(256)));
	}
	map->set_data(size, size, false, Image::FORMAT_RGBA8, bytes);

	Mismatches pixel{ String("Color MapSampler::get_pixel") };
	Mismatches color{ String("Color get_color/get_roughness") };
	MapSampler sampler(data);
	const real_t vs = p_terrain->get_vertex_spacing();
	for (int z = 0; z < size; z++) {
		for (int x = 0; x < size; x++) {
			const Vector2i vgrid = region_loc * size + Vector2i(x, z);
			const Color expected = map->get_pixel(x, z);
			const Color got = sampler.get_pixel(TYPE_COLOR, vgrid);
			pixel.check(same_bits(expected, got), vgrid, expected, got);
			const Vector3 pos(vgrid.x * vs, 0.f, vgrid.y * vs);
			const Color got_color = data->get_color(pos);
			const real_t got_roughness = data->get_roughness(pos);
			const bool ok = got_color == Color(expected.r, expected.g, expected.b, 1.f) && got_roughness == expected.a;
			color.check(ok, vgrid, expected, Color(got_color.r, got_color.g, got_color.b, got_roughness));
		}
	}
	pixel.report();
	color.report();
	region->set_map(TYPE_COLOR, original);
}

void restore_holes(Terrain3D *p_terrain, const Dictionary &p_originals) {
	Terrain3DData *data = p_terrain->get_data();
	Array positions = p_originals.keys();
	for (const Vector3 &pos : positions) {
		data->set_pixel(TYPE_CONTROL, pos, p_originals[pos]);
	}
}

void test_region_ptrs(Terrain3D *p_terrain) {
	Terrain3DData *data = p_terrain->get_data();
	EXPECT_TRUE(data->validate_region_ptrs());

	// Every location matches the dictionary, including out of bounds
	Dictionary regions = data->get_regions_all();
	int mismatches = 0;
	for (int y = -Terrain3DData::REGION_MAP_SIZE; y < Terrain3DData::REGION_MAP_SIZE; y++) {
		for (int x = -Terrain3DData::REGION_MAP_SIZE; x < Terrain3DData::REGION_MAP_SIZE; x++) {
			const Vector2i loc(x, y);
			Ref<Terrain3DRegion> expected = regions.get(loc, Variant());
			mismatches += (data->get_region_ptr(loc) != expected.ptr()) ? 1 : 0;
			mismatches += (data->get_region(loc) != expected) ? 1 : 0;
		}
	}
	EXPECT_TRUE(mismatches == 0);

	// A copy can't desync the table
	regions[Vector2i(0, 0)] = Variant();
	regions.clear();
	EXPECT_TRUE(data->validate_region_ptrs());

	// Find an empty location, then add and remove a region there
	Vector2i empty_loc = V2I_MAX;
	for (int i = 0; i < Terrain3DData::REGION_MAP_SIZE * Terrain3DData::REGION_MAP_SIZE; i++) {
		const Vector2i loc(i % Terrain3DData::REGION_MAP_SIZE - 16, i / Terrain3DData::REGION_MAP_SIZE - 16);
		if (!data->get_regions_all().has(loc)) {
			empty_loc = loc;
			break;
		}
	}
	EXPECT_TRUE(empty_loc != V2I_MAX);
	if (empty_loc == V2I_MAX) {
		return;
	}
	Ref<Terrain3DRegion> region = data->add_region_blank(empty_loc, false);
	EXPECT_TRUE(region.is_valid() && data->get_region_ptr(empty_loc) == region.ptr());
	EXPECT_TRUE(data->validate_region_ptrs());
	data->remove_region(region, false); // Marks deleted, but keeps it in _regions until saved
	EXPECT_TRUE(data->get_region_ptr(empty_loc) == region.ptr() && region->is_deleted());
	EXPECT_TRUE(data->validate_region_ptrs());
	// Saving a deleted region erases it. The directory doesn't exist, so no files are touched.
	data->save_region(empty_loc, "user://terrain3d_tests_nonexistent");
	EXPECT_TRUE(data->get_region_ptr(empty_loc) == nullptr);
	EXPECT_TRUE(data->validate_region_ptrs());
	data->update_maps(TYPE_MAX, true, false);
}

void time_lookups(Terrain3D *p_terrain) {
	Terrain3DData *data = p_terrain->get_data();
	const Reference ref = make_reference(p_terrain);
	TypedArray<Vector2i> locations = data->get_region_locations();
	if (locations.is_empty()) {
		return;
	}
	const Vector2i origin = Vector2i(locations[0]) * ref.region_size;
	const int size = MIN(ref.region_size, 256);
	Time *time = Time::get_singleton();
	volatile real_t sink = 0.f;

	uint64_t start = time->get_ticks_usec();
	for (int z = 0; z < size; z++) {
		for (int x = 0; x < size; x++) {
			sink = sink + ref_get_modified_height(ref, origin + Vector2i(x, z));
		}
	}
	const uint64_t ref_usec = time->get_ticks_usec() - start;

	start = time->get_ticks_usec();
	for (int z = 0; z < size; z++) {
		for (int x = 0; x < size; x++) {
			sink = sink + data->get_modified_height(origin + Vector2i(x, z));
		}
	}
	const uint64_t data_usec = time->get_ticks_usec() - start;

	start = time->get_ticks_usec();
	MapSampler sampler(data);
	for (int z = 0; z < size; z++) {
		for (int x = 0; x < size; x++) {
			sink = sink + sampler.get_modified_height(origin + Vector2i(x, z));
		}
	}
	const uint64_t sampler_usec = time->get_ticks_usec() - start;

	start = time->get_ticks_usec();
	const PackedRealArray heights = data->get_modified_heights(Rect2i(origin, V2I(size)));
	const uint64_t bulk_usec = time->get_ticks_usec() - start;

	UtilityFunctions::print("  Timing ", size * size, " modified heights: reference ", ref_usec, " us, get_modified_height() ",
			data_usec, " us, MapSampler ", sampler_usec, " us, get_modified_heights() ", bulk_usec, " us");
}

// Times baking a mesh of the whole terrain
void time_bake_mesh(Terrain3D *p_terrain) {
	Time *time = Time::get_singleton();
	const uint64_t start = time->get_ticks_usec();
	Ref<Mesh> mesh = p_terrain->bake_mesh(4, Terrain3DData::HEIGHT_FILTER_MINIMUM);
	const uint64_t usec = time->get_ticks_usec() - start;
	UtilityFunctions::print("  Timing bake_mesh(4, HEIGHT_FILTER_MINIMUM): ", usec / 1000, " ms");
}

// Times building collision for the whole terrain, then restores the original mode
void time_collision(Terrain3D *p_terrain) {
	Terrain3DCollision *collision = p_terrain->get_collision();
	const Terrain3DCollision::CollisionMode original_mode = collision->get_mode();
	collision->set_mode(Terrain3DCollision::FULL_GAME);
	Time *time = Time::get_singleton();
	const uint64_t start = time->get_ticks_usec();
	collision->build();
	const uint64_t usec = time->get_ticks_usec() - start;
	UtilityFunctions::print("  Timing FULL_GAME collision build of ", p_terrain->get_data()->get_region_count(), " regions: ", usec / 1000, " ms");
	collision->set_mode(original_mode);
}

// Finds an intersection by checking the surface height every centimeter
Vector3 ref_intersection(const Terrain3D *p_terrain, const Vector3 &p_src_pos, const Vector3 &p_direction, const real_t p_distance) {
	for (int i = 1; i * 0.01f < p_distance; i++) {
		const Vector3 point = p_src_pos + p_direction * (i * 0.01f);
		if (point.y <= p_terrain->get_data()->get_surface_height(point)) {
			return point;
		}
	}
	return V3_MAX;
}

void test_intersection(Terrain3D *p_terrain, const real_t p_vertex_spacing) {
	Terrain3D *terrain = Terrain3DTests::create_test_terrain(p_terrain, 64, p_vertex_spacing);
	Terrain3DData *data = terrain->get_data();
	// Leaves a gap at -1,0, and regions on both sides of the origin
	for (const Vector2i &loc : { Vector2i(0, 0), Vector2i(1, 0), Vector2i(0, 1), Vector2i(-2, 0), Vector2i(0, -1) }) {
		Terrain3DTests::add_test_region(terrain, loc);
	}
	const real_t vs = p_vertex_spacing;

	// Rays in all directions match a brute force search, hits and misses
	const real_t distance = 200.f * MAX(vs, real_t(1.f));
	int hits = 0;
	int wrong = 0;
	for (int i = 0; i < 48; i++) {
		const real_t angle = i * 0.77f;
		const Vector3 src(real_t(20 + i) * vs, 24.f + (i % 5), real_t(50 - i) * vs);
		const Vector3 dir = Vector3(Math::cos(angle) * vs, -0.2f - 0.1f * (i % 7), Math::sin(angle) * vs).normalized();
		const Vector3 expected = ref_intersection(terrain, src, dir, distance);
		const Vector3 actual = terrain->get_intersection(src, dir);
		if (expected == V3_MAX) {
			wrong += (actual != V3_MAX && actual.distance_to(src) < distance - 1.f) ? 1 : 0;
		} else {
			hits++;
			wrong += actual.distance_to(expected) > 0.03f ? 1 : 0;
		}
	}
	EXPECT_TRUE(hits > 20);
	EXPECT_EQ(wrong, 0);

	// The point is on the surface
	const Vector3 point = terrain->get_intersection(Vector3(10.f * vs, 40.f, 10.f * vs), Vector3(vs, -1.f, .7f * vs));
	EXPECT_NEAR(point.y, data->get_surface_height(point), 1e-3);

	// A ridge one vertex wide is hit, even if its height was set by a script
	const Vector3 ridge(40.f * vs, 0.f, 30.f * vs);
	data->set_height(ridge + Vector3(.5f * vs, 0.f, .5f * vs), 200.f);
	const Vector3 ridge_point = terrain->get_intersection(Vector3(5.f * vs, 190.f, 30.f * vs), Vector3(1.f, 0.f, 0.f));
	EXPECT_NEAR(ridge_point.x, ridge.x, vs);
	EXPECT_NEAR(ridge_point.y, 190.f, 1e-3);

	// Crosses the gap and areas without regions
	const Vector3 across = terrain->get_intersection(Vector3(-190.f * vs, 100.f, 30.f * vs), Vector3(190.f * vs + 10.f * vs, -100.f, 0.f));
	EXPECT_TRUE(across != V3_MAX && across.x > 0.f);

	// Holes are passed through
	const Vector3 src(20.5f * vs, 50.f, 20.5f * vs);
	const Vector3 slanted(0.01f, -1.f, 0.f);
	EXPECT_TRUE(terrain->get_intersection(src, slanted) != V3_MAX);
	for (const Vector2i &v : { Vector2i(20, 20), Vector2i(21, 20), Vector2i(20, 21), Vector2i(21, 21) }) {
		data->set_control_hole(Vector3((v.x + .5f) * vs, 0.f, (v.y + .5f) * vs), true);
	}
	const Vector3 through = terrain->get_intersection(src, slanted);
	EXPECT_TRUE(through == V3_MAX || through.y < data->get_height(Vector3(23.f * vs, 0.f, 20.f * vs)) - 5.f);

	// No intersection
	EXPECT_EQ(terrain->get_intersection(Vector3(10.f, 50.f, 10.f), Vector3(0.3f, 1.f, 0.f)), V3_MAX);
	EXPECT_EQ(terrain->get_intersection(Vector3(10.f, -50.f, 10.f), Vector3(1.f, -1.f, 0.f)), V3_MAX);
	EXPECT_EQ(terrain->get_intersection(Vector3(1e20f, 50.f, 10.f), Vector3(1.f, -1.f, 0.f)), V3_MAX);
	Terrain3DTests::free_test_terrain(terrain);
}

} // namespace

void test_height(Terrain3D *p_terrain) {
	EXPECT_TRUE(p_terrain && p_terrain->get_data() && p_terrain->get_data()->get_region_count() > 0);
	if (!p_terrain || !p_terrain->get_data() || p_terrain->get_data()->get_region_count() == 0) {
		return;
	}

	// Compare against the reference in each world background mode, with and without holes
	Ref<Terrain3DMaterial> material = p_terrain->get_material();
	const Terrain3DMaterial::WorldBackground original_bg = material->get_world_background();
	const Terrain3DMaterial::WorldBackground modes[] = {
		Terrain3DMaterial::WorldBackground::NONE,
		Terrain3DMaterial::WorldBackground::FLAT,
		Terrain3DMaterial::WorldBackground::NOISE,
	};
	const char *names[] = { "NONE", "FLAT", "NOISE" };
	for (int i = 0; i < 3; i++) {
		material->set_world_background(modes[i]);
		if (modes[i] != Terrain3DMaterial::WorldBackground::NONE && material->get("region_blend").get_type() == Variant::NIL) {
			UtilityFunctions::print("  Warning: shader parameters unavailable, so world background blending isn't tested. Run without --headless.");
		}
		compare_heights(p_terrain, names[i]);
	}
	Dictionary holes = add_holes(p_terrain, 200);
	compare_heights(p_terrain, "NOISE+holes");
	restore_holes(p_terrain, holes);
	material->set_world_background(original_bg);
	test_color_pixels(p_terrain);

	time_lookups(p_terrain);
	time_collision(p_terrain);
	time_bake_mesh(p_terrain);
	test_region_ptrs(p_terrain);

	test_intersection(p_terrain, 1.f);
	test_intersection(p_terrain, 0.3f);
	test_intersection(p_terrain, 2.5f);
}
