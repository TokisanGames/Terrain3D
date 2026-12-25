// Copyright © 2023-2026 Cory Petkovsek, Roope Palmroos, and Contributors.

#include "terrain_3d.h"
#include "terrain_3d_assets.h"
#include "terrain_3d_collision.h"
#include "terrain_3d_data.h"
#include "terrain_3d_instancer.h"
#include "tests.h"

using namespace Terrain3DTests;

// Tests that shifting the origin moves the terrain without changing its data

namespace {

constexpr int SIZE = 64;

bool same(const real_t p_a, const real_t p_b, const real_t p_tolerance) {
	return std::isnan(p_a) ? std::isnan(p_b) : std::abs(p_a - p_b) <= p_tolerance;
}

// Shape transforms, for comparing collision before and after
LocalVector<Transform3D> get_shapes(const Terrain3D *p_terrain) {
	PhysicsServer3D *ps = PhysicsServer3D::get_singleton();
	const RID body = p_terrain->get_collision()->get_rid();
	LocalVector<Transform3D> shapes;
	for (int i = 0; i < ps->body_get_shape_count(body); i++) {
		shapes.push_back(ps->body_get_shape_transform(body, i));
	}
	return shapes;
}

// Returns the number of shapes that didn't move by exactly p_shift. Unplaced shapes should stay put.
int count_wrong_shapes(const Terrain3D *p_terrain, const LocalVector<Transform3D> &p_before, const Vector3 &p_shift, int &r_placed) {
	const LocalVector<Transform3D> after = get_shapes(p_terrain);
	int wrong = after.size() != p_before.size() ? 1 : 0;
	r_placed = 0;
	for (uint32_t i = 0; i < MIN(after.size(), p_before.size()); i++) {
		const bool placed = p_before[i].origin.x < 1e20f;
		r_placed += placed;
		const Vector3 expected = p_before[i].origin + (placed ? p_shift : V3_ZERO);
		wrong += !after[i].origin.is_equal_approx(expected) || !after[i].basis.is_equal_approx(p_before[i].basis);
	}
	return wrong;
}

void test_positions(Terrain3D *p_terrain, const real_t p_spacing) {
	Terrain3D *terrain = create_test_terrain(p_terrain, SIZE, p_spacing);
	Terrain3DData *data = terrain->get_data();
	add_test_region(terrain, Vector2i(0, 0));
	add_test_region(terrain, Vector2i(1, 0));
	add_test_region(terrain, Vector2i(-1, -1));
	data->set_control_hole(Vector3(10.f, 0.f, 10.f) * p_spacing, true);
	const real_t width = SIZE * p_spacing;
	const TypedArray<Vector2i> locations = data->get_region_locations().duplicate();
	const PackedInt32Array region_map = data->get_region_map();
	for (const Vector2i &loc : locations) {
		data->get_region_ptr(loc)->set_modified(false);
	}

	// Positions on, between, and outside of vertices and regions
	PackedVector3Array points;
	for (int i = 0; i < 400; i++) {
		points.push_back(Vector3((i % 20) * 0.171f - 1.2f, 0.f, (i / 20) * 0.137f - 1.2f) * width);
	}
	PackedRealArray heights;
	PackedVector3Array normals, textures;
	for (const Vector3 &p : points) {
		heights.push_back(data->get_surface_height(p));
		normals.push_back(data->get_normal(p));
		textures.push_back(data->get_texture_id(p));
	}
	// Between vertices, so rounding can't add or remove a row
	const AABB nav_aabb(Vector3(5.5f, -100.f, 5.5f) * p_spacing, Vector3(20.f, 200.f, 20.f) * p_spacing);
	const PackedVector3Array faces = terrain->generate_nav_mesh_source_geometry(nav_aabb, false);
	EXPECT_TRUE(faces.size() > 0);

	// Includes a return to the start, and shifts further than the region map
	const Vector2 shifts[] = { Vector2(-1.f, 0.f), Vector2(3.f, -2.f), Vector2(-40.f, 25.f), Vector2(38.f, -23.f) };
	Vector2 total_regions;
	for (const Vector2 &regions : shifts) {
		const Vector3 shift = v2v3(regions) * width;
		EXPECT_TRUE(terrain->shift_origin(shift).is_equal_approx(shift));
		total_regions += regions;
		const Vector3 total = v2v3(total_regions) * width;
		EXPECT_TRUE(terrain->get_origin_shift().is_equal_approx(total));
		int wrong = 0;
		for (int i = 0; i < points.size(); i++) {
			// Off vertex samples lose some precision as positions get larger
			const Vector3 p = points[i] + total;
			wrong += !same(heights[i], data->get_surface_height(p), 0.02f);
			wrong += !same(normals[i].y, data->get_normal(p).y, 0.02f);
			wrong += !same(textures[i].x, data->get_texture_id(p).x, 0.f);
		}
		EXPECT_EQ(wrong, 0);

		// Vertices round trip exactly
		wrong = 0;
		for (int i = -SIZE; i < SIZE * 2; i++) {
			const Vector2i vgrid(i, i / 2);
			const Vector3 half_vertex = Vector3(.5f, 0.f, .5f) * p_spacing; // Avoid the edge between vertices
			wrong += data->world_to_vgrid(data->vgrid_to_world(vgrid) + half_vertex) != vgrid;
		}
		EXPECT_EQ(wrong, 0);

		const PackedVector3Array new_faces = terrain->generate_nav_mesh_source_geometry(AABB(nav_aabb.position + total, nav_aabb.size), false);
		EXPECT_EQ(new_faces.size(), faces.size());
		wrong = 0;
		for (int i = 0; i < MIN(faces.size(), new_faces.size()); i++) {
			wrong += new_faces[i].distance_to(faces[i] + total) > 0.001f;
		}
		EXPECT_EQ(wrong, 0);
	}
	EXPECT_EQ(terrain->get_origin_shift(), V3_ZERO);

	// The data hasn't changed, so nothing needs saving
	EXPECT_EQ(data->get_region_locations(), locations);
	EXPECT_EQ(data->get_region_map(), region_map);
	for (const Vector2i &loc : locations) {
		EXPECT_FALSE(data->get_region_ptr(loc)->is_modified());
	}

	// Edits after a shift go to the right vertex
	const Vector3 shift = terrain->shift_origin(Vector3(-5.f, 0.f, 7.f) * width);
	data->set_height(Vector3(20.f, 0.f, 30.f) * p_spacing + shift, 77.f);
	EXPECT_EQ(data->get_region_ptr(Vector2i(0, 0))->get_height_map()->get_pixel(20, 30).r, 77.f);
	free_test_terrain(terrain);
}

void test_bad_input(Terrain3D *p_terrain) {
	Terrain3D *terrain = create_test_terrain(p_terrain, SIZE);
	add_test_region(terrain, Vector2i(0, 0));

	// Rounds to the nearest region, ignores Y, and reports what was applied
	EXPECT_EQ(terrain->shift_origin(Vector3(-100.f, 50.f, 31.f)), Vector3(-128.f, 0.f, 0.f));
	EXPECT_EQ(terrain->shift_origin(Vector3(20.f, 0.f, -20.f)), V3_ZERO);
	{
		ExpectErrors expect;
		EXPECT_EQ(terrain->shift_origin(V3_NAN), V3_ZERO);
		EXPECT_EQ(terrain->shift_origin(Vector3(INFINITY, 0.f, 0.f)), V3_ZERO);
		EXPECT_EQ(terrain->shift_origin(Vector3(0.f, 0.f, 1e20f)), V3_ZERO);
	}
	EXPECT_EQ(terrain->get_origin_shift(), Vector3(-128.f, 0.f, 0.f));
	free_test_terrain(terrain);
}

void test_shapes(Terrain3D *p_terrain, const real_t p_spacing) {
	Terrain3D *terrain = create_test_terrain(p_terrain, SIZE, p_spacing);
	Terrain3DCollision *collision = terrain->get_collision();
	add_test_region(terrain, Vector2i(0, 0));
	add_test_region(terrain, Vector2i(-1, 0));
	Node3D *target = memnew(Node3D);
	terrain->add_child(target);
	terrain->set_collision_target(target);
	target->set_global_position(Vector3(5.f, 0.f, 5.f));

	const Terrain3DCollision::CollisionMode modes[] = { Terrain3DCollision::FULL_GAME, Terrain3DCollision::DYNAMIC_GAME };
	for (const Terrain3DCollision::CollisionMode mode : modes) {
		collision->set_mode(mode);
		const LocalVector<Transform3D> before = get_shapes(terrain);
		const Vector3 shift = terrain->shift_origin(Vector3(-9.f, 0.f, 4.f) * SIZE * p_spacing);
		int placed = 0;
		EXPECT_EQ(count_wrong_shapes(terrain, before, shift, placed), 0);
		EXPECT_TRUE(placed > 0);

		// Once the target has moved the same amount, updating finds every shape in place already,
		// and rebuilding makes the same shapes
		target->set_global_position(target->get_global_position() + shift);
		collision->reset_target_position();
		collision->update();
		EXPECT_EQ(count_wrong_shapes(terrain, before, shift, placed), 0);
		LocalVector<Vector3> moved, rebuilt;
		for (const Transform3D &t : get_shapes(terrain)) {
			moved.push_back(t.origin);
		}
		collision->build();
		for (const Transform3D &t : get_shapes(terrain)) {
			rebuilt.push_back(t.origin);
		}
		int missing = 0;
		for (const Vector3 &a : moved) {
			bool found = a.x > 1e20f;
			for (const Vector3 &b : rebuilt) {
				found = found || a.is_equal_approx(b);
			}
			missing += !found;
		}
		EXPECT_EQ(missing, 0);
	}
	collision->set_mode(Terrain3DCollision::DISABLED);
	free_test_terrain(terrain);
}

void test_instances(Terrain3D *p_terrain) {
	Terrain3D *terrain = create_test_terrain(p_terrain, SIZE);
	Terrain3DData *data = terrain->get_data();
	add_test_region(terrain, Vector2i(0, 0));
	const Vector3 shift = terrain->shift_origin(Vector3(-6.f, 0.f, 2.f) * SIZE);

	// Foliage added after a shift is stored relative to its region, as it would be without one
	TypedArray<Transform3D> xforms;
	PackedColorArray colors;
	colors.push_back(COLOR_WHITE);
	xforms.push_back(Transform3D(Basis(), Vector3(40.f, 3.f, 12.f) + shift));
	terrain->get_instancer()->append_location(Vector2i(0, 0), 0, xforms, colors, false);
	const Dictionary cells = data->get_region_ptr(Vector2i(0, 0))->get_instances().get(0, Dictionary());
	const Array triple = cells.get(Vector2i(1, 0), Array());
	EXPECT_EQ(triple.size(), 3);
	if (triple.size() == 3) {
		const TypedArray<Transform3D> stored = triple[0];
		EXPECT_EQ(stored.size(), 1);
		EXPECT_TRUE(Transform3D(stored[0]).origin.is_equal_approx(Vector3(40.f, 3.f, 12.f)));
	}
	EXPECT_EQ(terrain->get_instancer()->get_closest_mesh_id(Vector3(40.f, 3.f, 12.f) + shift), 0);

	// Changing region size after a shift that isn't a multiple of the new size keeps everything in place
	const Vector3 odd_shift = shift + terrain->shift_origin(Vector3(SIZE, 0.f, 0.f));
	const Vector3 pos(20.f, 0.f, 30.f);
	const real_t height = data->get_height(pos + odd_shift);
	terrain->change_region_size(Terrain3D::SIZE_128);
	EXPECT_EQ(data->get_height(pos + odd_shift), height);
	const Dictionary new_cells = data->get_region_ptr(Vector2i(0, 0))->get_instances().get(0, Dictionary());
	EXPECT_TRUE(new_cells.has(Vector2i(1, 0)));
	EXPECT_EQ(new_cells.size(), 1);
	free_test_terrain(terrain);
}

} // namespace

void test_origin(Terrain3D *p_terrain) {
	test_positions(p_terrain, 1.f);
	test_positions(p_terrain, 0.3f);
	test_bad_input(p_terrain);
	test_shapes(p_terrain, 1.f);
	test_shapes(p_terrain, 2.5f);
	test_instances(p_terrain);
}
