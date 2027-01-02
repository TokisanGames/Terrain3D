// Copyright © 2023-2026 Cory Petkovsek, Roope Palmroos, and Contributors.

#include <godot_cpp/classes/image_texture.hpp>

#include "terrain_3d.h"
#include "terrain_3d_editor.h"
#include "terrain_3d_texture_asset.h"
#include "tests.h"

// Tests sculpting operations through Terrain3DEditor, as the editor plugin drives them

namespace {

const int SIZE = 64;

// Fills region 0,0 with heights from p_height_func
template <typename F>
void fill_heights(Terrain3D *p_terrain, F p_height_func) {
	Terrain3DData *data = p_terrain->get_data();
	Ref<Terrain3DRegion> region = data->get_region(V2I_ZERO);
	if (region.is_null()) {
		region = data->add_region_blank(V2I_ZERO, false);
	}
	Ref<Image> map = region->get_height_map();
	for (int z = 0; z < SIZE; z++) {
		for (int x = 0; x < SIZE; x++) {
			map->set_pixel(x, z, Color(p_height_func(x, z), 0.f, 0.f, 1.f));
		}
	}
	region->calc_height_range();
	data->update_maps(TYPE_HEIGHT, true, false);
}

// Applies one dab of a full strength, square brush centered on p_center
void sculpt(Terrain3DEditor *p_editor, const Terrain3DEditor::Operation p_operation, const Vector2 &p_center, const real_t p_size) {
	Ref<Image> image = Image::create_empty(32, 32, false, Image::FORMAT_RF);
	image->fill(Color(1.f, 0.f, 0.f, 1.f));
	Dictionary brush;
	brush["brush"] = Array::make(image, ImageTexture::create_from_image(image));
	brush["size"] = p_size;
	brush["strength"] = 100.f; // Percent
	brush["auto_regions"] = false;
	brush["align_to_view"] = false;
	p_editor->set_brush_data(brush);
	p_editor->set_tool(Terrain3DEditor::SCULPT);
	p_editor->set_operation(p_operation);
	const Vector3 position = Vector3(p_center.x, 0.f, p_center.y);
	p_editor->start_operation(position);
	p_editor->operate(position, 0.f);
	Terrain3DTests::ExpectErrors expect; // Undo needs the editor plugin
	p_editor->stop_operation();
}

void test_erode(Terrain3D *p_terrain) {
	Terrain3DData *data = p_terrain->get_data();
	Terrain3DEditor *editor = memnew(Terrain3DEditor);
	editor->set_terrain(p_terrain);
	auto height = [&](const int p_x, const int p_z) { return data->get_height(Vector3(p_x, 0.f, p_z)); };

	// A peak erodes down to its lowest neighbor. Vertices outside the brush and its radius don't change.
	fill_heights(p_terrain, [](const int p_x, const int p_z) { return (p_x == 32 && p_z == 32) ? 30.f : 10.f; });
	data->set_height(Vector3(10.f, 0.f, 10.f), 50.f);
	sculpt(editor, Terrain3DEditor::ERODE, Vector2(32.f, 32.f), 16.f);
	EXPECT_NEAR(height(32, 32), 10.f, 1e-5);
	EXPECT_NEAR(height(10, 10), 50.f, 1e-5);

	// On a ramp, every vertex in the brush lowers to the vertex ERODE_RADIUS (3) downhill, read
	// before the brush changed it. Reading neighbors already eroded would lower them further, more
	// so for vertices brushed later.
	fill_heights(p_terrain, [](const int p_x, const int p_z) { return real_t(p_x); });
	sculpt(editor, Terrain3DEditor::ERODE, Vector2(32.f, 32.f), 16.f);
	int wrong = 0;
	for (int z = 26; z < 38; z++) {
		for (int x = 26; x < 38; x++) {
			wrong += Math::abs(height(x, z) - real_t(x - 3)) > 1e-4f ? 1 : 0;
		}
	}
	EXPECT_EQ(wrong, 0);
	EXPECT_NEAR(height(10, 32), 10.f, 1e-5); // Outside the brush
	EXPECT_NEAR(height(50, 32), 50.f, 1e-5);

	memdelete(editor);
}

// Paints all of region 0,0 with full strength dabs, only within p_slope
void paint(Terrain3DEditor *p_editor, const Terrain3DEditor::Tool p_tool, const Vector2 &p_slope, const int p_dabs = 1,
		const Terrain3DEditor::Operation p_operation = Terrain3DEditor::ADD) {
	Ref<Image> image = Image::create_empty(32, 32, false, Image::FORMAT_RF);
	image->fill(Color(1.f, 0.f, 0.f, 1.f));
	Dictionary brush;
	brush["brush"] = Array::make(image, ImageTexture::create_from_image(image));
	brush["size"] = 200.f;
	brush["strength"] = 100.f; // Percent
	brush["color"] = Color(0.f, 0.f, 0.f, 1.f);
	brush["slope"] = p_slope;
	brush["texture_asset_ids"] = TypedArray<int>(Array::make(1));
	brush["auto_regions"] = false;
	brush["align_to_view"] = false;
	p_editor->set_brush_data(brush);
	p_editor->set_tool(p_tool);
	p_editor->set_operation(p_operation);
	const Vector3 position(32.f, 0.f, 32.f);
	p_editor->start_operation(position);
	for (int i = 0; i < p_dabs; i++) {
		p_editor->operate(position, 0.f);
	}
	Terrain3DTests::ExpectErrors expect; // Undo needs the editor plugin
	p_editor->stop_operation();
}

// Tools that blend fade within the slope range, and don't change anything outside of it
void test_slope_filter(Terrain3D *p_terrain) {
	Terrain3DData *data = p_terrain->get_data();
	Terrain3DEditor *editor = memnew(Terrain3DEditor);
	editor->set_terrain(p_terrain);
	// Slope increases with x, from 0 to 45 degrees
	fill_heights(p_terrain, [](const int p_x, const int p_z) { return real_t(p_x * p_x) / (2.f * SIZE); });

	for (const Vector2 &range : { Vector2(0.f, 30.f), Vector2(15.f, 35.f), Vector2(20.f, 24.f), Vector2(20.f, 90.f), Vector2(0.f, 90.f) }) {
		data->get_region(V2I_ZERO)->get_color_map()->fill(COLOR_ROUGHNESS);
		paint(editor, Terrain3DEditor::COLOR, range);
		int outside_changed = 0;
		int inside_partial = 0;
		int faded = 0;
		real_t most = 0.f;
		for (int x = 0; x < SIZE - 2; x++) { // The last has no slope, as it needs the next region
			const Vector3 pos(x + .5f, 0.f, 32.5f); // Brushes read the slope at the center
			const real_t slope = Math::rad_to_deg(data->get_normal(pos).angle_to(V3_UP));
			const real_t painted = 1.f - data->get_color(pos).r;
			most = MAX(most, painted);
			const real_t low = range.x > 0.f ? slope - range.x : 90.f; // Degrees within each end
			const real_t high = range.y < 90.f ? range.y - slope : 90.f;
			if (MIN(low, high) < 0.f) {
				outside_changed += painted != 0.f ? 1 : 0;
			} else if (MIN(low, high) > 5.f) {
				inside_partial += painted != 1.f ? 1 : 0;
			} else {
				faded += (painted > 0.1f && painted < 0.9f) ? 1 : 0;
			}
		}
		EXPECT_EQ(outside_changed, 0);
		EXPECT_EQ(inside_partial, 0);
		EXPECT_TRUE(most > 0.8f); // Narrow ranges are painted too
		EXPECT_EQ(faded > 0, range != Vector2(0.f, 90.f));
	}

	// Spraying a texture blends less near the end of the range, and base painting fills all of it
	for (int i = 0; i < 2; i++) {
		Ref<Terrain3DTextureAsset> texture;
		texture.instantiate();
		p_terrain->get_assets()->set_texture_asset(i, texture);
	}
	const Vector2 range(0.f, 30.f);
	auto blend_at = [&](const real_t p_slope) {
		const real_t x = Math::tan(Math::deg_to_rad(p_slope)) * SIZE;
		return data->get_control_blend(Vector3(Math::floor(x) + .5f, 0.f, 32.5f));
	};
	paint(editor, Terrain3DEditor::TEXTURE, range, 10);
	EXPECT_TRUE(blend_at(15.f) > 0.4f);
	EXPECT_TRUE(blend_at(27.5f) > 0.05f && blend_at(27.5f) < blend_at(15.f) - 0.05f);
	EXPECT_EQ(blend_at(31.f), 0.f);
	paint(editor, Terrain3DEditor::TEXTURE, range, 1, Terrain3DEditor::REPLACE);
	auto base_at = [&](const real_t p_slope) {
		return int(data->get_control_base_id(Vector3(Math::floor(Math::tan(Math::deg_to_rad(p_slope)) * SIZE) + .5f, 0.f, 32.5f)));
	};
	EXPECT_EQ(base_at(15.f), 1);
	EXPECT_EQ(base_at(29.f), 1);
	EXPECT_EQ(base_at(31.f), 0);
	memdelete(editor);
}

} // namespace

void test_editor(Terrain3D *p_terrain) {
	Terrain3D *terrain = Terrain3DTests::create_test_terrain(p_terrain, SIZE);
	test_erode(terrain);
	test_slope_filter(terrain);
	Terrain3DTests::free_test_terrain(terrain);
}
