// Copyright © 2023-2026 Cory Petkovsek, Roope Palmroos, and Contributors.

#include "map_sampler.h"
#include "godot_compat.h"
#include "logger.h"
#include "terrain_3d.h"

namespace {

// Visits the squares of a grid that a ray crosses on XZ, in order
struct GridWalk {
	Vector2i loc; // Current square
	double next_x, next_z; // Distance along the ray where it crosses into the next square on each axis
	double delta_x, delta_z; // Distance between crossings
	Vector2i step;

	GridWalk(const double p_x, const double p_z, const double p_dir_x, const double p_dir_z, const double p_size, const double p_start) {
		loc = Vector2i(int(std::floor((p_x + p_dir_x * p_start) / p_size)), int(std::floor((p_z + p_dir_z * p_start) / p_size)));
		step = Vector2i(p_dir_x < 0. ? -1 : 1, p_dir_z < 0. ? -1 : 1);
		delta_x = p_dir_x != 0. ? p_size / std::abs(p_dir_x) : double(INFINITY);
		delta_z = p_dir_z != 0. ? p_size / std::abs(p_dir_z) : double(INFINITY);
		next_x = p_dir_x != 0. ? ((loc.x + (p_dir_x > 0. ? 1 : 0)) * p_size - p_x) / p_dir_x : double(INFINITY);
		next_z = p_dir_z != 0. ? ((loc.y + (p_dir_z > 0. ? 1 : 0)) * p_size - p_z) / p_dir_z : double(INFINITY);
	}
	double get_end() const { return MIN(next_x, next_z); }
	void advance() {
		if (next_x < next_z) {
			loc.x += step.x;
			next_x += delta_x;
		} else {
			loc.y += step.y;
			next_z += delta_z;
		}
	}
};

// Returns the first s in 0 to p_end where a * s^2 + b * s + c crosses to 0 or below, or -1 if it doesn't
double first_crossing(const double a, const double b, const double c, const double p_end) {
	if (c <= 0.) {
		return 0.;
	}
	double s = -1.;
	if (std::abs(a) < 1e-12) {
		s = b < 0. ? -c / b : -1.;
	} else {
		const double discriminant = b * b - 4. * a * c;
		if (discriminant < 0.) {
			return -1.;
		}
		const double q = -.5 * (b + (b < 0. ? -1. : 1.) * std::sqrt(discriminant));
		const double s0 = q / a;
		const double s1 = q != 0. ? c / q : -1.;
		s = (s0 >= 0. && (s1 < 0. || s0 < s1)) ? s0 : s1;
	}
	return s <= p_end ? s : -1.;
}

} // namespace

///////////////////////////
// Private Functions
///////////////////////////

// Returns the raw data of a map, or nullptr if the map is missing or isn't the expected format or size,
// eg. if set on a region without sanitizing it.
const uint8_t *MapSampler::_get_map_data(const Terrain3DRegion *p_region, const MapType p_map_type) const {
	Image *map = p_region->get_map_ptr(p_map_type);
	if (!map || map->get_format() != Terrain3DRegion::FORMAT[p_map_type] || map->get_width() != _data->_region_size || map->get_height() != _data->_region_size) {
		return nullptr;
	}
	return map->ptr();
}

// Reads world background settings from the material, once for all lookups
void MapSampler::_read_blend() {
	_blend_read = true;
	if (!_data->_terrain) {
		return;
	}
	const Ref<Terrain3DMaterial> material = _data->_terrain->get_material();
	if (material.is_null()) {
		return;
	}
	const Terrain3DMaterial::WorldBackground bg_mode = material->get_world_background();
	if (bg_mode != Terrain3DMaterial::WorldBackground::FLAT && bg_mode != Terrain3DMaterial::WorldBackground::NOISE) {
		return;
	}
	Variant var_gl = material->get("ground_level");
	Variant var_rb = material->get("region_blend");
	if (var_gl.get_type() == Variant::NIL || var_rb.get_type() == Variant::NIL) {
		return;
	}
	_blend = true;
	_ground_level = var_gl;
	_region_blend = var_rb;
}

