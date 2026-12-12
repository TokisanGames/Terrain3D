// Copyright © 2023-2026 Cory Petkovsek, Roope Palmroos, and Contributors.

#ifndef TERRAIN3D_DATA_CLASS_H
#define TERRAIN3D_DATA_CLASS_H

#include "constants.h"
#include "generated_texture.h"
#include "terrain_3d_region.h"

class Terrain3D;
class Terrain3DEditor;
class MapSampler;

class Terrain3DData : public Object {
	GDCLASS(Terrain3DData, Object);
	CLASS_NAME();
	friend Terrain3D;
	friend Terrain3DEditor; // Only so undo can restore a region with _set_region()
	friend MapSampler;

public: // Constants
	static inline const real_t CURRENT_DATA_VERSION = 1.10f; // Current Data format version
	static inline const int REGION_MAP_SIZE = 32;
	static inline const Vector2i REGION_MAP_VSIZE = V2I(REGION_MAP_SIZE);

	enum HeightFilter {
		HEIGHT_FILTER_NEAREST,
		HEIGHT_FILTER_MINIMUM
	};

	enum ExportMode {
		EXPORT_SLICES,
		EXPORT_REGIONS
	};

private:
	Terrain3D *_terrain = nullptr;

	// Data Settings & flags
	int _region_size = 0; // Set by Terrain3D::set_region_size
	Vector2i _region_sizev = V2I(_region_size);
	real_t _vertex_spacing = 1.f; // Set by Terrain3D::set_vertex_spacing

	AABB _edited_area;
	Vector2 _master_height_range = V2_ZERO;

	/////////
	// Terrain3DRegions house the maps, instances, and other data for each region.
	// Regions are dual indexed:
	// 1) By `region_location:Vector2i` as the primary key. This is the only stable index
	// so should be the main index for users.
	// 2) By `region_id:int`. This index changes on every add/remove, depends on load order,
	// and is not stable. It should not be relied on by users and is primarily for internal use.

	// Private functions should be indexed by region_id or region_location
	// Public functions by region_location or global_position

	// `_regions` stores all loaded Terrain3DRegions, indexed by region_location. If marked for
	// deletion they are removed from here upon saving, however they may stay in memory if tracked
	// by the Undo system.
	Dictionary _regions; // Dict[region_location:Vector2i] -> Terrain3DRegion

	// Lookup table for the region raw pointers in `_regions`, indexed by region map index.
	// Used by get_region_ptr() for fast lookups without Dictionary or Variant overhead.
	// The Refs in `_regions` keep these pointers alive. Only modify `_regions` with _set_region(),
	// _erase_region(), and _clear(), which keep this table in sync.
	Terrain3DRegion *_region_ptrs[REGION_MAP_SIZE * REGION_MAP_SIZE] = {};

	// All _active_ region maps are maintained in these secondary indices.
	// Regions are considered active if and only if they exist in `_region_locations`. The other
	// arrays are built off of this index; its order defines region_id.
	// The image arrays are converted to TextureArrays for the shader.

	TypedArray<Vector2i> _region_locations;
	TypedArray<Image> _height_maps;
	TypedArray<Image> _control_maps;
	TypedArray<Image> _color_maps;

	// Editing occurs on the Image arrays above, which are converted to Texture arrays
	// below for the shader.

	// 32x32 grid with region_id:int at its location, no region = 0, region_ids >= 1
	PackedInt32Array _region_map;
	bool _region_map_dirty = true;

	// These contain the TextureArray RIDs from the RenderingServer
	GeneratedTexture _generated_height_maps;
	GeneratedTexture _generated_control_maps;
	GeneratedTexture _generated_color_maps;

	// Functions
	void _clear();
	void _set_region(const Vector2i &p_region_loc, const Ref<Terrain3DRegion> &p_region);
	void _erase_region(const Vector2i &p_region_loc);
	real_t _get_region_blend(const Vector2 &p_uv2, const real_t p_region_blend) const;
	void _copy_paste_dfr(const Terrain3DRegion *p_src_region, const Rect2i &p_src_rect, const Rect2i &p_dst_rect, const Terrain3DRegion *p_dst_region);
	Error _save_export_image(const MapType p_map_type, const Ref<Image> &p_img, const String &p_path, const String &p_ext) const;

public:
	Terrain3DData() {}
	void initialize(Terrain3D *p_terrain);
	~Terrain3DData() { _clear(); }

