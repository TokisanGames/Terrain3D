// Copyright © 2023-2026 Cory Petkovsek, Roope Palmroos, and Contributors.

#include "terrain_3d_region.h"
#include "terrain_3d_util.h"
#include "tests.h"

// Tests that Terrain3DRegion sanitizes the maps it's given, and saves and loads them intact

namespace {

void test_sanitize() {
	const Ref<Image> null_image;

	// The first map sets the region size. Missing maps are created blank in the right format.
	Ref<Terrain3DRegion> region;
	region.instantiate();
	region->set_height_map(Util::get_filled_image(V2I(64), Color(3.f, 0.f, 0.f, 1.f), false, Image::FORMAT_RF));
	EXPECT_EQ(region->get_region_size(), 64);
	EXPECT_EQ(region->get_height_range(), Vector2(3.f, 3.f));
	region->sanitize_maps();
	for (int type = 0; type < TYPE_MAX; type++) {
		Ref<Image> map = region->get_map(MapType(type));
		EXPECT_TRUE(map.is_valid() && map->get_size() == V2I(64) && map->get_format() == FORMAT[type]);
	}
	EXPECT_TRUE(region->get_color_map()->has_mipmaps());

	// Wrong formats are converted, keeping the data
	region->set_height_map(Util::get_filled_image(V2I(64), Color(5.f, 0.f, 0.f, 1.f), false, Image::FORMAT_RGBAF));
	EXPECT_EQ(region->get_height_map()->get_format(), Image::FORMAT_RF);
	EXPECT_NEAR(region->get_height_map()->get_pixel(10, 10).r, 5.f, 1e-6f);
	EXPECT_EQ(region->get_height_range(), Vector2(5.f, 5.f));

	// Wrong sizes, empty and null maps are replaced with blank maps of the region's size
	const Ref<Image> bad_maps[] = {
		Util::get_filled_image(V2I(128), Color(1.f, 0.f, 0.f, 1.f), false, Image::FORMAT_RF),
		Util::get_filled_image(Vector2i(64, 32), Color(1.f, 0.f, 0.f, 1.f), false, Image::FORMAT_RF),
		Util::get_filled_image(V2I(50), Color(1.f, 0.f, 0.f, 1.f), false, Image::FORMAT_RF),
		Ref<Image>(memnew(Image)),
		null_image,
	};
	for (const Ref<Image> &bad_map : bad_maps) {
		{
			Terrain3DTests::ExpectErrors expect_errors;
			region->set_control_map(bad_map);
		}
		Ref<Image> map = region->get_control_map();
		EXPECT_TRUE(map.is_valid() && map->get_size() == V2I(64) && map->get_format() == Image::FORMAT_RF);
	}
	EXPECT_EQ(as_uint(region->get_control_map()->get_pixel(0, 0).r), as_uint(COLOR_CONTROL.r));

	// Validating sizes, including a null map from script
	EXPECT_TRUE(region->validate_map_size(Util::get_filled_image(V2I(64), Color(), false, Image::FORMAT_RF)));
	region->set_location(Vector2i(-2, 3));
	{
		Terrain3DTests::ExpectErrors expect_errors;
		EXPECT_FALSE(region->validate_map_size(Util::get_filled_image(V2I(128), Color(), false, Image::FORMAT_RF)));
		EXPECT_FALSE(region->validate_map_size(null_image));

		// Invalid region sizes, types and locations are rejected
		region->set_region_size(100);
		EXPECT_EQ(region->get_region_size(), 64);
		region->set_region_size(-64);
		EXPECT_EQ(region->get_region_size(), 64);
		region->set_map(TYPE_MAX, null_image);
		EXPECT_TRUE(region->get_map(TYPE_MAX).is_null());
		region->set_location(Vector2i(16, 0));
		region->set_location(Vector2i(0, -17));
		EXPECT_EQ(region->get_location(), Vector2i(-2, 3));
	}

	// Vertex spacing is clamped
	region->set_vertex_spacing(0.f);
	EXPECT_EQ(region->get_vertex_spacing(), 0.25f);
	region->set_vertex_spacing(1000.f);
	EXPECT_EQ(region->get_vertex_spacing(), 100.f);

	// A region without a size can't sanitize, but shouldn't crash
	Ref<Terrain3DRegion> empty;
	empty.instantiate();
	{
		Terrain3DTests::ExpectErrors expect_errors;
		EXPECT_TRUE(empty->sanitize_map(TYPE_HEIGHT, null_image).is_null());
		empty->set_height_map(null_image);
	}
	EXPECT_EQ(empty->get_region_size(), 0);
}

void test_height_range() {
	Ref<Terrain3DRegion> region;
	region.instantiate();
	Ref<Image> map = Util::get_filled_image(V2I(64), Color(0.f, 0.f, 0.f, 1.f), false, Image::FORMAT_RF);
	map->set_pixel(1, 2, Color(-20.f, 0.f, 0.f, 1.f));
	map->set_pixel(63, 63, Color(45.5f, 0.f, 0.f, 1.f));
	region->set_height_map(map);
	EXPECT_EQ(region->get_height_range(), Vector2(-20.f, 45.5f));

	// Updates only expand the range
	region->update_height(10.f);
	EXPECT_EQ(region->get_height_range(), Vector2(-20.f, 45.5f));
	region->update_height(-30.f);
	region->update_heights(Vector2(-25.f, 50.f));
	EXPECT_EQ(region->get_height_range(), Vector2(-30.f, 50.f));
	region->calc_height_range();
	EXPECT_EQ(region->get_height_range(), Vector2(-20.f, 45.5f));
}

void test_data_round_trip() {
	// get_data() / set_data() copies all fields, as used by undo
	Ref<Terrain3DRegion> region;
	region.instantiate();
	region->set_location(Vector2i(3, -4));
	region->set_vertex_spacing(2.f);
	region->set_height_map(Util::get_filled_image(V2I(64), Color(7.f, 0.f, 0.f, 1.f), false, Image::FORMAT_RF));
	region->sanitize_maps();
	region->set_modified(true);

	Ref<Terrain3DRegion> copy;
	copy.instantiate();
	copy->set_data(region->get_data());
	EXPECT_EQ(copy->get_location(), Vector2i(3, -4));
	EXPECT_EQ(copy->get_region_size(), 64);
	EXPECT_EQ(copy->get_vertex_spacing(), 2.f);
	EXPECT_EQ(copy->get_height_range(), Vector2(7.f, 7.f));
	EXPECT_TRUE(copy->is_modified());
	EXPECT_TRUE(copy->get_height_map().is_valid() && copy->get_height_map()->get_pixel(5, 5).r == 7.f);
}

void test_save_load() {
	const String dir = "user://terrain3d_tests";
	DirAccess::make_dir_recursive_absolute(dir);
	const Vector2i loc(-3, 2);
	const String path = dir + String("/") + Util::location_to_filename(loc);

	Ref<Terrain3DRegion> region;
	region.instantiate();
	region->set_location(loc);
	Ref<Image> heights = Util::get_filled_image(V2I(64), Color(0.f, 0.f, 0.f, 1.f), false, Image::FORMAT_RF);
	for (int i = 0; i < 64; i++) {
		heights->set_pixel(i, 63 - i, Color(real_t(i) * 1.37f - 30.f, 0.f, 0.f, 1.f));
	}
	region->set_height_map(heights);
	region->sanitize_maps();
	const uint32_t control = enc_base(5) | enc_overlay(9) | enc_blend(200) | enc_hole(true);
	region->get_control_map()->set_pixel(7, 9, Color(as_float(control), 0.f, 0.f, 1.f));
	region->get_color_map()->set_pixel(4, 4, Color(1.f, 0.f, 0.f, .5f));
	region->set_modified(true);

	EXPECT_EQ(region->save(path), OK);
	EXPECT_FALSE(region->is_modified());
	EXPECT_EQ(region->save(path), ERR_SKIP); // Unmodified regions aren't saved again

	Ref<Terrain3DRegion> loaded = ResourceLoader::get_singleton()->load(path, "", ResourceLoader::CACHE_MODE_IGNORE);
	EXPECT_TRUE(loaded.is_valid());
	if (loaded.is_valid()) {
		EXPECT_EQ(loaded->get_location(), loc);
		EXPECT_EQ(loaded->get_region_size(), 64);
		EXPECT_EQ(loaded->get_height_range(), region->get_height_range());
		int errors = 0;
		for (int i = 0; i < 64; i++) {
			errors += loaded->get_height_map()->get_pixel(i, 63 - i).r != heights->get_pixel(i, 63 - i).r;
		}
		EXPECT_EQ(errors, 0);
		EXPECT_EQ(as_uint(loaded->get_control_map()->get_pixel(7, 9).r), control);
		EXPECT_NEAR(loaded->get_color_map()->get_pixel(4, 4).a, .5f, 1.f / 255.f);
	}

	// 16-bit saves keep heights to half precision, and restore the 32-bit map in memory
	region->set_modified(true);
	EXPECT_EQ(region->save(path, true), OK);
	EXPECT_EQ(region->get_height_map()->get_format(), Image::FORMAT_RF);
	Ref<Terrain3DRegion> loaded16 = ResourceLoader::get_singleton()->load(path, "", ResourceLoader::CACHE_MODE_IGNORE);
	EXPECT_TRUE(loaded16.is_valid());
	if (loaded16.is_valid()) {
		Ref<Image> map = loaded16->get_height_map();
		EXPECT_TRUE(map.is_valid() && map->get_format() == Image::FORMAT_RF);
		EXPECT_NEAR(map->get_pixel(40, 23).r, heights->get_pixel(40, 23).r, 0.05f);
	}

	// No path
	Ref<Terrain3DRegion> unsaved;
	unsaved.instantiate();
	{
		Terrain3DTests::ExpectErrors expect_errors;
		EXPECT_EQ(unsaved->save(), ERR_FILE_NOT_FOUND);
	}

	DirAccess::remove_absolute(path);
	DirAccess::remove_absolute(dir);
}

} // namespace

void test_region(Terrain3D *p_terrain) {
	test_sanitize();
	test_height_range();
	test_data_round_trip();
	test_save_load();
}
