// Copyright © 2023-2026 Cory Petkovsek, Roope Palmroos, and Contributors.

// Included before the guard, so if this file is included first, terrain_3d_data.h includes it back
// and defines MapSampler before its inline functions that use it
#include "terrain_3d_data.h"

#ifndef MAP_SAMPLER_CLASS_H
#define MAP_SAMPLER_CLASS_H

#include "constants.h"

// Reads height, control, and color map data quickly, for code that makes many lookups at once, such as
// building meshes or collision shapes, raymarching, calculating normals, or averaging brush colors. Its
// functions match those of the same name in Terrain3DData, which use it internally, so using it
// directly is optional.
// - It remembers the map data of the last region read, so lookups in the same region read the maps
//   directly, without Image::get_pixel() or region lookups.
// - It reads world background settings from the material once, on the first modified height lookup.
// Make a local variable for the duration of a task, such as in a loop, and let it go out of scope when
// done. It holds raw pointers to region maps, so don't retain it in a member variable or across
// frames, as regions, maps, or material settings may change in between.
class MapSampler {
	const Terrain3DData *_data = nullptr;

	// World background settings that blend heights to ground_level beyond regions, read on first use
	bool _blend_read = false;
	bool _blend = false;
	real_t _ground_level = 0.f;
	real_t _region_blend = 0.f;

	// Map data of the last region read
	Vector2i _region_loc = V2I_MAX;
	const float *_height_map = nullptr;
	const float *_control_map = nullptr;
	const uint8_t *_color_map = nullptr;

	const uint8_t *_get_map_data(const Terrain3DRegion *p_region, const MapType p_map_type) const;
	void _read_blend();
	void _cache_region(const Vector2i &p_region_loc);
	int _get_index(const Vector2i &p_vgrid);

public:
	MapSampler(const Terrain3DData *p_data);
	Color get_pixel(const MapType p_map_type, const Vector2i &p_vgrid);
	real_t get_height(const Vector2i &p_vgrid);
	bool get_control(const Vector2i &p_vgrid, uint32_t &r_control);
	Color get_color(const Vector2i &p_vgrid);
	real_t get_modified_height(const Vector2i &p_vgrid);
	void get_modified_heights(const Rect2i &p_vgrid_rect, real_t *p_heights);
	real_t get_surface_height(const Vector3 &p_global_position);
	Vector3 get_normal(const Vector3 &p_global_position);
	real_t get_mesh_vertex_height(const int32_t p_lod, const Terrain3DData::HeightFilter p_filter, const Vector2i &p_vgrid);
};

// Inline Functions

// Returns the index of p_vgrid in the maps of its region, caching them if it's a different region than
// the last lookup. Returns -1 if there is no region or maps.
inline int MapSampler::_get_index(const Vector2i &p_vgrid) {
	const int region_size = _data->_region_size;
	const Vector2i region_loc = V2I_DIVIDE_FLOOR(p_vgrid, region_size);
	if (region_loc != _region_loc) {
		_cache_region(region_loc);
	}
	if (!_height_map && !_control_map && !_color_map) {
		return -1;
	}
	const Vector2i pixel = p_vgrid - region_loc * region_size;
	return pixel.y * region_size + pixel.x;
}

// Expects descaled, snapped/floored global position - vertex grid
// Returns the stored height, or NAN if no region
inline real_t MapSampler::get_height(const Vector2i &p_vgrid) {
	const int index = _get_index(p_vgrid);
	return (index >= 0 && _height_map) ? real_t(_height_map[index]) : real_t(NAN);
}

// Sets r_control to the control map bits and returns true, or returns false if there is no region.
// Valid control values can have the bit pattern of a float NaN, so NaN can't mean no region.
inline bool MapSampler::get_control(const Vector2i &p_vgrid, uint32_t &r_control) {
	const int index = _get_index(p_vgrid);
	if (index < 0 || !_control_map) {
		return false;
	}
	r_control = as_uint(_control_map[index]);
	return true;
}

#endif // MAP_SAMPLER_CLASS_H
