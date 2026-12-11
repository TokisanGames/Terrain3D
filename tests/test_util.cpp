// Copyright © 2023-2026 Cory Petkovsek, Roope Palmroos, and Contributors.

#include "terrain_3d_util.h"
#include "tests.h"

// Tests the control map encoding, integer math, file names, and image helpers in terrain_3d_util

namespace {

void test_control_encoding() {
	// Every field round trips through encode and decode, alone and combined with the others
	uint32_t errors = 0;
	for (uint32_t i = 0; i < 32; i++) {
		errors += get_base(enc_base(i)) != i;
		errors += get_overlay(enc_overlay(i)) != i;
	}
	for (uint32_t i = 0; i < 256; i++) {
		errors += get_blend(enc_blend(i)) != i;
	}
	for (uint32_t i = 0; i < 16; i++) {
		errors += get_uv_rotation(enc_uv_rotation(i)) != i;
	}
	for (uint32_t i = 0; i < 8; i++) {
		errors += get_uv_scale(enc_uv_scale(i)) != i;
	}
	EXPECT_EQ(errors, 0u);

	uint32_t state = 7;
	errors = 0;
	for (int i = 0; i < 2000; i++) {
		state = state * 1664525u + 1013904223u;
		const uint8_t base = state >> 27, overlay = (state >> 22) & 0x1F, blend = (state >> 14) & 0xFF;
		const uint8_t rotation = (state >> 10) & 0xF, scale = (state >> 7) & 0x7;
		const bool hole = state & 4, nav = state & 2, autoshader = state & 1;
		const uint32_t control = enc_base(base) | enc_overlay(overlay) | enc_blend(blend) | enc_uv_rotation(rotation) |
				enc_uv_scale(scale) | enc_hole(hole) | enc_nav(nav) | enc_auto(autoshader);
		errors += get_base(control) != base || get_overlay(control) != overlay || get_blend(control) != blend;
		errors += get_uv_rotation(control) != rotation || get_uv_scale(control) != scale;
		errors += is_hole(control) != hole || is_nav(control) != nav || is_auto(control) != autoshader;
		// Through float, as stored in the control map
		errors += as_uint(as_float(control)) != control;
		errors += get_base(as_float(control)) != base || is_hole(as_float(control)) != hole;
	}
	EXPECT_EQ(errors, 0u);

	// Fields don't overlap, and out of range values are masked rather than spilling into other fields
	const uint32_t fields[] = { enc_base(31), enc_overlay(31), enc_blend(255), enc_uv_rotation(15), enc_uv_scale(7),
		enc_hole(true), enc_nav(true), enc_auto(true) };
	uint32_t all = 0;
	for (uint32_t field : fields) {
		EXPECT_EQ(all & field, 0u);
		all |= field;
	}
	EXPECT_EQ(enc_base(32), enc_base(0));
	EXPECT_EQ(enc_overlay(33), enc_overlay(1));
	EXPECT_EQ(enc_uv_rotation(16), enc_uv_rotation(0));
	EXPECT_EQ(enc_uv_scale(9), enc_uv_scale(1));
}

void test_integer_math() {
	// Floor and ceil division must be correct for negatives, which C++ truncates toward zero
	int errors = 0;
	for (int n = -300; n <= 300; n++) {
		for (int d : { 1, 2, 3, 7, 64, 256 }) {
			errors += int_divide_floor(n, d) != int(Math::floor(double(n) / d));
			errors += int_divide_ceil(n, d) != int(Math::ceil(double(n) / d));
		}
	}
	EXPECT_EQ(errors, 0);
	EXPECT_EQ(V2I_DIVIDE_FLOOR(Vector2i(-1, 64), 64), Vector2i(-1, 1));
	EXPECT_EQ(int_divide_round(5, 2), 3);
	EXPECT_EQ(int_divide_round(-5, 2), -3);
	EXPECT_EQ(int_divide_round(4, 3), 1);

	EXPECT_EQ(int_ceil_mult(65, 64), 128);
	EXPECT_EQ(int_ceil_mult(64, 64), 64);
	EXPECT_EQ(int_round_mult(95, 64), 64);
	EXPECT_EQ(int_round_mult(97, 64), 128);

	for (int size : { 64, 128, 256, 512, 1024, 2048 }) {
		EXPECT_TRUE(is_valid_region_size(size));
	}
	for (int size : { 0, -64, 32, 63, 65, 96, 4096 }) {
		EXPECT_FALSE(is_valid_region_size(size));
	}
}

void test_interpolation() {
	const Vector2 p00(2.f, 4.f), p11(3.f, 5.f);
	EXPECT_NEAR(bilerp(1.f, 2.f, 3.f, 4.f, p00, p11, p00), 1.f, 1e-5f);
	EXPECT_NEAR(bilerp(1.f, 2.f, 3.f, 4.f, p00, p11, Vector2(2.f, 5.f)), 2.f, 1e-5f);
	EXPECT_NEAR(bilerp(1.f, 2.f, 3.f, 4.f, p00, p11, Vector2(3.f, 4.f)), 3.f, 1e-5f);
	EXPECT_NEAR(bilerp(1.f, 2.f, 3.f, 4.f, p00, p11, p11), 4.f, 1e-5f);
	EXPECT_NEAR(bilerp(1.f, 2.f, 3.f, 4.f, p00, p11, Vector2(2.5f, 4.5f)), 2.5f, 1e-5f);

	EXPECT_EQ(smoothstep(0.f, 1.f, -1.f), 0.f);
	EXPECT_EQ(smoothstep(0.f, 1.f, 2.f), 1.f);
	EXPECT_NEAR(smoothstep(0.f, 1.f, .5f), .5f, 1e-6f);
}

void test_file_names() {
	// Every valid region location round trips through its file name
	int errors = 0;
	for (int y = -16; y < 16; y++) {
		for (int x = -16; x < 16; x++) {
			const Vector2i loc(x, y);
			errors += Util::filename_to_location(Util::location_to_filename(loc)) != loc;
		}
	}
	EXPECT_EQ(errors, 0);
	EXPECT_EQ(Util::location_to_filename(Vector2i(-1, 2)), String("terrain3d-01_02.res"));
	EXPECT_EQ(Util::location_to_filename(Vector2i(0, -16)), String("terrain3d_00-16.res"));

	{
		Terrain3DTests::ExpectErrors expect_errors;
		EXPECT_EQ(Util::filename_to_location("terrain3d_ab_cd.res"), V2I_MAX);
		EXPECT_EQ(Util::filename_to_location(""), V2I_MAX);
	}
}

void test_images() {
	const Ref<Image> null_image;
	const Ref<Image> empty_image = memnew(Image);

	// Null and empty images are rejected without crashing
	{
		Terrain3DTests::ExpectErrors expect_errors;
		EXPECT_EQ(Util::get_min_max(null_image), V2(INFINITY));
		EXPECT_EQ(Util::get_min_max(empty_image), V2(INFINITY));
		EXPECT_TRUE(Util::get_thumbnail(null_image).is_null());
		EXPECT_TRUE(Util::get_thumbnail(empty_image).is_null());
		EXPECT_TRUE(Util::black_to_alpha(null_image).is_null());
		EXPECT_TRUE(Util::luminance_to_height(null_image).is_null());
		EXPECT_TRUE(Util::luminance_to_height(empty_image).is_null());
		EXPECT_TRUE(Util::pack_image(null_image, null_image, null_image, false, false, false, 0, 0).is_null());
		EXPECT_TRUE(Util::pack_image(empty_image, empty_image, null_image, false, false, false, 0, 0).is_null());
	}

	// get_filled_image
	Ref<Image> filled = Util::get_filled_image(Vector2i(16, 8), Color(.25f, .5f, .75f, 1.f), false, Image::FORMAT_RGBAF);
	EXPECT_TRUE(filled.is_valid() && filled->get_size() == Vector2i(16, 8) && filled->get_format() == Image::FORMAT_RGBAF);
	EXPECT_TRUE(filled.is_valid() && filled->get_pixel(15, 7).is_equal_approx(Color(.25f, .5f, .75f, 1.f)));
	Ref<Image> mipmapped = Util::get_filled_image(Vector2i(16, 16), Color(1.f, 0.f, 0.f, 1.f), true, Image::FORMAT_RGBA8);
	EXPECT_TRUE(mipmapped.is_valid() && mipmapped->has_mipmaps());
	Ref<Image> checkered = Util::get_filled_image(Vector2i(16, 16), Color(1.f, 1.f, 1.f, -1.f), false, Image::FORMAT_RGBA8);
	EXPECT_TRUE(checkered.is_valid() && checkered->get_pixel(0, 0) != checkered->get_pixel(15, 0));

	// get_min_max reads the red channel
	Ref<Image> heights = Util::get_filled_image(Vector2i(8, 8), Color(2.f, 0.f, 0.f, 1.f), false, Image::FORMAT_RF);
	heights->set_pixel(3, 4, Color(-5.f, 0.f, 0.f, 1.f));
	heights->set_pixel(7, 7, Color(9.f, 0.f, 0.f, 1.f));
	EXPECT_EQ(Util::get_min_max(heights), Vector2(-5.f, 9.f));

	// get_thumbnail clamps tiny sizes to 8x8 and returns RGB8
	Ref<Image> thumb = Util::get_thumbnail(heights, Vector2i(1, 1));
	EXPECT_TRUE(thumb.is_valid() && thumb->get_size() == Vector2i(8, 8) && thumb->get_format() == Image::FORMAT_RGB8);

	// black_to_alpha stores luminance in alpha
	Ref<Image> color = Util::get_filled_image(Vector2i(4, 4), Color(.2f, .6f, .4f, 1.f), false, Image::FORMAT_RGBAF);
	Ref<Image> alpha = Util::black_to_alpha(color);
	EXPECT_TRUE(alpha.is_valid());
	if (alpha.is_valid()) {
		EXPECT_NEAR(alpha->get_pixel(1, 1).a, Color(.2f, .6f, .4f).get_luminance(), 1e-4f);
	}

	// pack_image puts the second image's channel in alpha, and rejects mismatched sizes and channels
	Ref<Image> rgb = Util::get_filled_image(Vector2i(4, 4), Color(.5f, .25f, 1.f, 1.f), false, Image::FORMAT_RGBA8);
	Ref<Image> src_a = Util::get_filled_image(Vector2i(4, 4), Color(0.f, .2f, 0.f, 1.f), false, Image::FORMAT_RGBA8);
	src_a->set_pixel(0, 0, Color(0.f, .6f, 0.f, 1.f));
	Ref<Image> packed = Util::pack_image(rgb, src_a, null_image, false, false, false, 1, 0);
	EXPECT_TRUE(packed.is_valid());
	if (packed.is_valid()) {
		EXPECT_NEAR(packed->get_pixel(1, 1).a, .2f, 1.f / 255.f);
		EXPECT_NEAR(packed->get_pixel(1, 1).r, .5f, 1.f / 255.f);
	}
	Ref<Image> inverted = Util::pack_image(rgb, src_a, null_image, true, true, false, 1, 0);
	if (inverted.is_valid()) {
		EXPECT_NEAR(inverted->get_pixel(1, 1).g, .75f, 1.f / 255.f);
		EXPECT_NEAR(inverted->get_pixel(1, 1).a, .8f, 1.f / 255.f);
	}
	// Normalizing stretches the alpha source's range, here .2 - .6, to 0 - 1
	Ref<Image> normalized = Util::pack_image(rgb, src_a, null_image, false, false, true, 1, 0);
	EXPECT_TRUE(normalized.is_valid());
	if (normalized.is_valid()) {
		EXPECT_NEAR(normalized->get_pixel(1, 1).a, 0.f, 1.f / 255.f);
		EXPECT_NEAR(normalized->get_pixel(0, 0).a, 1.f, 1.f / 255.f);
	}
	Ref<Image> small = Util::get_filled_image(Vector2i(2, 2), Color(1.f, 1.f, 1.f, 1.f), false, Image::FORMAT_RGBA8);
	{
		Terrain3DTests::ExpectErrors expect_errors;
		EXPECT_TRUE(Util::pack_image(rgb, small, null_image, false, false, false, 0, 0).is_null());
		EXPECT_TRUE(Util::pack_image(rgb, src_a, small, false, false, false, 0, 0).is_null());
		EXPECT_TRUE(Util::pack_image(rgb, src_a, null_image, false, false, false, 4, 0).is_null());
		EXPECT_TRUE(Util::pack_image(rgb, src_a, rgb, false, false, false, 0, 4).is_null());
	}

	// luminance_to_height stretches luminance to 0 - 1
	Ref<Image> lum_src = Util::get_filled_image(Vector2i(4, 4), Color(.3f, .3f, .3f, 1.f), false, Image::FORMAT_RGBA8);
	lum_src->set_pixel(0, 0, Color(.7f, .7f, .7f, 1.f));
	Ref<Image> lum = Util::luminance_to_height(lum_src);
	EXPECT_TRUE(lum.is_valid());
	if (lum.is_valid()) {
		EXPECT_NEAR(lum->get_pixel(1, 1).r, 0.f, 2.f / 255.f);
		EXPECT_NEAR(lum->get_pixel(0, 0).r, 1.f, 2.f / 255.f);
	}
}

} // namespace

void test_util(Terrain3D *p_terrain) {
	test_control_encoding();
	test_integer_math();
	test_interpolation();
	test_file_names();
	test_images();
}
