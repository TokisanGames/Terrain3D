// Copyright © 2023-2026 Cory Petkovsek, Roope Palmroos, and Contributors.

#include "terrain_3d.h"
#include "terrain_3d_collision.h"
#include "terrain_3d_data.h"
#include "tests.h"

using namespace Terrain3DTests;

// Tests that collision shapes match the height data, and the dynamic shape settings stay valid

namespace {

// Compares each enabled collision shape's heights with the data. Returns the number of shapes checked.
int compare_shapes(Terrain3D *p_terrain, int &r_errors) {
	PhysicsServer3D *ps = PhysicsServer3D::get_singleton();
	const Terrain3DData *data = p_terrain->get_data();
	const RID body = p_terrain->get_collision()->get_rid();
	int shapes = 0;
	for (int i = 0; i < ps->body_get_shape_count(body); i++) {
		// Skip shapes not placed yet, which are at V3_MAX and have no data
		const Vector3 center = ps->body_get_shape_transform(body, i).origin;
		if (!center.is_finite() || center.x > 1e10f) {
			continue;
		}
		const Dictionary shape = ps->shape_get_data(ps->body_get_shape(body, i));
		const int size = shape.get("width", 0);
		const PackedFloat32Array heights = shape.get("heights", PackedFloat32Array());
		if (size < 2 || heights.size() != size * size) {
			continue;
		}
		shapes++;
		// The shape is rotated 90 degrees, see Terrain3DCollision::_get_shape_data()
		const Vector2i position = Vector2i(center.x, center.z) - V2I((size - 1) / 2);
		for (int z = 0; z < size; z++) {
			for (int x = 0; x < size; x++) {
				const real_t expected = data->get_modified_height(position + Vector2i(x, z));
				const real_t actual = heights[size - 1 - z + x * size];
				r_errors += !(actual == expected || (std::isnan(actual) && std::isnan(expected)));
			}
		}
	}
	return shapes;
}

} // namespace

void test_collision(Terrain3D *p_terrain) {
	Terrain3D *terrain = create_test_terrain(p_terrain, 64, 1.f);
	Terrain3DCollision *collision = terrain->get_collision();
	add_test_region(terrain, Vector2i(0, 0));
	add_test_region(terrain, Vector2i(-1, 0));
	terrain->get_data()->set_control_hole(Vector3(10.f, 0.f, 10.f), true);

	// Full collision has one shape per region, including holes and the shared edge
	collision->set_mode(Terrain3DCollision::FULL_GAME);
	int errors = 0;
	EXPECT_EQ(compare_shapes(terrain, errors), 2);
	EXPECT_EQ(errors, 0);

	// Updating after editing
	terrain->get_data()->set_height(Vector3(20.f, 0.f, 30.f), 77.f);
	collision->update(Vector2i(0, 0), true);
	errors = 0;
	compare_shapes(terrain, errors);
	EXPECT_EQ(errors, 0);

	// Dynamic collision around the origin
	collision->set_shape_size(16);
	collision->set_radius(64);
	collision->set_mode(Terrain3DCollision::DYNAMIC_GAME);
	collision->update(V2I_MAX, true);
	errors = 0;
	EXPECT_TRUE(compare_shapes(terrain, errors) > 0);
	EXPECT_EQ(errors, 0);

	// Shape size and radius are clamped and kept compatible with each other
	const int sizes[] = { 0, 1, 7, 9, 63, 64, 1000, 65535 };
	const int radii[] = { 0, 15, 17, 100, 256, 1000, 65535 };
	int invalid = 0;
	for (int size : sizes) {
		for (int radius : radii) {
			collision->set_shape_size(size);
			collision->set_radius(radius);
			const int s = collision->get_shape_size(), r = collision->get_radius();
			invalid += s < 8 || s > 64 || s % 8 != 0 || r < 16 || r > 256 || r % 16 != 0 || r < s + 8;
		}
	}
	EXPECT_EQ(invalid, 0);

	collision->set_mode(Terrain3DCollision::DISABLED);
	EXPECT_FALSE(collision->is_enabled());
	free_test_terrain(terrain);
}