// Caches the region at p_region_loc, or nullptr if there is none. Its maps are read on first use.
void MapSampler::_cache_region(const Vector2i &p_region_loc) {
	_region_loc = p_region_loc;
	_region = _data->get_region_ptr(p_region_loc);
	if (_region && _region->is_deleted()) {
		_region = nullptr;
	}
	_maps_read = 0;
	_height_map = nullptr;
	_control_map = nullptr;
	_color_map = nullptr;
}

///////////////////////////
// Public Functions
///////////////////////////

MapSampler::MapSampler(const Terrain3DData *p_data) :
		_data(p_data) {}

// Expects descaled, snapped/floored global position - vertex grid
// Returns the pixel as Image::get_pixel() would, or COLOR_NAN if no region or map
Color MapSampler::get_pixel(const MapType p_map_type, const Vector2i &p_vgrid) {
	const int index = _get_index(p_vgrid);
	if (index < 0) {
		return COLOR_NAN;
	}
	switch (p_map_type) {
		case TYPE_HEIGHT:
			return _get_height_map() ? Color(_get_height_map()[index], 0.f, 0.f, 1.f) : COLOR_NAN;
		case TYPE_CONTROL:
			return _get_control_map() ? Color(_get_control_map()[index], 0.f, 0.f, 1.f) : COLOR_NAN;
		case TYPE_COLOR:
			return get_color(p_vgrid);
		default:
			return COLOR_NAN;
	}
}

// Expects descaled, snapped/floored global position - vertex grid
// Returns the color map pixel including roughness in alpha, or COLOR_NAN if no region
Color MapSampler::get_color(const Vector2i &p_vgrid) {
	const int index = _get_index(p_vgrid);
	if (index < 0 || !_get_color_map()) {
		return COLOR_NAN;
	}
	const uint8_t *rgba = _get_color_map() + index * 4;
	return Color(rgba[0] / 255.f, rgba[1] / 255.f, rgba[2] / 255.f, rgba[3] / 255.f);
}

// Expects descaled, snapped/floored global position - vertex grid
// Returns height modified by world background region blend, ground level. NAN if a hole or no region.
real_t MapSampler::get_modified_height(const Vector2i &p_vgrid) {
	const int index = _get_index(p_vgrid);
	if (index < 0 || !_get_height_map()) {
		return NAN;
	}
	if (_get_control_map() && is_hole(_get_control_map()[index])) {
		return NAN;
	}
	real_t height = _get_height_map()[index];
	if (!_blend_read) {
		_read_blend();
	}
	if (_blend) {
		const real_t region_texel_size = 1.f / real_t(_data->_region_size);
		const Vector2 uv2 = Vector2(p_vgrid) * region_texel_size;
		height = Math::lerp(height, _ground_level, smoothstep(0.f, 1.f, _data->_get_region_blend(uv2, _region_blend)));
	}
	return height;
}

// Writes modified heights for every vertex in p_vgrid_rect to p_heights, which must hold
// width * height values. See Terrain3DData::get_modified_heights().
void MapSampler::get_modified_heights(const Rect2i &p_vgrid_rect, real_t *p_heights) {
	const int region_size = _data->_region_size;
	const int width = p_vgrid_rect.size.x;
	const Vector2i begin = p_vgrid_rect.position;
	const Vector2i loc_begin = V2I_DIVIDE_FLOOR(begin, region_size);
	const Vector2i last = p_vgrid_rect.get_end() - Vector2i(1, 1);
	const Vector2i loc_end = V2I_DIVIDE_FLOOR(last, region_size);
	// Fill one region at a time, so every lookup uses the cached region
	for (int loc_z = loc_begin.y; loc_z <= loc_end.y; loc_z++) {
		for (int loc_x = loc_begin.x; loc_x <= loc_end.x; loc_x++) {
			const Rect2i area = Rect2i(Vector2i(loc_x, loc_z) * region_size, V2I(region_size)).intersection(p_vgrid_rect);
			for (int z = area.position.y; z < area.get_end().y; z++) {
				real_t *row = p_heights + (z - begin.y) * width - begin.x;
				for (int x = area.position.x; x < area.get_end().x; x++) {
					row[x] = get_modified_height(Vector2i(x, z));
				}
			}
		}
	}
}

