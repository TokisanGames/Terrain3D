// Copyright © 2023-2026 Cory Petkovsek, Roope Palmroos, and Contributors.

#include "terrain_3d.h"
#include "terrain_3d_mesh_asset.h"
#include "terrain_3d_texture_asset.h"
#include "tests.h"

using namespace Terrain3DTests;

// Sets every editable property to extreme and empty values, as a script or the inspector might, and
// checks nothing crashes and the terrain still works. Values left outside of the inspector's range,
// or not finite, are listed for information but aren't failures. Each property is restored after.

namespace {

// Properties that load or replace data, or are tested elsewhere
const char *SKIPPED[] = { "data_directory", "debug_level", "material", "assets", "region_size" };

bool skipped(const String &p_name) {
	for (const char *name : SKIPPED) {
		if (p_name == name) {
			return true;
		}
	}
	return false;
}

Array extreme_values(const Variant::Type p_type) {
	Array values;
	switch (p_type) {
		case Variant::BOOL:
			values.append_array(Array::make(true, false));
			break;
		case Variant::INT:
			values.append_array(Array::make(0, -1, INT32_MIN, INT32_MAX, int64_t(1) << 40));
			break;
		case Variant::FLOAT:
			values.append_array(Array::make(0.f, -1.f, -1e30f, 1e30f, NAN, INFINITY));
			break;
		case Variant::STRING:
			values.append_array(Array::make(String(), String("x").repeat(5000)));
			break;
		case Variant::VECTOR2:
			values.append_array(Array::make(Vector2(), Vector2(-1e30f, 1e30f), Vector2(NAN, NAN)));
			break;
		case Variant::VECTOR2I:
			values.append_array(Array::make(Vector2i(), Vector2i(-1, -1), V2I_MAX));
			break;
		case Variant::VECTOR3:
			values.append_array(Array::make(Vector3(), Vector3(-1e30f, 1e30f, NAN)));
			break;
		case Variant::COLOR:
			values.append_array(Array::make(Color(), Color(-1.f, 1e10f, NAN, -1.f)));
			break;
		case Variant::OBJECT:
			values.append(Variant());
			break;
		case Variant::ARRAY:
			values.append(Array());
			break;
		case Variant::DICTIONARY:
			values.append(Dictionary());
			break;
		default:
			break;
	}
	return values;
}

bool is_finite(const Variant &p_value) {
	switch (p_value.get_type()) {
		case Variant::FLOAT:
			return std::isfinite(double(p_value));
		case Variant::VECTOR2:
			return Vector2(p_value).is_finite();
		case Variant::VECTOR3:
			return Vector3(p_value).is_finite();
		default:
			return true;
	}
}

// Returns false if a range hinted number is outside of its range, unless the hint allows it
bool in_range(const Dictionary &p_property, const Variant &p_value) {
	if (int(p_property["hint"]) != PROPERTY_HINT_RANGE) {
		return true;
	}
	const PackedStringArray hint = String(p_property["hint_string"]).split(",");
	if (hint.size() < 2 || (p_value.get_type() != Variant::INT && p_value.get_type() != Variant::FLOAT)) {
		return true;
	}
	const double value = p_value;
	const double tolerance = 1e-4;
	if (!hint.has("or_less") && value < hint[0].to_float() - tolerance) {
		return false;
	}
	if (!hint.has("or_greater") && value > hint[1].to_float() + tolerance) {
		return false;
	}
	return true;
}

void test_object(Object *p_object, const String &p_label) {
	PackedStringArray unclamped;
	int properties = 0;
	const TypedArray<Dictionary> property_list = p_object->get_property_list();
	const String class_name = p_object->get_class();
	String category;
	for (const Dictionary &property : property_list) {
		const String name = property["name"];
		const int usage = property["usage"];
		const Variant::Type type = Variant::Type(int(property["type"]));
		// Only test properties of this class, not those inherited from Godot classes like Node3D
		if (usage & PROPERTY_USAGE_CATEGORY) {
			category = name;
			continue;
		}
		if (category != class_name || !(usage & PROPERTY_USAGE_EDITOR) || (usage & PROPERTY_USAGE_READ_ONLY) || skipped(name) ||
				int(property["hint"]) == PROPERTY_HINT_RESOURCE_TYPE) {
			continue;
		}
		properties++;
		const Variant original = p_object->get(name);
		for (const Variant &value : extreme_values(type)) {
			if (type == Variant::STRING) {
				// Long names are truncated with a warning
				Terrain3DTests::ExpectErrors expect_errors;
				p_object->set(name, value);
			} else {
				p_object->set(name, value);
			}
			const Variant result = p_object->get(name);
			if (!is_finite(result) || !in_range(property, result)) {
				unclamped.push_back(name);
			}
		}
		p_object->set(name, original);
	}
	UtilityFunctions::print("  Tested ", properties, " properties of ", p_label);
	if (!unclamped.is_empty()) {
		// Godot's ranges are for the inspector. Scripts can set any value. Not a failure.
		PackedStringArray names;
		for (const String &name : unclamped) {
			if (!names.has(name)) {
				names.push_back(name);
			}
		}
		UtilityFunctions::print("  Note: accepts values outside the inspector range: ", String(", ").join(names));
	}
}

bool has_property(const Object *p_object, const String &p_name) {
	const TypedArray<Dictionary> list = p_object->get_property_list();
	for (int i = 0; i < list.size(); i++) {
		if (String(Dictionary(list[i])["name"]) == p_name) {
			return true;
		}
	}
	return false;
}

// Shader parameters appear as properties of the material, and follow changes to the shader
void test_shader_params(Terrain3D *p_terrain) {
	if (DisplayServer::get_singleton()->get_name() == "headless") {
		UtilityFunctions::print("  Skipped shader parameters, which need a compiled shader");
		return;
	}
	Ref<Terrain3DMaterial> material = p_terrain->get_material();
	Ref<Shader> shader;
	shader.instantiate();
	shader->set_code("shader_type spatial; uniform float test_a = 0.25; uniform vec3 _private;");
	material->set_shader_override(shader);
	material->set_shader_override_enabled(true);
	EXPECT_TRUE(has_property(material.ptr(), "test_a"));
	EXPECT_FALSE(has_property(material.ptr(), "_private"));
	EXPECT_NEAR(material->get("test_a"), 0.25f, 1e-6);
	material->set("test_a", 0.75f);
	EXPECT_NEAR(material->get("test_a"), 0.75f, 1e-6);

	// Editing the shader updates the list
	shader->set_code("shader_type spatial; uniform float test_a = 0.25; uniform float test_b = 0.5;");
	EXPECT_TRUE(has_property(material.ptr(), "test_b"));
	EXPECT_NEAR(material->get("test_b"), 0.5f, 1e-6);
	EXPECT_NEAR(material->get("test_a"), 0.75f, 1e-6);

	// Changing the saved dictionary doesn't change the material
	Dictionary saved = material->get("_shader_parameters");
	EXPECT_TRUE(saved.has("test_a"));
	saved["test_a"] = 0.1f;
	EXPECT_NEAR(Dictionary(material->get("_shader_parameters"))["test_a"], 0.75f, 1e-6);

	material->set_shader_override_enabled(false);
	EXPECT_FALSE(has_property(material.ptr(), "test_a"));
	material->set_shader_override(Ref<Shader>());
}

} // namespace

