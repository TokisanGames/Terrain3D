// Copyright © 2023-2026 Cory Petkovsek, Roope Palmroos, and Contributors.

#include "tests.h"
#include "terrain_3d.h"
#include "terrain_3d_util.h"

namespace {

struct TestSuite {
	const char *name;
	void (*func)(Terrain3D *);
};

const TestSuite SUITES[] = {
	{ "differs", test_differs },
	{ "util", test_util },
	{ "region", test_region },
	{ "data", test_data },
	{ "height", test_height },
	{ "collision", test_collision },
	{ "assets", test_assets },
	{ "properties", test_properties },
	{ "editor", test_editor },
	{ "origin", test_origin },
};

} // namespace

///////////////////////////
// Fixtures
///////////////////////////

namespace Terrain3DTests {

Terrain3D *create_test_terrain(Terrain3D *p_terrain, const int p_region_size, const real_t p_vertex_spacing) {
	Terrain3D *terrain = memnew(Terrain3D);
	terrain->set_name("Terrain3DTest");
	terrain->set_free_editor_textures(false); // Test assets aren't saved to a file
	terrain->set_region_size(Terrain3D::RegionSize(p_region_size));
	terrain->set_vertex_spacing(p_vertex_spacing);
	Node *parent = p_terrain->get_parent() ? p_terrain->get_parent() : p_terrain;
	parent->add_child(terrain);
	terrain->get_collision()->set_mode(Terrain3DCollision::DISABLED);
	return terrain;
}

void free_test_terrain(Terrain3D *p_terrain) {
	if (p_terrain) {
		remove_from_tree(p_terrain);
		memdelete(p_terrain);
	}
}

real_t test_height(const Vector2i &p_vgrid) {
	return 10.f * Math::sin(p_vgrid.x * 0.05f) + 8.f * Math::cos(p_vgrid.y * 0.07f) + 0.01f * p_vgrid.x;
}

Ref<Terrain3DRegion> add_test_region(Terrain3D *p_terrain, const Vector2i &p_region_loc) {
	Terrain3DData *data = p_terrain->get_data();
	Ref<Terrain3DRegion> region = data->add_region_blank(p_region_loc, false);
	if (region.is_null()) {
		return region;
	}
	const int size = p_terrain->get_region_size();
	Ref<Image> map = region->get_height_map();
	for (int y = 0; y < size; y++) {
		for (int x = 0; x < size; x++) {
			map->set_pixel(x, y, Color(test_height(p_region_loc * size + Vector2i(x, y)), 0.f, 0.f, 1.f));
		}
	}
	region->calc_height_range();
	data->update_maps(TYPE_MAX, true, false);
	return region;
}

} // namespace Terrain3DTests

///////////////////////////
// Runner
///////////////////////////

void run_tests(Terrain3D *p_terrain, const String &p_filter) {
	const PackedStringArray filter = p_filter.split(",", false);
	UtilityFunctions::print("===== Terrain3D tests begin =====");
	UtilityFunctions::print("Some tests check that bad input is rejected, so errors and warnings may appear below.");
	UtilityFunctions::print("They are expected. Only lines starting with FAILED are test failures.");
	Terrain3DTests::checks = 0;
	Terrain3DTests::failures = 0;
	PackedStringArray failed_suites;

	for (const TestSuite &suite : SUITES) {
		if (!filter.is_empty() && !filter.has(suite.name)) {
			continue;
		}
		UtilityFunctions::print("--- ", suite.name);
		const int failures = Terrain3DTests::failures;
		suite.func(p_terrain);
		if (Terrain3DTests::failures > failures) {
			failed_suites.push_back(suite.name);
		}
	}

	UtilityFunctions::print("===== Terrain3D tests complete: ", Terrain3DTests::checks, " checks, ",
			Terrain3DTests::failures, " failures", failed_suites.is_empty() ? String() : " in: " + String(", ").join(failed_suites), " =====");
	if (p_terrain && p_terrain->is_inside_tree()) {
		p_terrain->get_tree()->quit(Terrain3DTests::failures > 0 ? 1 : 0);
	}
}
