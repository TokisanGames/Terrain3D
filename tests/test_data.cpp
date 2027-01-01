// Copyright © 2023-2026 Cory Petkovsek, Roope Palmroos, and Contributors.

#include "terrain_3d.h"
#include "terrain_3d_data.h"
#include "terrain_3d_util.h"
#include "tests.h"

using namespace Terrain3DTests;

// Tests Terrain3DData on a small test terrain: coordinates, adding and removing regions, reading and
// writing maps, changing region size, and importing and exporting images

namespace {

const real_t SPACING = 2.f;

void test_coordinates(Terrain3DData *p_data) {
	// Region size 64, vertex spacing 2: each region covers 128m
	EXPECT_EQ(p_data->world_to_vgrid(Vector3(0.f, 0.f, 0.f)), Vector2i(0, 0));
	EXPECT_EQ(p_data->world_to_vgrid(Vector3(3.9f, 50.f, -0.1f)), Vector2i(1, -1));
	EXPECT_EQ(p_data->world_to_vgrid(Vector3(-128.f, 0.f, 127.9f)), Vector2i(-64, 63));
	EXPECT_EQ(p_data->get_region_location(Vector3(127.9f, 0.f, 128.f)), Vector2i(0, 1));
	EXPECT_EQ(p_data->get_region_location(Vector3(-0.1f, 0.f, -128.f)), Vector2i(-1, -1));
	EXPECT_EQ(p_data->get_region_location(Vector3(-128.1f, 0.f, 0.f)), Vector2i(-2, 0));
	EXPECT_EQ(p_data->vgrid_to_pixelv(Vector2i(-1, 64)), Vector2i(63, 0));
	EXPECT_EQ(p_data->world_to_pixelv(Vector3(-2.f, 0.f, 130.f)), Vector2i(63, 1));

	// The region map covers -16 to 15. Everything else is out of bounds, including extreme values.
	EXPECT_EQ(Terrain3DData::get_region_map_index(Vector2i(-16, -16)), 0);
	EXPECT_EQ(Terrain3DData::get_region_map_index(Vector2i(15, 15)), 1023);
	const Vector2i out_of_bounds[] = { Vector2i(16, 0), Vector2i(0, -17), Vector2i(INT32_MAX, 0), Vector2i(0, INT32_MIN), V2I_MAX };
	for (const Vector2i &loc : out_of_bounds) {
		EXPECT_EQ(Terrain3DData::get_region_map_index(loc), -1);
		EXPECT_FALSE(p_data->has_region(loc));
		EXPECT_TRUE(p_data->get_region_ptr(loc) == nullptr);
	}
	EXPECT_FALSE(p_data->has_regionp(Vector3(1e20f, 0.f, -1e20f)));
	EXPECT_FALSE(p_data->has_regionp(Vector3(NAN, 0.f, NAN)));
}

// Vertex positions must map to their own vertex with any spacing, including those that aren't exact in binary
void test_fractional_spacing(Terrain3D *p_terrain) {
	for (const double spacing : { 0.3, 0.7, 1.1, 3.3 }) {
		Terrain3D *terrain = create_test_terrain(p_terrain, 64, spacing);
		Terrain3DData *data = terrain->get_data();
		int wrong_vertex = 0;
		int wrong_between = 0;
		for (int i = -32768; i < 32768; i++) {
			// Scripts multiply in double precision, C++ in real_t
			const Vector3 script_pos(i * spacing, 0.f, -i * spacing);
			const Vector3 cpp_pos(i * terrain->get_vertex_spacing(), 0.f, -i * terrain->get_vertex_spacing());
			wrong_vertex += data->world_to_vgrid(script_pos) != Vector2i(i, -i);
			wrong_vertex += data->world_to_vgrid(cpp_pos) != Vector2i(i, -i);
			const Vector3 between_pos((i + 0.1) * spacing, 0.f, (i + 0.9) * spacing);
			wrong_between += data->world_to_vgrid(between_pos) != V2I(i);
		}
		EXPECT_EQ(wrong_vertex, 0);
		EXPECT_EQ(wrong_between, 0);

		// Setting every vertex by position leaves none out, and each reads back its own height
		Ref<Image> map = data->add_region_blank(V2I_ZERO, false)->get_height_map();
		for (int z = 0; z < 64; z++) {
			for (int x = 0; x < 64; x++) {
				data->set_height(Vector3(x * spacing, 0.f, z * spacing), test_height(Vector2i(x, z)));
			}
		}
		int wrong_height = 0;
		for (int z = 0; z < 64; z++) {
			for (int x = 0; x < 64; x++) {
				wrong_height += map->get_pixel(x, z).r != float(test_height(Vector2i(x, z)));
				wrong_height += data->get_surface_height(Vector3(x * spacing, 0.f, z * spacing)) != data->get_modified_height(Vector2i(x, z));
			}
		}
		EXPECT_EQ(wrong_height, 0);
		free_test_terrain(terrain);
	}
}

void test_regions(Terrain3DData *p_data) {
	EXPECT_EQ(p_data->get_region_count(), 0);

	// Adding
	Ref<Terrain3DRegion> region = p_data->add_region_blank(Vector2i(-1, 2));
	EXPECT_TRUE(region.is_valid());
	EXPECT_TRUE(p_data->has_region(Vector2i(-1, 2)));
	EXPECT_TRUE(p_data->get_region(Vector2i(-1, 2)) == region);
	EXPECT_TRUE(p_data->get_regionp(Vector3(-1.f, 0.f, 300.f)) == region);
	EXPECT_EQ(p_data->get_region_count(), 1);
	EXPECT_EQ(p_data->get_height_maps().size(), 1);
	EXPECT_TRUE(region->get_height_map().is_valid() && region->get_height_map()->get_size() == V2I(64));
	EXPECT_EQ(region->get_vertex_spacing(), SPACING);
	EXPECT_TRUE(p_data->validate_region_ptrs());

	// Invalid adds
	Ref<Terrain3DRegion> wrong_size;
	wrong_size.instantiate();
	wrong_size->set_location(Vector2i(3, 3));
	wrong_size->set_height_map(Util::get_filled_image(V2I(128), Color(), false, Image::FORMAT_RF));
	{
		Terrain3DTests::ExpectErrors expect_errors;
		EXPECT_TRUE(p_data->add_region_blank(Vector2i(16, 0)).is_null());
		EXPECT_TRUE(p_data->add_region_blankp(Vector3(1e10f, 0.f, 0.f)).is_null());
		EXPECT_TRUE(p_data->add_region(Ref<Terrain3DRegion>()) != OK);
		EXPECT_TRUE(p_data->add_region(wrong_size) != OK);
	}
	EXPECT_FALSE(p_data->has_region(Vector2i(3, 3)));
	EXPECT_EQ(p_data->get_region_count(), 1);

	// More regions, then remove them by each method
	p_data->add_region_blank(Vector2i(0, 0));
	p_data->add_region_blank(Vector2i(5, -7));
	EXPECT_EQ(p_data->get_region_count(), 3);
	EXPECT_EQ(p_data->get_region_id(Vector2i(5, -7)), 2);
	p_data->remove_regionl(Vector2i(0, 0));
	EXPECT_FALSE(p_data->has_region(Vector2i(0, 0)));
	EXPECT_EQ(p_data->get_region_id(Vector2i(5, -7)), 1); // Ids stay contiguous
	p_data->remove_regionp(Vector3(5.f * 128.f + 1.f, 0.f, -7.f * 128.f + 1.f));
	EXPECT_FALSE(p_data->has_region(Vector2i(5, -7)));
	{
		Terrain3DTests::ExpectErrors expect_errors;
		p_data->remove_regionl(Vector2i(10, 10)); // Not there
		p_data->remove_region(Ref<Terrain3DRegion>());
	}
	EXPECT_EQ(p_data->get_region_count(), 1);
	EXPECT_EQ(p_data->get_height_maps().size(), 1);
	EXPECT_TRUE(p_data->validate_region_ptrs());

	// The region map for the shader holds region id + 1 at each location
	PackedInt32Array region_map = p_data->get_region_map();
	EXPECT_EQ(region_map[Terrain3DData::get_region_map_index(Vector2i(-1, 2))], 1);
	EXPECT_EQ(region_map[Terrain3DData::get_region_map_index(Vector2i(0, 0))], 0);
	p_data->remove_region(region);
	EXPECT_EQ(p_data->get_region_count(), 0);
	EXPECT_TRUE(p_data->validate_region_ptrs());
}

int bake_vertex_count(Terrain3D *p_terrain) {
	Ref<ArrayMesh> mesh = p_terrain->bake_mesh(0);
	if (mesh.is_null() || mesh->get_surface_count() == 0) {
		return 0;
	}
	return PackedVector3Array(mesh->surface_get_arrays(0)[Mesh::ARRAY_VERTEX]).size();
}

void test_pixels(Terrain3D *p_terrain, Terrain3DData *p_data) {
	add_test_region(p_terrain, Vector2i(-1, 0));
	add_test_region(p_terrain, Vector2i(0, 0));

	// Heights at vertices on both sides of the region border, and between vertices
	EXPECT_EQ(p_data->get_height(Vector3(0.f, 0.f, 0.f)), test_height(Vector2i(0, 0)));
	EXPECT_EQ(p_data->get_height(Vector3(-0.5f, 0.f, 6.f)), test_height(Vector2i(-1, 3)));
	EXPECT_EQ(p_data->get_height(Vector3(-128.f, 0.f, 127.f)), test_height(Vector2i(-64, 63)));
	EXPECT_EQ(p_data->get_height(Vector3(11.9f, 0.f, 15.9f)), test_height(Vector2i(5, 7))); // Raw vertex at floor(x), floor(z), not interpolated

	// Outside regions
	EXPECT_TRUE(std::isnan(p_data->get_height(Vector3(-130.f, 0.f, 0.f))));
	EXPECT_TRUE(std::isnan(p_data->get_height(Vector3(0.f, 0.f, -1.f))));
	EXPECT_TRUE(std::isnan(p_data->get_height(Vector3(1e30f, 0.f, 1e30f))));
	EXPECT_TRUE(std::isnan(p_data->get_height(Vector3(NAN, 0.f, NAN))));
	EXPECT_EQ(p_data->get_control(Vector3(0.f, 0.f, -1.f)), UINT32_MAX);
	EXPECT_TRUE(std::isnan(p_data->get_color(Vector3(0.f, 0.f, -1.f)).r));
	EXPECT_TRUE(std::isnan(p_data->get_control_blend(Vector3(0.f, 0.f, -1.f))));
	EXPECT_FALSE(p_data->get_control_hole(Vector3(0.f, 0.f, -1.f)));

	// Setting outside regions or with invalid types does nothing
	{
		Terrain3DTests::ExpectErrors expect_errors;
		p_data->set_height(Vector3(0.f, 0.f, -1.f), 5.f);
		p_data->set_pixel(TYPE_MAX, Vector3(1.f, 0.f, 1.f), Color(1.f, 1.f, 1.f, 1.f));
		EXPECT_TRUE(std::isnan(p_data->get_pixel(TYPE_MAX, Vector3(1.f, 0.f, 1.f)).r));
	}
	EXPECT_TRUE(std::isnan(p_data->get_height(Vector3(0.f, 0.f, -1.f))));

	// Heights round trip, and mark the region modified
	Ref<Terrain3DRegion> region = p_data->get_region(Vector2i(-1, 0));
	region->set_modified(false);
	p_data->set_height(Vector3(-10.f, 0.f, 20.f), 1234.5f);
	EXPECT_EQ(p_data->get_height(Vector3(-10.f, 0.f, 20.f)), 1234.5f);
	EXPECT_EQ(p_data->get_height(Vector3(-9.f, 0.f, 21.f)), 1234.5f); // Same vertex
	EXPECT_TRUE(region->is_modified());

	// Control fields set by the friendly setters are independent of each other
	const Vector3 pos(-20.f, 0.f, 40.f);
	p_data->set_control(pos, 0);
	p_data->set_control_base_id(pos, 7);
	p_data->set_control_overlay_id(pos, 30);
	p_data->set_control_blend(pos, .5f);
	p_data->set_control_angle(pos, 90.f);
	p_data->set_control_scale(pos, -40.f);
	EXPECT_EQ(p_data->get_texture_id(pos), Vector3(7.f, 30.f, 128.f / 255.f));
	p_data->set_control_hole(pos, true);
	p_data->set_control_navigation(pos, true);
	p_data->set_control_auto(pos, true);
	EXPECT_EQ(p_data->get_control_base_id(pos), 7u);
	EXPECT_EQ(p_data->get_control_overlay_id(pos), 30u);
	EXPECT_NEAR(p_data->get_control_blend(pos), 128.f / 255.f, 1e-6f);
	EXPECT_EQ(p_data->get_control_angle(pos), 90.f);
	EXPECT_EQ(p_data->get_control_scale(pos), -40.f);
	EXPECT_TRUE(p_data->get_control_hole(pos));
	EXPECT_TRUE(p_data->get_control_navigation(pos));
	EXPECT_TRUE(p_data->get_control_auto(pos));
	EXPECT_TRUE(std::isnan(p_data->get_texture_id(pos).x)); // Holes have no texture
	p_data->set_control_hole(pos, false);
	p_data->set_control_base_id(pos, 2);
	EXPECT_FALSE(p_data->get_control_hole(pos));
	EXPECT_EQ(p_data->get_control_overlay_id(pos), 30u);
	EXPECT_TRUE(p_data->get_control_navigation(pos));

	// Every UI scale value round trips. Out of range values clamp.
	int errors = 0;
	for (int scale = -60; scale <= 80; scale += 20) {
		p_data->set_control_scale(pos, real_t(scale));
		errors += p_data->get_control_scale(pos) != real_t(scale);
	}
	EXPECT_EQ(errors, 0);
	p_data->set_control_scale(pos, 500.f);
	EXPECT_EQ(p_data->get_control_scale(pos), 80.f);
	p_data->set_control_angle(pos, 1000.f);
	EXPECT_EQ(p_data->get_control_angle(pos), 337.5f);
	p_data->set_control_blend(pos, 2.f);
	EXPECT_EQ(p_data->get_control_blend(pos), 1.f);
	p_data->set_control_blend(pos, -1.f);
	EXPECT_EQ(p_data->get_control_blend(pos), 0.f);
	p_data->set_control_overlay_id(pos, 3);
	p_data->set_control_base_id(pos, 40); // Clamped, not spilling into overlay
	EXPECT_EQ(p_data->get_control_base_id(pos), 31u);
	EXPECT_EQ(p_data->get_control_overlay_id(pos), 3u);

	// Valid control values can have the bit pattern of a float NaN: base 15 or 31, with overlay 30 or 31.
	// They must still read as data, not as missing.
	const uint32_t nan_control = enc_base(31) | enc_overlay(31) | enc_blend(77) | enc_nav(true);
	EXPECT_TRUE(std::isnan(as_float(nan_control)));
	p_data->set_control(pos, nan_control);
	EXPECT_EQ(p_data->get_control(pos), nan_control);
	EXPECT_EQ(p_data->get_control_base_id(pos), 31u);
	EXPECT_EQ(p_data->get_control_overlay_id(pos), 31u);
	EXPECT_TRUE(p_data->get_control_navigation(pos));
	EXPECT_EQ(p_data->get_texture_id(pos), Vector3(31.f, 31.f, 77.f / 255.f));
	p_data->set_control_base_id(pos, 15);
	p_data->set_control_overlay_id(pos, 30);
	EXPECT_EQ(p_data->get_control_base_id(pos), 15u);
	EXPECT_EQ(p_data->get_control_overlay_id(pos), 30u);

	// Holes on those pixels are cut from baked meshes
	const int full_count = bake_vertex_count(p_terrain);
	p_data->set_control_hole(pos, true);
	EXPECT_TRUE(std::isnan(as_float(p_data->get_control(pos))));
	EXPECT_TRUE(std::isnan(p_data->get_texture_id(pos).x));
	EXPECT_TRUE(bake_vertex_count(p_terrain) < full_count);
	p_data->set_control(pos, 0);

	// Color and roughness share a pixel without overwriting each other
	p_data->set_color(pos, Color(.2f, .4f, .6f, 1.f));
	p_data->set_roughness(pos, .3f);
	EXPECT_NEAR(p_data->get_color(pos).b, .6f, 1.f / 255.f);
	EXPECT_NEAR(p_data->get_roughness(pos), .3f, 1.f / 255.f);
	p_data->set_color(pos, Color(1.f, 0.f, 0.f, 0.f));
	EXPECT_NEAR(p_data->get_roughness(pos), .3f, 1.f / 255.f);

	// Slopes
	EXPECT_TRUE(p_data->is_in_slope(pos, Vector2(0.f, 90.f)));
	EXPECT_TRUE(p_data->is_in_slope(pos, Vector2(40.f, 50.f), Vector3(1.f, 1.f, 0.f)));
	EXPECT_FALSE(p_data->is_in_slope(pos, Vector2(0.f, 30.f), Vector3(1.f, 1.f, 0.f)));
	EXPECT_FALSE(p_data->is_in_slope(Vector3(0.f, 0.f, -10.f), Vector2(0.f, 30.f)));

	// The height range covers the data after recalculating
	p_data->calc_height_range(true);
	EXPECT_EQ(p_data->get_height_range().y, 1234.5f);
}

void test_layered_to_image(Terrain3DData *p_data) {
	// Regions (-1,0) and (0,0) exist from test_pixels
	Ref<Image> img = p_data->layered_to_image(TYPE_HEIGHT);
	EXPECT_TRUE(img.is_valid() && img->get_size() == Vector2i(128, 64) && img->get_format() == Image::FORMAT_RF);
	if (img.is_valid()) {
		EXPECT_EQ(img->get_pixel(0, 0).r, p_data->get_height(Vector3(-128.f, 0.f, 0.f)));
		EXPECT_EQ(img->get_pixel(64 + 3, 5).r, test_height(Vector2i(3, 5)));
	}
	// A bounded export, partially outside the data
	Ref<Image> part = p_data->layered_to_image(TYPE_HEIGHT, Rect2i(-10, -10, 20, 30));
	EXPECT_TRUE(part.is_valid() && part->get_size() == Vector2i(20, 20));
	if (part.is_valid()) {
		EXPECT_EQ(part->get_pixel(15, 2).r, test_height(Vector2i(5, 2)));
	}
	{
		Terrain3DTests::ExpectErrors expect_errors;
		EXPECT_TRUE(p_data->layered_to_image(TYPE_MAX).is_null());
		EXPECT_TRUE(p_data->layered_to_image(TYPE_HEIGHT, Rect2i(5000, 5000, 10, 10)).is_null());
	}
}

void test_import(Terrain3D *p_terrain, Terrain3DData *p_data) {
	// Import a 100x80 height map spanning 4 regions, with scale and offset
	Ref<Image> heights = Image::create_empty(100, 80, false, Image::FORMAT_RF);
	for (int y = 0; y < 80; y++) {
		for (int x = 0; x < 100; x++) {
			heights->set_pixel(x, y, Color(real_t(x + y) * .01f, 0.f, 0.f, 1.f));
		}
	}
	TypedArray<Image> images;
	images.resize(TYPE_MAX);
	images[TYPE_HEIGHT] = heights;
	const Vector3 origin(-40.f, 0.f, -60.f); // vgrid (-20, -30)
	p_data->import_images(images, origin, 5.f, 100.f);
	EXPECT_TRUE(p_data->has_region(Vector2i(-1, -1)) && p_data->has_region(Vector2i(1, 0)));
	EXPECT_NEAR(p_data->get_height(origin), 5.f, 1e-4f);
	EXPECT_NEAR(p_data->get_height(origin + Vector3(99.f, 0.f, 79.f) * SPACING), (99 + 79) + 5.f, 1e-3f);
	EXPECT_NEAR(p_data->get_height(origin + Vector3(30.f, 0.f, 10.f) * SPACING), 40.f + 5.f, 1e-3f);
	EXPECT_TRUE(p_data->validate_region_ptrs());

	TypedArray<Image> too_few;
	too_few.push_back(heights);
	TypedArray<Image> empty;
	empty.resize(TYPE_MAX);
	TypedArray<Image> mismatched = images.duplicate();
	mismatched[TYPE_CONTROL] = Image::create_empty(10, 10, false, Image::FORMAT_RF);
	{
		Terrain3DTests::ExpectErrors expect_errors;
		p_data->import_images(too_few);
		p_data->import_images(empty);
		p_data->import_images(mismatched, Vector3(500.f, 0.f, 500.f));
		p_data->import_images(images, Vector3(1e6f, 0.f, 0.f)); // Out of bounds
	}
	EXPECT_FALSE(p_data->has_regionp(Vector3(500.f, 0.f, 500.f)));
	EXPECT_TRUE(p_data->validate_region_ptrs());
}

void test_change_region_size(Terrain3D *p_terrain, Terrain3DData *p_data) {
	// Changing region size keeps every height at the same world position
	for (const Ref<Terrain3DRegion> &region : p_data->get_regions_active()) {
		p_data->remove_region(region, false);
	}
	add_test_region(p_terrain, Vector2i(-1, -1));
	add_test_region(p_terrain, Vector2i(0, 1));
	const Vector3 samples[] = { Vector3(-100.f, 0.f, -2.f), Vector3(-1.f, 0.f, -127.f), Vector3(4.f, 0.f, 130.f), Vector3(127.f, 0.f, 255.f) };
	real_t before[4];
	for (int i = 0; i < 4; i++) {
		before[i] = p_data->get_height(samples[i]);
	}

	p_data->change_region_size(128);
	EXPECT_EQ(p_terrain->get_region_size(), 128);
	EXPECT_TRUE(p_data->has_region(Vector2i(-1, -1)) && p_data->has_region(Vector2i(0, 0)));
	EXPECT_EQ(p_data->get_region_count(), 2);
	for (int i = 0; i < 4; i++) {
		EXPECT_EQ(p_data->get_height(samples[i]), before[i]);
	}

	p_data->change_region_size(64);
	EXPECT_EQ(p_terrain->get_region_size(), 64);
	for (int i = 0; i < 4; i++) {
		EXPECT_EQ(p_data->get_height(samples[i]), before[i]);
	}
	{
		Terrain3DTests::ExpectErrors expect_errors;
		p_data->change_region_size(100);
	}
	EXPECT_EQ(p_terrain->get_region_size(), 64);
	EXPECT_TRUE(p_data->validate_region_ptrs());
}

void test_auto_texture_id(Terrain3D *p_terrain) {
	if (DisplayServer::get_singleton()->get_name() == "headless") {
		UtilityFunctions::print("  Skipped auto shader texture ids, which need a compiled shader");
		return;
	}
	Terrain3D *terrain = create_test_terrain(p_terrain, 64);
	Terrain3DData *data = terrain->get_data();
	Ref<Terrain3DMaterial> material = terrain->get_material();
	const Vector3 pos(20.f, 0.f, 20.f);
	data->add_region_blank(V2I_ZERO);
	data->set_control(pos, 0);
	data->set_control_auto(pos, true);
	material->set_auto_shader_enabled(true);
	material->set_shader_param("auto_base_texture", 3);
	material->set_shader_param("auto_overlay_texture", 5);
	EXPECT_EQ(data->get_texture_id(pos), Vector3(3.f, 5.f, 1.f));
	material->set_shader_param("auto_base_texture", 4);
	EXPECT_EQ(data->get_texture_id(pos), Vector3(4.f, 5.f, 1.f));
	material->set_shader_param("auto_base_texture", Variant());
	EXPECT_EQ(real_t(material->get_shader_param("auto_base_texture")), real_t(material->property_get_revert("auto_base_texture")));
	free_test_terrain(terrain);
}

} // namespace

void test_data(Terrain3D *p_terrain) {
	Terrain3D *terrain = create_test_terrain(p_terrain, 64, SPACING);
	Terrain3DData *data = terrain->get_data();
	test_coordinates(data);
	test_regions(data);
	test_pixels(terrain, data);
	test_layered_to_image(data);
	test_import(terrain, data);
	test_change_region_size(terrain, data);
	free_test_terrain(terrain);
	test_fractional_spacing(p_terrain);
	test_auto_texture_id(p_terrain);
}