void test_properties(Terrain3D *p_terrain) {
	Terrain3D *terrain = create_test_terrain(p_terrain);
	add_test_region(terrain, Vector2i(0, 0));
	test_object(terrain, "Terrain3D");
	test_object(terrain->get_material().ptr(), "Terrain3DMaterial");

	Ref<Terrain3DTextureAsset> texture;
	texture.instantiate();
	test_object(texture.ptr(), "Terrain3DTextureAsset");
	Ref<Terrain3DMeshAsset> mesh;
	mesh.instantiate();
	test_object(mesh.ptr(), "Terrain3DMeshAsset");

	test_shader_params(terrain);

	// Values that once broke rendering are rejected or clamped
	{
		Terrain3DTests::ExpectErrors expect_errors;
		terrain->set_vertex_spacing(NAN);
		terrain->set_vertex_spacing(INFINITY);
	}
	EXPECT_EQ(terrain->get_vertex_spacing(), 1.f);
	Ref<Terrain3DMaterial> material = terrain->get_material();
	material->set_texture_filtering(Terrain3DMaterial::TextureFiltering(99));
	EXPECT_EQ(int(material->get_texture_filtering()), int(Terrain3DMaterial::NEAREST));
	material->set_texture_filtering(Terrain3DMaterial::TextureFiltering(-1));
	EXPECT_EQ(int(material->get_texture_filtering()), int(Terrain3DMaterial::LINEAR_ANISOTROPIC));

	// The terrain still works after all of that
	EXPECT_EQ(terrain->get_data()->get_height(Vector3(5.f, 0.f, 5.f)), test_height(Vector2i(5, 5)));
	free_test_terrain(terrain);
}