	// Regions

	int get_region_count() const { return _region_locations.size(); }
	void set_region_locations(const TypedArray<Vector2i> &p_locations);
	TypedArray<Vector2i> get_region_locations() const { return _region_locations; }
	TypedArray<Terrain3DRegion> get_regions_active(const bool p_copy = false, const bool p_deep = false) const;
	Dictionary get_regions_all() const { return _regions.duplicate(); }
	PackedInt32Array get_region_map() const { return _region_map; }
	static int get_region_map_index(const Vector2i &p_region_loc);
	bool validate_region_ptrs() const;

	void do_for_regions(const Rect2i &p_area, const Callable &p_callback);
	void change_region_size(int region_size);

	Vector2i world_to_vgrid(const Vector3 &p_global_position) const;
	Vector2i vgrid_to_pixelv(const Vector2i &p_vgrid) const;
	Vector2i world_to_pixelv(const Vector3 &p_global_position) const;
	Vector2i get_region_location(const Vector3 &p_global_position) const;
	int get_region_id(const Vector2i &p_region_loc) const;
	int get_region_idp(const Vector3 &p_global_position) const;

	bool has_region(const Vector2i &p_region_loc) const { return get_region_id(p_region_loc) != -1; }
	bool has_regionp(const Vector3 &p_global_position) const { return get_region_idp(p_global_position) != -1; }
	Ref<Terrain3DRegion> get_region(const Vector2i &p_region_loc) const;
	Terrain3DRegion *get_region_ptr(const Vector2i &p_region_loc) const;
	template <typename T> // Catch invalid types. See note below in implementation.
	Terrain3DRegion *get_region_ptr(const T &p_region_loc) const = delete;
	Ref<Terrain3DRegion> get_regionp(const Vector3 &p_global_position) const;

	void set_region_modified(const Vector2i &p_region_loc, const bool p_modified = true);
	bool is_region_modified(const Vector2i &p_region_loc) const;
	void set_region_deleted(const Vector2i &p_region_loc, const bool p_deleted = true);
	bool is_region_deleted(const Vector2i &p_region_loc) const;

	Ref<Terrain3DRegion> add_region_blankp(const Vector3 &p_global_position, const bool p_update = true);
	Ref<Terrain3DRegion> add_region_blank(const Vector2i &p_region_loc, const bool p_update = true);
	Error add_region(const Ref<Terrain3DRegion> &p_region, const bool p_update = true);
	void remove_regionp(const Vector3 &p_global_position, const bool p_update = true);
	void remove_regionl(const Vector2i &p_region_loc, const bool p_update = true);
	void remove_region(const Ref<Terrain3DRegion> &p_region, const bool p_update = true);

	// File I/O
	void save_directory(const String &p_dir);
	void save_region(const Vector2i &p_region_loc, const String &p_dir, const bool p_16_bit = false, const CompressMode p_color_compress_mode = COMPRESS_NONE);
	void load_directory(const String &p_dir);
	void load_region(const Vector2i &p_region_loc, const String &p_dir, const bool p_update = true);

	// Maps
	TypedArray<Image> get_height_maps() const { return _height_maps; }
	TypedArray<Image> get_control_maps() const { return _control_maps; }
	TypedArray<Image> get_color_maps() const { return _color_maps; }
	TypedArray<Image> get_maps(const MapType p_map_type) const;
	void update_maps(const MapType p_map_type = TYPE_MAX, const bool p_all_regions = true, const bool p_generate_mipmaps = false);
	RID get_height_maps_rid() const { return _generated_height_maps.get_rid(); }
	RID get_control_maps_rid() const { return _generated_control_maps.get_rid(); }
	RID get_color_maps_rid() const { return _generated_color_maps.get_rid(); }

	void set_pixel(const MapType p_map_type, const Vector3 &p_global_position, const Color &p_pixel);
	Color get_pixel(const MapType p_map_type, const Vector3 &p_global_position) const;
	inline Color get_pixel_descaled(const MapType p_map_type, const Vector2i &p_vgrid) const;

