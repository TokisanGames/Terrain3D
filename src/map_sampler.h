// Copyright © 2023-2026 Cory Petkovsek, Roope Palmroos, and Contributors.

#ifndef MAP_SAMPLER_CLASS_H
#define MAP_SAMPLER_CLASS_H

#include "constants.h"
#include "terrain_3d_data.h"

// Reads height, control, and color map data quickly, for code that makes many lookups at once, such as
// building meshes or collision shapes, raymarching, calculating normals, or averaging brush colors. Its
// functions match those of the same name in Terrain3DData, several of which use it internally, so using it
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

	// Region of the last lookup, and its map data, each read on first use
	Vector2i _region_loc = V2I_MAX;
	const Terrain3DRegion *_region = nullptr;
	uint32_t _maps_read = 0; // Bit per MapType
	const float *_height_map = nullptr;
	const float *_control_map = nullptr;
	const uint8_t *_color_map = nullptr;

	const uint8_t *_get_map_data(const Terrain3DRegion *p_region, const MapType p_map_type) const;
	void _read_blend();
	void _cache_region(const Vector2i &p_region_loc);
	int _get_index(const Vector2i &p_vgrid);
	const uint8_t *_read_map(const MapType p_map_type);
	const float *_get_height_map();
	const float *_get_control_map();
	const uint8_t *_get_color_map();

public:
	MapSampler(const Terrain3DData *p_data);
	Color get_pixel(const MapType p_map_type, const Vector2i &p_vgrid);
	real_t get_height(const Vector2i &p_vgrid);
	bool get_control(const Vector2i &p_vgrid, uint32_t &r_control);
	Color get_color(const Vector2i &p_vgrid);
	real_t get_modified_height(const Vector2i &p_vgrid);
	void get_modified_heights(const Rect2i &p_vgrid_rect, real_t *p_heights);
	real_t get_surface_height(const Vector3 &p_global_position);
	bool intersect_ray(const Vector3 &p_src_pos, const Vector3 &p_direction, const real_t p_max_distance, Vector3 &r_point);
	Vector3 get_normal(const Vector3 &p_global_position);
	real_t get_mesh_vertex_height(const int32_t p_lod, const Terrain3DData::HeightFilter p_filter, const Vector2i &p_vgrid);
};

// Inline Functions

// Returns the index of p_vgrid in the maps of its region, caching the region if it's different than the
// last lookup. Returns -1 if there is no region.
inline int MapSampler::_get_index(const Vector2i &p_vgrid) {
	const int region_size = _data->_region_size;
	const Vector2i region_loc = V2I_DIVIDE_FLOOR(p_vgrid, region_size);
	if (region_loc != _region_loc) {
		_cache_region(region_loc);
	}
	if (!_region) {
		return -1;
	}
	const Vector2i pixel = p_vgrid - region_loc * region_size;
	return pixel.y * region_size + pixel.x;
}

// Returns the data of a map of the cached region, reading it on first use. Call after _get_index().
inline const uint8_t *MapSampler::_read_map(const MapType p_map_type) {
	const uint8_t *data = nullptr;
	if (_region) {
		data = _get_map_data(_region, p_map_type);
	}
	_maps_read |= 1u << p_map_type;
	return data;
}

inline const float *MapSampler::_get_height_map() {
	if (!(_maps_read & (1u << TYPE_HEIGHT))) {
		_height_map = reinterpret_cast<const float *>(_read_map(TYPE_HEIGHT));
	}
	return _height_map;
}

inline const float *MapSampler::_get_control_map() {
	if (!(_maps_read & (1u << TYPE_CONTROL))) {
		_control_map = reinterpret_cast<const float *>(_read_map(TYPE_CONTROL));
	}
	return _control_map;
}

inline const uint8_t *MapSampler::_get_color_map() {
	if (!(_maps_read & (1u << TYPE_COLOR))) {
		_color_map = _read_map(TYPE_COLOR);
	}
	return _color_map;
}

// Expects descaled, snapped/floored global position - vertex grid
// Returns the stored height, or NAN if no region
inline real_t MapSampler::get_height(const Vector2i &p_vgrid) {
	const int index = _get_index(p_vgrid);
	return (index >= 0 && _get_height_map()) ? real_t(_get_height_map()[index]) : real_t(NAN);
}

// Sets r_control to the control map bits and returns true, or returns false if there is no region.
// Valid control values can have the bit pattern of a float NaN, so NaN can't mean no region.
inline bool MapSampler::get_control(const Vector2i &p_vgrid, uint32_t &r_control) {
	const int index = _get_index(p_vgrid);
	if (index < 0 || !_get_control_map()) {
		return false;
	}
	r_control = as_uint(_get_control_map()[index]);
	return true;
}

#endif // MAP_SAMPLER_CLASS_H