real_t MapSampler::get_surface_height(const Vector3 &p_global_position) {
	Vector3 pos = p_global_position;
	const real_t &step = _data->_vertex_spacing;
	pos.y = 0.f;
	// Compare position to nearest vertex, and if close don't interpolate
	Vector3 pos_round = pos.snapped(Vector3(step, 0.f, step));
	if ((pos - pos_round).length_squared() < 0.0001f) {
		return get_modified_height(_data->world_to_vgrid(pos_round));
	} else {
		// Otherwise, bilinearly interpolate 4 surrounding vertices
		// Floor without the tolerance in world_to_vgrid(), so the position is always between them
		const Vector2 pos_descaled = v3v2(pos / step);
		Vector2i v00 = Vector2i(Math::floor(pos_descaled.x), Math::floor(pos_descaled.y));
		real_t ht00 = get_modified_height(v00);
		Vector2i v01 = v00 + Vector2i(0, 1);
		real_t ht01 = get_modified_height(v01);
		Vector2i v10 = v00 + Vector2i(1, 0);
		real_t ht10 = get_modified_height(v10);
		Vector2i v11 = v00 + Vector2i(1, 1);
		real_t ht11 = get_modified_height(v11);
		return bilerp(ht00, ht01, ht10, ht11, Vector2(v00), Vector2(v11), pos_descaled);
	}
}