	// Height Map
	void set_height(const Vector3 &p_global_position, const real_t p_height);
	real_t get_height(const Vector3 &p_global_position) const;
	inline real_t get_surface_height(const Vector3 &p_global_position) const;
	inline real_t get_modified_height(const Vector2i &p_vgrid) const;
	inline PackedRealArray get_modified_heights(const Rect2i &p_vgrid_rect) const;
	real_t get_region_blend(const Vector2 &p_uv2) const;
	inline Vector3 get_normal(const Vector3 &p_global_position) const;
	bool is_in_slope(const Vector3 &p_global_position, const Vector2 &p_slope_range, const Vector3 &p_normal = V3_ZERO) const;

	// Control Map
	void set_control(const Vector3 &p_global_position, const uint32_t p_control);
	uint32_t get_control(const Vector3 &p_global_position) const;
	void set_control_base_id(const Vector3 &p_global_position, const uint8_t p_base);
	uint32_t get_control_base_id(const Vector3 &p_global_position) const;
	void set_control_overlay_id(const Vector3 &p_global_position, const uint8_t p_overlay);
	uint32_t get_control_overlay_id(const Vector3 &p_global_position) const;
	void set_control_blend(const Vector3 &p_global_position, const real_t p_blend);
	real_t get_control_blend(const Vector3 &p_global_position) const;
	Vector3 get_texture_id(const Vector3 &p_global_position) const;
	void set_control_angle(const Vector3 &p_global_position, const real_t p_angle);
	real_t get_control_angle(const Vector3 &p_global_position) const;
	void set_control_scale(const Vector3 &p_global_position, const real_t p_scale);
	real_t get_control_scale(const Vector3 &p_global_position) const;
	void set_control_hole(const Vector3 &p_global_position, const bool p_hole);
	bool get_control_hole(const Vector3 &p_global_position) const;
	void set_control_navigation(const Vector3 &p_global_position, const bool p_navigation);
	bool get_control_navigation(const Vector3 &p_global_position) const;
	void set_control_auto(const Vector3 &p_global_position, const bool p_auto);
	bool get_control_auto(const Vector3 &p_global_position) const;

	// Color Map
	void set_color(const Vector3 &p_global_position, const Color &p_color);
	Color get_color(const Vector3 &p_global_position) const;
	void set_roughness(const Vector3 &p_global_position, const real_t p_roughness);
	real_t get_roughness(const Vector3 &p_global_position) const;

	Vector3 get_mesh_vertex(const int32_t p_lod, const HeightFilter p_filter, const Vector3 &p_global_position) const;
	real_t get_mesh_vertex_height(const int32_t p_lod, const HeightFilter p_filter, const Vector2i &p_vgrid) const;

	void add_edited_area(const AABB &p_area);
	void clear_edited_area() { _edited_area = AABB(); }
	AABB get_edited_area() const { return _edited_area; }

	Vector2 get_height_range() const { return _master_height_range; }
	void update_master_height(const real_t p_height);
	void update_master_heights(const Vector2 &p_low_high);
	void calc_height_range(const bool p_recursive = false);

	void import_images(const TypedArray<Image> &p_images, const Vector3 &p_global_position = V3_ZERO,
			const real_t p_offset = 0.f, const real_t p_scale = 1.f);
	Error export_image(const String &p_file_name, const MapType p_map_type = TYPE_HEIGHT, const ExportMode p_mode = EXPORT_SLICES) const;
	Ref<Image> layered_to_image(const MapType p_map_type, const Rect2i &p_bounds = Rect2i()) const;

	// Utility
	void dump(const bool verbose = false) const;

protected:
	static void _bind_methods();
};

VARIANT_ENUM_CAST(Terrain3DData::HeightFilter);
VARIANT_ENUM_CAST(Terrain3DData::ExportMode);

// Inline Region Functions

// Verifies the location is within the bounds of the _region_map array and
// the world, returning the _region_map index, which contains the region_id.
// Valid region locations are -16, -16 to 15, 15, or when offset: 0, 0 to 31, 31
// If any bits other than 0x1F are set, it's out of bounds and returns -1
inline int Terrain3DData::get_region_map_index(const Vector2i &p_region_loc) {
	// Offset world to positive values only
	Vector2i loc = p_region_loc + (REGION_MAP_VSIZE / 2);
	// Catch values > 31
	if ((uint32_t(loc.x | loc.y) & uint32_t(~0x1F)) > 0) {
		return -1;
	}
	return loc.y * REGION_MAP_SIZE + loc.x;
}

