// Copyright © 2023-2026 Cory Petkovsek, Roope Palmroos, and Contributors.

#ifndef TERRAIN3D_TESTS_H
#define TERRAIN3D_TESTS_H

#include "godot_compat.h"

// Terrain3D test suite
//
// Built into debug builds only, where SConstruct defines TERRAIN3D_TESTS. Run it by loading a scene
// with a Terrain3D node and passing the user argument --terrain3d-tests. Results are printed, then
// Godot quits with exit code 0 on success, or 1 on failure. eg:
//   godot --path project res://demo/Demo.tscn -- --terrain3d-tests
// Run only some suites with a comma separated list:
//   godot --path project res://demo/Demo.tscn -- --terrain3d-tests=util,data
//
// Most suites build their own small terrain with create_test_terrain(), so they don't depend on the
// scene. The height suite compares against the scene's terrain, so needs one with regions, eg. the demo.
// Tests that need the compiled shader, such as world background blending, are skipped with --headless.
//
// Writing tests:
// - Test behavior that would hurt users if it broke: data integrity, coordinate math, round trips,
//   clamping, and not crashing on bad input from scripts. Skip trivial getters and setters.
// - Prefer checking results against an independent calculation over hard coding many values.
// - Godot errors printed while testing bad input are expected. Only FAILED lines are failures.
// - Add a suite by writing a function in a test_*.cpp file, declaring it below, and listing it in
//   tests.cpp.

class Terrain3D;
class Terrain3DRegion;

namespace Terrain3DTests {
inline int checks = 0;
inline int failures = 0;

inline void fail(const String &p_message, const char *p_file, const int p_line) {
	failures++;
	UtilityFunctions::print("FAILED: ", p_message, " (", p_file, ":", p_line, ")");
}

// Converts values for printing, including types Variant can't hold directly
template <typename T>
Variant to_variant(const T &p_value) { return Variant(p_value); }
inline Variant to_variant(const uint8_t p_value) { return Variant(int64_t(p_value)); }
inline Variant to_variant(const uint16_t p_value) { return Variant(int64_t(p_value)); }
inline Variant to_variant(const uint32_t p_value) { return Variant(int64_t(p_value)); }
inline Variant to_variant(const char *p_value) { return Variant(String(p_value)); }

// Silences Godot errors while it exists, for tests that check bad input is rejected. Create it in a
// scope around only the calls expected to print errors, so unexpected errors still show.
struct ExpectErrors {
	const bool was_printing;
	ExpectErrors() :
			was_printing(Engine::get_singleton()->is_printing_error_messages()) {
		Engine::get_singleton()->set_print_error_messages(false);
	}
	~ExpectErrors() { Engine::get_singleton()->set_print_error_messages(was_printing); }
};

// Creates an empty Terrain3D beside p_terrain in the scene tree, without a data directory, so tests
// can change it freely. Free it with free_test_terrain().
Terrain3D *create_test_terrain(Terrain3D *p_terrain, const int p_region_size = 64, const real_t p_vertex_spacing = 1.f);
void free_test_terrain(Terrain3D *p_terrain);

// Adds a region filled with heights from test_height(), and returns it
Ref<Terrain3DRegion> add_test_region(Terrain3D *p_terrain, const Vector2i &p_region_loc);

// Deterministic, smooth height for any vertex, so tests can verify data without storing it
real_t test_height(const Vector2i &p_vgrid);

} //namespace Terrain3DTests

#define EXPECT_TRUE(cond) \
	do { \
		Terrain3DTests::checks++; \
		if (!(cond)) { \
			Terrain3DTests::fail(#cond, __FILE__, __LINE__); \
		} \
	} while (0)

#define EXPECT_FALSE(cond) EXPECT_TRUE(!(cond))

// Prints both values on failure
#define EXPECT_EQ(actual, expected) \
	do { \
		Terrain3DTests::checks++; \
		const auto _actual = (actual); \
		const auto _expected = (expected); \
		if (!(_actual == _expected)) { \
			Terrain3DTests::fail(String(#actual) + " == " + #expected + ", got " + \
							Terrain3DTests::to_variant(_actual).stringify() + ", expected " + \
							Terrain3DTests::to_variant(_expected).stringify(), \
					__FILE__, __LINE__); \
		} \
	} while (0)

#define EXPECT_NEAR(actual, expected, tolerance) \
	do { \
		Terrain3DTests::checks++; \
		const double _actual = double(actual); \
		const double _expected = double(expected); \
		if (!(std::abs(_actual - _expected) <= double(tolerance))) { \
			Terrain3DTests::fail(String(#actual) + " ~= " + #expected + ", got " + String::num(_actual) + \
							", expected " + String::num(_expected), \
					__FILE__, __LINE__); \
		} \
	} while (0)

void run_tests(Terrain3D *p_terrain, const String &p_filter = "");

// Test suites
void test_differs(Terrain3D *p_terrain);
void test_util(Terrain3D *p_terrain);
void test_region(Terrain3D *p_terrain);
void test_data(Terrain3D *p_terrain);
void test_height(Terrain3D *p_terrain);
void test_collision(Terrain3D *p_terrain);
void test_assets(Terrain3D *p_terrain);
void test_properties(Terrain3D *p_terrain);
void test_editor(Terrain3D *p_terrain);
void test_origin(Terrain3D *p_terrain);

#endif // TERRAIN3D_TESTS_H