// Finds the first point where a ray meets the surface returned by get_surface_height(), passing through
// holes and areas without regions. If it enters a region or leaves a hole below the surface, that is the
// point returned. Returns false if there is none within p_max_distance. p_direction must be normalized.
bool MapSampler::intersect_ray(const Vector3 &p_src_pos, const Vector3 &p_direction, const real_t p_max_distance, Vector3 &r_point) {
	// Position and direction on the vertex grid, so vertices are 1 unit apart. Distances along the ray are
	// in meters. Doubles keep the result precise over long distances.
	const double spacing = _data->_vertex_spacing;
	const Vector2i origin = _data->world_to_vgrid(V3_ZERO);
	const double x = p_src_pos.x / spacing + origin.x;
	const double z = p_src_pos.z / spacing + origin.y;
	const double dir_x = p_direction.x / spacing;
	const double dir_z = p_direction.z / spacing;
	const double dir_y = p_direction.y;
	const double max_distance = p_max_distance;
	const double max_grid = 1e9; // Beyond this, grid locations don't fit in an integer
	if (!(std::abs(x) + std::abs(dir_x) * max_distance < max_grid && std::abs(z) + std::abs(dir_z) * max_distance < max_grid)) {
		return false;
	}
	if (!_blend_read) {
		_read_blend();
	}

	// Step through regions, so areas without them are skipped at once
	double region_start = 0.;
	for (GridWalk region(x, z, dir_x, dir_z, _data->_region_size, 0.); region_start < max_distance; region.advance()) {
		const double region_end = MIN(region.get_end(), max_distance);
		const Terrain3DRegion *region_ptr = _data->get_region_ptr(region.loc);
		if (!region_ptr || region_ptr->is_deleted()) {
			region_start = MAX(region_start, region_end);
			continue;
		}
		// Step through the squares between 4 vertices
		double start = region_start;
		for (GridWalk cell(x, z, dir_x, dir_z, 1., region_start); start < region_end; cell.advance()) {
			const double end = MIN(cell.get_end(), region_end);
			const double cell_start = start;
			start = MAX(start, end);
			const double y = p_src_pos.y + dir_y * cell_start;
			const double length = start - cell_start;

			// Skip if the ray passes above all vertices. Region blend moves heights towards ground level,
			// so this covers modified heights without calculating them. False if a height is NAN.
			const Vector2i v00 = cell.loc;
			const Vector2i v10 = v00 + Vector2i(1, 0);
			const Vector2i v01 = v00 + Vector2i(0, 1);
			const Vector2i v11 = v00 + Vector2i(1, 1);
			const double lowest = MIN(y, y + dir_y * length);
			if ((!_blend || lowest > _ground_level) && lowest > get_height(v00) && lowest > get_height(v10) && lowest > get_height(v01) && lowest > get_height(v11)) {
				continue;
			}
			const double h00 = get_modified_height(v00);
			const double h10 = get_modified_height(v10);
			const double h01 = get_modified_height(v01);
			const double h11 = get_modified_height(v11);
			if (std::isnan(h00 + h10 + h01 + h11)) {
				continue; // Hole, or no region
			}

			// Heights are interpolated bilinearly, so the height of the ray above the surface is quadratic
			const double u = x + dir_x * cell_start - v00.x;
			const double v = z + dir_z * cell_start - v00.y;
			const double hu = h10 - h00;
			const double hv = h01 - h00;
			const double huv = h11 - h10 - h01 + h00;
			const double a = -huv * dir_x * dir_z;
			const double b = dir_y - hu * dir_x - hv * dir_z - huv * (u * dir_z + v * dir_x);
			const double c = y - (h00 + hu * u + hv * v + huv * u * v);
			const double crossing = first_crossing(a, b, c, length);
			if (crossing >= 0.) {
				r_point = p_src_pos + p_direction * real_t(cell_start + crossing);
				return true;
			}
		}
		region_start = MAX(region_start, region_end);
	}
	return false;
}

Vector3 MapSampler::get_normal(const Vector3 &p_global_position) {
	uint32_t control;
	if (!get_control(_data->world_to_vgrid(p_global_position), control) || is_hole(control)) {
		return V3_NAN;
	}
	const real_t step = _data->_vertex_spacing;
	real_t h = get_surface_height(p_global_position);
	if (!std::isfinite(h)) {
		return V3_NAN;
	}
	real_t hx = get_surface_height(p_global_position + Vector3(step, 0.f, 0.f));
	if (!std::isfinite(hx)) {
		return V3_NAN;
	}
	real_t hz = get_surface_height(p_global_position + Vector3(0.f, 0.f, step));
	if (!std::isfinite(hz)) {
		return V3_NAN;
	}
	Vector3 normal(h - hx, step, h - hz);
	normal.normalize();
	return normal;
}

real_t MapSampler::get_mesh_vertex_height(const int32_t p_lod, const Terrain3DData::HeightFilter p_filter, const Vector2i &p_vgrid) {
	const int32_t lod_step = 1 << CLAMP(p_lod, 0, 8);
	real_t height = 0.f;
	switch (p_filter) {
		case Terrain3DData::HEIGHT_FILTER_NEAREST: {
			height = get_modified_height(p_vgrid);
		} break;

		case Terrain3DData::HEIGHT_FILTER_MINIMUM: {
			height = get_modified_height(p_vgrid);
			if (std::isnan(height)) {
				break;
			}
			const int half = lod_step / 2;
			for (int32_t dx = -half; dx < half; ++dx) {
				for (int32_t dz = -half; dz < half; ++dz) {
					real_t h = get_modified_height(p_vgrid + Vector2i(dx, dz));
					if (std::isnan(h)) {
						height = NAN;
						return height;
					}
					if (h < height) {
						height = h;
					}
				}
			}
		} break;
	}
	return height;
}