// Returns a region location given a global position. No bounds checking nor data access.
inline Vector2i Terrain3DData::get_region_location(const Vector3 &p_global_position) const {
	return V2I_DIVIDE_FLOOR(world_to_vgrid(p_global_position), _region_size);
}

// Returns id of any active region. -1 if out of bounds or no region, or region id
inline int Terrain3DData::get_region_id(const Vector2i &p_region_loc) const {
	int map_index = get_region_map_index(p_region_loc);
	if (map_index >= 0) {
		int region_id = _region_map[map_index] - 1; // 0 = no region
		if (region_id >= 0 && region_id < _region_locations.size()) {
			return region_id;
		}
	}
	return -1;
}

inline int Terrain3DData::get_region_idp(const Vector3 &p_global_position) const {
	return get_region_id(get_region_location(p_global_position));
}

// This function is slower than the version below, but safer when interacting with Godot, which requires
// References. This includes backing up regions in the UndoRedoManager.
// Ref<> has a pointer constructor, so a reference can be created with Ref<>(ptr). Godot detects the
// pointer is already tracked and increments the reference counter.
// Passing the pointer to a function with a Ref<> parameter works, and there's an implicit conversion to Ref.
// However, let's require explicit conversions for clarity, so wrap a Ref around it:
// eg. backup_region(Ref<Terrain3D>(raw_ptr));
// Should be used for most functions in Editor and Instancer.
inline Ref<Terrain3DRegion> Terrain3DData::get_region(const Vector2i &p_region_loc) const {
	return Ref<Terrain3DRegion>(get_region_ptr(p_region_loc));
}

// Using the raw pointer is faster than creating a Ref<>. It can also safely be converted to a Ref as needed
// with Ref<>(ptr). Use this function when retreiving regions frequently, eg looping over get_pixel().
// Should be used for most data processing in Data, but not region handling.
// Re overloaded template
// get_region_ptr(region_locs[i]) worked with an implicit conversion of Variant::Vector2i to Vector2i.
// However it also worked for Variant::Object, which silently sent invalid data.
// The overloaded template was added to catch this. Pulling out of a dictionary/array gives a Variant,
// so now explicit conversion is required, eg. get_region_ptr(Vector2i(locs[i])).
inline Terrain3DRegion *Terrain3DData::get_region_ptr(const Vector2i &p_region_loc) const {
	const int map_index = get_region_map_index(p_region_loc);
	return (map_index >= 0) ? _region_ptrs[map_index] : nullptr;
}

inline Ref<Terrain3DRegion> Terrain3DData::get_regionp(const Vector3 &p_global_position) const {
	return get_region(get_region_location(p_global_position));
}

// Inline Map Functions

// Descale and floor global position to vertex grid
inline Vector2i Terrain3DData::world_to_vgrid(const Vector3 &p_global_position) const {
	return Vector2i(Math::floor(p_global_position.x / _vertex_spacing),
			Math::floor(p_global_position.z / _vertex_spacing));
}

inline Vector2i Terrain3DData::vgrid_to_pixelv(const Vector2i &p_vgrid) const {
	// Local pixel in the region is always [0, _region_size)
	return Vector2i(Math::posmod(p_vgrid.x, _region_size), Math::posmod(p_vgrid.y, _region_size));
}

inline Vector2i Terrain3DData::world_to_pixelv(const Vector3 &p_global_position) const {
	return vgrid_to_pixelv(world_to_vgrid(p_global_position));
}

inline Color Terrain3DData::get_pixel(const MapType p_map_type, const Vector3 &p_global_position) const {
	return get_pixel_descaled(p_map_type, world_to_vgrid(p_global_position));
}

inline void Terrain3DData::set_height(const Vector3 &p_global_position, const real_t p_height) {
	set_pixel(TYPE_HEIGHT, p_global_position, Color(p_height, 0.f, 0.f, 1.f));
}

inline real_t Terrain3DData::get_height(const Vector3 &p_global_position) const {
	return get_pixel(TYPE_HEIGHT, p_global_position).r;
}

inline void Terrain3DData::set_control(const Vector3 &p_global_position, const uint32_t p_control) {
	set_pixel(TYPE_CONTROL, p_global_position, Color(as_float(p_control), 0.f, 0.f, 1.f));
}

