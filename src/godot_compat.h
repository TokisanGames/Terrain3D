// Copyright © 2023-2026 Cory Petkovsek, Roope Palmroos, and Contributors.

#ifndef GODOT_COMPAT_H
#define GODOT_COMPAT_H

// All Godot API includes go here, and only here, so Terrain3D can be built
// either as a GDExtension with godot-cpp, or as an engine module (issue #978).

#if defined(GDEXTENSION) && !defined(GODOT_MODULE)

#include <godot_cpp/classes/array_mesh.hpp>
#include <godot_cpp/classes/camera3d.hpp>
#include <godot_cpp/classes/collision_shape3d.hpp>
#include <godot_cpp/classes/color_rect.hpp>
#include <godot_cpp/classes/compositor.hpp>
#include <godot_cpp/classes/dir_access.hpp>
#include <godot_cpp/classes/directional_light3d.hpp>
#include <godot_cpp/classes/editor_file_system.hpp>
#include <godot_cpp/classes/editor_interface.hpp>
#include <godot_cpp/classes/editor_paths.hpp>
#include <godot_cpp/classes/engine.hpp>
#include <godot_cpp/classes/environment.hpp>
#include <godot_cpp/classes/fast_noise_lite.hpp>
#include <godot_cpp/classes/file_access.hpp>
#include <godot_cpp/classes/geometry_instance3d.hpp>
#include <godot_cpp/classes/gradient.hpp>
#include <godot_cpp/classes/height_map_shape3d.hpp>
#include <godot_cpp/classes/image.hpp>
#include <godot_cpp/classes/image_texture.hpp>
#include <godot_cpp/classes/label3d.hpp>
#include <godot_cpp/classes/material.hpp>
#include <godot_cpp/classes/mesh.hpp>
#include <godot_cpp/classes/mesh_instance3d.hpp>
#include <godot_cpp/classes/multi_mesh.hpp>
#include <godot_cpp/classes/multi_mesh_instance3d.hpp>
#include <godot_cpp/classes/navigation_mesh.hpp>
#include <godot_cpp/classes/navigation_mesh_source_geometry_data3d.hpp>
#include <godot_cpp/classes/navigation_server3d.hpp>
#include <godot_cpp/classes/node.hpp>
#include <godot_cpp/classes/node3d.hpp>
#include <godot_cpp/classes/noise_texture2d.hpp>
#include <godot_cpp/classes/object.hpp>
#include <godot_cpp/classes/os.hpp>
#include <godot_cpp/classes/packed_scene.hpp>
#include <godot_cpp/classes/physics_direct_space_state3d.hpp>
#include <godot_cpp/classes/physics_material.hpp>
#include <godot_cpp/classes/physics_ray_query_parameters3d.hpp>
#include <godot_cpp/classes/project_settings.hpp>
#include <godot_cpp/classes/quad_mesh.hpp>
#include <godot_cpp/classes/reg_ex.hpp>
#include <godot_cpp/classes/reg_ex_match.hpp>
#include <godot_cpp/classes/rendering_server.hpp>
#include <godot_cpp/classes/resource.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/classes/resource_saver.hpp>
#include <godot_cpp/classes/scene_tree.hpp>
#include <godot_cpp/classes/shader.hpp>
#include <godot_cpp/classes/shader_material.hpp>
#include <godot_cpp/classes/standard_material3d.hpp>
#include <godot_cpp/classes/static_body3d.hpp>
#include <godot_cpp/classes/sub_viewport.hpp>
#include <godot_cpp/classes/surface_tool.hpp>
#include <godot_cpp/classes/texture2d.hpp>
#include <godot_cpp/classes/time.hpp>
#include <godot_cpp/classes/viewport_texture.hpp>
#include <godot_cpp/classes/world3d.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/core/version.hpp>
#include <godot_cpp/templates/hash_map.hpp>
#include <godot_cpp/templates/hash_set.hpp>
#include <godot_cpp/templates/local_vector.hpp>
#include <godot_cpp/templates/pair.hpp>
#include <godot_cpp/variant/callable.hpp>
#include <godot_cpp/variant/color.hpp>
#include <godot_cpp/variant/utility_functions.hpp>
#include <godot_cpp/variant/vector2.hpp>
#include <godot_cpp/variant/vector2i.hpp>
#include <godot_cpp/variant/vector3.hpp>

using namespace godot;

#else // Engine module

// Engine includes for module builds go here.

#include "core/error/error_macros.h"
#include "core/io/resource_loader.h"
#include "core/io/resource_saver.h"
#include "core/math/math_funcs.h"
#include "core/string/print_string.h"
#include "core/variant/variant_utility.h"
#include "servers/rendering/rendering_server.h"

// Replaces godot-cpp's UtilityFunctions, used by LOG() and ASSERT().
struct UtilityFunctions {
	template <typename... Args>
	static void print(const Args &...p_args) { print_line(p_args...); }

	template <typename... Args>
	static void push_error(const Args &...p_args) {
		Variant args[] = { Variant(p_args)... };
		ERR_PRINT(stringify_variants(Span(args, sizeof...(p_args))));
	}

	template <typename... Args>
	static void push_warning(const Args &...p_args) {
		Variant args[] = { Variant(p_args)... };
		WARN_PRINT(stringify_variants(Span(args, sizeof...(p_args))));
	}

	static double randf() { return Math::randf(); }
	static int64_t floori(const double p_x) { return int64_t(Math::floor(p_x)); }
	static String error_string(const Error p_error) { return VariantUtilityFunctions::error_string(p_error); }
};

// The engine's ResourceLoader and ResourceSaver use static functions, while godot-cpp
// uses singletons. These provide singletons for RLDR and RSVR in constants.h.
struct ResourceLoaderSingleton {
	template <typename... Args>
	Ref<Resource> load(Args &&...p_args) { return ResourceLoader::load(std::forward<Args>(p_args)...); }

	template <typename... Args>
	bool exists(Args &&...p_args) { return ResourceLoader::exists(std::forward<Args>(p_args)...); }

	static ResourceLoaderSingleton *get_singleton() {
		static ResourceLoaderSingleton singleton;
		return &singleton;
	}
};

struct ResourceSaverSingleton {
	template <typename... Args>
	Error save(Args &&...p_args) { return ResourceSaver::save(std::forward<Args>(p_args)...); }

	static ResourceSaverSingleton *get_singleton() {
		static ResourceSaverSingleton singleton;
		return &singleton;
	}
};

// The engine defines RS as RenderingServer. Terrain3D defines RS as the
// RenderingServer singleton in constants.h. All engine headers must be
// included above this line.
#undef RS

#endif // GDEXTENSION

#endif // GODOT_COMPAT_H
