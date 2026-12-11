#ifndef TERRAIN3D_INSTANCE_COLLISION_CLASS_H
#define TERRAIN3D_INSTANCE_COLLISION_CLASS_H

#include <cstdint>

#include <godot_cpp/classes/array_mesh.hpp>
#include <godot_cpp/classes/object.hpp>
#include <godot_cpp/templates/hash_map.hpp>
#include <godot_cpp/templates/local_vector.hpp>

#include "constants.h"

class Terrain3D;
class Terrain3DMeshAsset;

class Terrain3DInstanceCollision : public Object {
	GDCLASS(Terrain3DInstanceCollision, Object);
	CLASS_NAME();

public:
	enum InstanceCollisionMode {
		INSTANCE_COLLISION_DISABLED,
		INSTANCE_COLLISION_DYNAMIC_GAME,
		INSTANCE_COLLISION_DYNAMIC_EDITOR,
	};

private:
	Terrain3D *_terrain = nullptr;
	InstanceCollisionMode _mode = InstanceCollisionMode::INSTANCE_COLLISION_DYNAMIC_GAME;
	real_t _radius = 64.f;
	real_t _priority = 1.f;
	bool _dirty = false;
	Vector2i _last_snapped_pos = V2I_MAX;

	using InstanceCellList = LocalVector<Vector2i>;
	using InstanceTransforms = LocalVector<Transform3D>;
	using MeshInstanceBuildData = HashMap<int, InstanceTransforms>;

	HashMap<int, RID> _instance_body_rids;
	HashMap<int, LocalVector<RID>> _mesh_master_shape_rids;
	HashMap<Vector2i, bool> _active_instance_cells;
	HashMap<uint64_t, RID> _debug_mesh_slot_pairs;

	Vector2i _snap_to_cell_grid(const Vector3 &p_world_pos, const real_t p_vertex_spacing, const int p_cell_size) const;
	InstanceCellList _get_instance_cells_to_build(const Vector2i &p_snapped_pos, const real_t p_radius_descaled, const int p_region_size, const int p_cell_size) const;
	MeshInstanceBuildData _get_instance_build_data(const InstanceCellList &p_instance_cells_to_build, const int p_region_size, const int p_cell_size, const real_t p_vertex_spacing) const;
	void _clear_body_shapes(const RID &p_body_rid);
	void _ensure_body_for_mesh(const int p_mesh_id, const Ref<Terrain3DMeshAsset> &p_ma);
	void _destroy_master_shapes_for_mesh(const int p_mesh_id);
	void _ensure_master_shapes_for_mesh(const int p_mesh_id, const Ref<Terrain3DMeshAsset> &p_ma);
	RID _create_shape_by_type(const int p_shape_type) const;

	uint64_t _make_slot_key(const RID &p_body_rid, const int p_shape_index) const;
	void _destroy_debug_mesh_instances();
	void _create_or_update_debug_mesh_instance(const uint64_t p_slot_key, const Transform3D &p_xform, const Ref<ArrayMesh> &p_debug_mesh);

protected:
	static void _bind_methods();

public:
	void initialize(Terrain3D *p_terrain) { _terrain = p_terrain; }

	void update();
	void destroy();

	void set_mode(const InstanceCollisionMode p_mode) { _mode = p_mode; }
	InstanceCollisionMode get_mode() const { return _mode; }
	bool is_enabled() const { return _mode > INSTANCE_COLLISION_DISABLED; }
	bool is_editor_mode() const { return _mode == INSTANCE_COLLISION_DYNAMIC_EDITOR; }
	bool is_dynamic_mode() const { return _mode == INSTANCE_COLLISION_DYNAMIC_GAME || _mode == INSTANCE_COLLISION_DYNAMIC_EDITOR; }

	void set_radius(const real_t p_radius) { _radius = CLAMP(p_radius, 16.f, 256.f); }
	real_t get_radius() const { return _radius; }

	void set_priority(const real_t p_priority) { _priority = p_priority; }

	void set_dirty(const bool p_dirty = true) { _dirty = p_dirty; }
};

using InstanceCollisionMode = Terrain3DInstanceCollision::InstanceCollisionMode;
VARIANT_ENUM_CAST(Terrain3DInstanceCollision::InstanceCollisionMode);

#endif // TERRAIN3D_INSTANCE_COLLISION_CLASS_H