inline uint32_t Terrain3DData::get_control(const Vector3 &p_global_position) const {
	// Always float: control map is packed as a float32 Color component
	// regardless of engine precision.
	float val = get_pixel(TYPE_CONTROL, p_global_position).r;
	return (std::isnan(val)) ? UINT32_MAX : as_uint(val);
}

inline void Terrain3DData::set_control_base_id(const Vector3 &p_global_position, const uint8_t p_base) {
	uint32_t control = get_control(p_global_position);
	uint8_t base = CLAMP(p_base, uint8_t(0), uint8_t(31));
	set_control(p_global_position, (control & ~(0x1F << 27)) | enc_base(base));
}

inline uint32_t Terrain3DData::get_control_base_id(const Vector3 &p_global_position) const {
	uint32_t control = get_control(p_global_position);
	return control == UINT32_MAX ? UINT32_MAX : get_base(control);
}

inline void Terrain3DData::set_control_overlay_id(const Vector3 &p_global_position, const uint8_t p_overlay) {
	uint32_t control = get_control(p_global_position);
	uint8_t overlay = CLAMP(p_overlay, uint8_t(0), uint8_t(31));
	set_control(p_global_position, (control & ~(0x1F << 22)) | enc_overlay(overlay));
}

inline uint32_t Terrain3DData::get_control_overlay_id(const Vector3 &p_global_position) const {
	uint32_t control = get_control(p_global_position);
	return control == UINT32_MAX ? UINT32_MAX : get_overlay(control);
}

// Expects 0.0 to 1.0 range
inline void Terrain3DData::set_control_blend(const Vector3 &p_global_position, const real_t p_blend) {
	uint32_t control = get_control(p_global_position);
	uint8_t blend = uint8_t(CLAMP(Math::round(p_blend * 255.f), 0.f, 255.f));
	set_control(p_global_position, (control & ~(0xFF << 14)) | enc_blend(blend));
}

inline real_t Terrain3DData::get_control_blend(const Vector3 &p_global_position) const {
	uint32_t control = get_control(p_global_position);
	return control == UINT32_MAX ? NAN : real_t(get_blend(control)) / 255.f;
}

// Expects angle in degrees
inline void Terrain3DData::set_control_angle(const Vector3 &p_global_position, const real_t p_angle) {
	uint32_t control = get_control(p_global_position);
	uint8_t uvrotation = uint8_t(CLAMP(Math::round(p_angle / 22.5f), 0.f, 15.f));
	set_control(p_global_position, (control & ~(0xF << 10)) | enc_uv_rotation(uvrotation));
}

// Returns angle in degrees
inline real_t Terrain3DData::get_control_angle(const Vector3 &p_global_position) const {
	uint32_t control = get_control(p_global_position);
	real_t angle = real_t(get_uv_rotation(control)) * 22.5f;
	return control == UINT32_MAX ? NAN : angle;
}

// Expects scale as a percentage modifier
inline void Terrain3DData::set_control_scale(const Vector3 &p_global_position, const real_t p_scale) {
	uint32_t control = get_control(p_global_position);
	const uint32_t scale_align[8] = { 5, 6, 7, 0, 1, 2, 3, 4 };
	uint8_t uvscale = scale_align[uint8_t(CLAMP(Math::round((p_scale + 60.f) / 20.f), 0.f, 7.f))];
	set_control(p_global_position, (control & ~(0x7 << 7)) | enc_uv_scale(uvscale));
}

inline real_t Terrain3DData::get_control_scale(const Vector3 &p_global_position) const {
	uint32_t control = get_control(p_global_position);
	const real_t scale_values[8] = { 0.0f, 20.0f, 40.0f, 60.0f, 80.0f, -60.0f, -40.0f, -20.0f };
	real_t scale = scale_values[get_uv_scale(control)]; //select from array UI return values
	return control == UINT32_MAX ? NAN : scale;
}

inline void Terrain3DData::set_control_hole(const Vector3 &p_global_position, const bool p_hole) {
	uint32_t control = get_control(p_global_position);
	set_control(p_global_position, (control & ~(0x1 << 2)) | enc_hole(p_hole));
}

inline bool Terrain3DData::get_control_hole(const Vector3 &p_global_position) const {
	uint32_t control = get_control(p_global_position);
	return control == UINT32_MAX ? false : is_hole(control);
}

inline void Terrain3DData::set_control_navigation(const Vector3 &p_global_position, const bool p_navigation) {
	uint32_t control = get_control(p_global_position);
	set_control(p_global_position, (control & ~(0x1 << 1)) | enc_nav(p_navigation));
}

inline bool Terrain3DData::get_control_navigation(const Vector3 &p_global_position) const {
	uint32_t control = get_control(p_global_position);
	return control == UINT32_MAX ? false : is_nav(control);
}

inline void Terrain3DData::set_control_auto(const Vector3 &p_global_position, const bool p_auto) {
	uint32_t control = get_control(p_global_position);
	set_control(p_global_position, (control & ~(0x1)) | enc_auto(p_auto));
}

inline bool Terrain3DData::get_control_auto(const Vector3 &p_global_position) const {
	uint32_t control = get_control(p_global_position);
	return control == UINT32_MAX ? false : is_auto(control);
}

inline void Terrain3DData::set_color(const Vector3 &p_global_position, const Color &p_color) {
	Color clr = p_color;
	clr.a = get_roughness(p_global_position);
	set_pixel(TYPE_COLOR, p_global_position, clr);
}

inline Color Terrain3DData::get_color(const Vector3 &p_global_position) const {
	Color clr = get_pixel(TYPE_COLOR, p_global_position);
	clr.a = 1.0f;
	return clr;
}

inline void Terrain3DData::set_roughness(const Vector3 &p_global_position, const real_t p_roughness) {
	Color clr = get_pixel(TYPE_COLOR, p_global_position);
	clr.a = p_roughness;
	set_pixel(TYPE_COLOR, p_global_position, clr);
}

inline real_t Terrain3DData::get_roughness(const Vector3 &p_global_position) const {
	return get_pixel(TYPE_COLOR, p_global_position).a;
}

inline void Terrain3DData::update_master_height(const real_t p_height) {
	if (p_height < _master_height_range.x) {
		_master_height_range.x = p_height;
	} else if (p_height > _master_height_range.y) {
		_master_height_range.y = p_height;
	}
}

inline void Terrain3DData::update_master_heights(const Vector2 &p_low_high) {
	if (p_low_high.x < _master_height_range.x) {
		_master_height_range.x = p_low_high.x;
	}
	if (p_low_high.y > _master_height_range.y) {
		_master_height_range.y = p_low_high.y;
	}
}

// Inline functions that use MapSampler, which must be complete. Each makes a MapSampler for one call.
#include "map_sampler.h"

// Expects descaled, snapped/floored global position - vertex grid
inline Color Terrain3DData::get_pixel_descaled(const MapType p_map_type, const Vector2i &p_vgrid) const {
	ERR_FAIL_INDEX_V_MSG(p_map_type, TYPE_MAX, COLOR_NAN, "Specified map type out of range");
	return MapSampler(this).get_pixel(p_map_type, p_vgrid);
}

// Returns the interpolated height, modified by the world background, at the global position
inline real_t Terrain3DData::get_surface_height(const Vector3 &p_global_position) const {
	return MapSampler(this).get_surface_height(p_global_position);
}

// Expects descaled, snapped/floored global position - vertex grid
// Returns height modified by world background region blend, ground level
inline real_t Terrain3DData::get_modified_height(const Vector2i &p_vgrid) const {
	return MapSampler(this).get_modified_height(p_vgrid);
}

// Expects a rect on the descaled vertex grid
// Returns modified heights for every vertex in the rect, in rows: index = z * width + x, relative to
// the rect position. Holes and vertices outside of regions are NAN. Faster than calling
// get_modified_height() for each vertex, eg. for building collision shapes.
inline PackedRealArray Terrain3DData::get_modified_heights(const Rect2i &p_vgrid_rect) const {
	PackedRealArray heights;
	if (p_vgrid_rect.size.x <= 0 || p_vgrid_rect.size.y <= 0) {
		return heights;
	}
	heights.resize(p_vgrid_rect.size.x * p_vgrid_rect.size.y);
	MapSampler(this).get_modified_heights(p_vgrid_rect, heights.ptrw());
	return heights;
}

inline Vector3 Terrain3DData::get_normal(const Vector3 &p_global_position) const {
	return MapSampler(this).get_normal(p_global_position);
}

#endif // TERRAIN3D_DATA_CLASS_H
