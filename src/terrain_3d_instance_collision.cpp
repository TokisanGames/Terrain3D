#include "terrain_3d_instance_collision.h"

#include <godot_cpp/classes/time.hpp>
#include <godot_cpp/classes/world3d.hpp>
#include <godot_cpp/core/class_db.hpp>

#include "logger.h"
#include "terrain_3d.h"
#include "terrain_3d_assets.h"
#include "terrain_3d_data.h"
#include "terrain_3d_instancer.h"
#include "terrain_3d_mesh_asset.h"
#include "terrain_3d_region.h"
#include "terrain_3d_util.h"

void Terrain3DInstanceCollision::_bind_methods() {
	BIND_ENUM_CONSTANT(InstanceCollisionMode::INSTANCE_COLLISION_DISABLED);
	BIND_ENUM_CONSTANT(InstanceCollisionMode::INSTANCE_COLLISION_DYNAMIC_GAME);
	BIND_ENUM_CONSTANT(InstanceCollisionMode::INSTANCE_COLLISION_DYNAMIC_EDITOR);

	ClassDB::bind_method(D_METHOD("update"), &Terrain3DInstanceCollision::update);
	ClassDB::bind_method(D_METHOD("destroy"), &Terrain3DInstanceCollision::destroy);
	ClassDB::bind_method(D_METHOD("set_mode", "mode"), &Terrain3DInstanceCollision::set_mode);
	ClassDB::bind_method(D_METHOD("get_mode"), &Terrain3DInstanceCollision::get_mode);
	ClassDB::bind_method(D_METHOD("is_enabled"), &Terrain3DInstanceCollision::is_enabled);
	ClassDB::bind_method(D_METHOD("is_editor_mode"), &Terrain3DInstanceCollision::is_editor_mode);
	ClassDB::bind_method(D_METHOD("is_dynamic_mode"), &Terrain3DInstanceCollision::is_dynamic_mode);
	ClassDB::bind_method(D_METHOD("set_radius", "radius"), &Terrain3DInstanceCollision::set_radius);
	ClassDB::bind_method(D_METHOD("get_radius"), &Terrain3DInstanceCollision::get_radius);

	ADD_PROPERTY(PropertyInfo(Variant::INT, "mode", PROPERTY_HINT_ENUM, "Disabled,Dynamic / Game,Dynamic / Editor"), "set_mode", "get_mode");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "radius", PROPERTY_HINT_RANGE, "1.,256.,1."), "set_radius", "get_radius");
}

Vector2i Terrain3DInstanceCollision::_snap_to_cell_grid(const Vector3 &p_world_pos, const real_t p_vertex_spacing, const int p_cell_size) const {
	const Vector2i descaled = v3v2i(p_world_pos / p_vertex_spacing);
	return Vector2i(int_round_mult(descaled.x, p_cell_size), int_round_mult(descaled.y, p_cell_size));
}

Terrain3DInstanceCollision::InstanceCellList Terrain3DInstanceCollision::_get_instance_cells_to_build(const Vector2i &p_snapped_pos, const real_t p_radius_descaled, const int p_region_size, const int p_cell_size) const {
	InstanceCellList instance_cells_to_build;
	const int cells_per_region = p_region_size / p_cell_size;
	const real_t radius_sq = p_radius_descaled * p_radius_descaled;
	const int cell_radius = int(Math::ceil(p_radius_descaled / real_t(p_cell_size)));

	for (int x = -cell_radius; x <= cell_radius; ++x) {
		for (int y = -cell_radius; y <= cell_radius; ++y) {
			const Vector2i grid_pos = p_snapped_pos + Vector2i(x * p_cell_size, y * p_cell_size);
			const Vector2i region_loc = V2I_DIVIDE_FLOOR(grid_pos, p_region_size);

			const Terrain3DRegion *region = _terrain->get_data()->get_region_ptr(region_loc);
			if (!region || region->is_deleted()) {
				continue;
			}

			const Vector2i region_local_coord = grid_pos - region_loc * p_region_size;
			const Vector2i local_cell = V2I_DIVIDE_FLOOR(region_local_coord, p_cell_size);
			const Vector2i cell_loc = region_loc * cells_per_region + local_cell;

			const Vector2 cell_min = Vector2(cell_loc) * real_t(p_cell_size);
			const Vector2 cell_max = cell_min + Vector2(real_t(p_cell_size), real_t(p_cell_size));

			Vector2 closest;
			closest.x = CLAMP(p_snapped_pos.x, cell_min.x, cell_max.x);
			closest.y = CLAMP(p_snapped_pos.y, cell_min.y, cell_max.y);
			if ((closest - p_snapped_pos).length_squared() > radius_sq) {
				continue;
			}

			instance_cells_to_build.push_back(cell_loc);
		}
	}

	return instance_cells_to_build;
}

Terrain3DInstanceCollision::MeshInstanceBuildData Terrain3DInstanceCollision::_get_instance_build_data(const InstanceCellList &p_instance_cells_to_build, const int p_region_size, const int p_cell_size, const real_t p_vertex_spacing) const {
	MeshInstanceBuildData mesh_instance_build_data;
	const int cells_per_region = p_region_size / p_cell_size;
	const int mesh_count = _terrain->get_assets()->get_mesh_count();

	for (int mesh_id = 0; mesh_id < mesh_count; mesh_id++) {
		const Ref<Terrain3DMeshAsset> ma = _terrain->get_assets()->get_mesh_asset(mesh_id);
		if (!ma.is_valid() || !ma->is_enabled() || !ma->is_instance_collision_enabled() || ma->get_shape_count() == 0) {
			continue;
		}

		InstanceTransforms transformed_xforms;
		for (const Vector2i cell_position : p_instance_cells_to_build) {
			const Vector2i region_loc = Vector2i((Vector2(cell_position) / real_t(cells_per_region)).floor());
			const Terrain3DRegion *region = _terrain->get_data()->get_region_ptr(region_loc);
			if (!region || region->is_deleted()) {
				continue;
			}

			const Vector2i cell_loc = cell_position - (region_loc * cells_per_region);
			const Dictionary mesh_inst_dict = region->get_instances();
			if (!mesh_inst_dict.has(mesh_id)) {
				continue;
			}

			const Dictionary cell_inst_dict = mesh_inst_dict[mesh_id];
			if (!cell_inst_dict.has(cell_loc)) {
				continue;
			}

			const Array triple = cell_inst_dict[cell_loc];
			if (triple.is_empty()) {
				continue;
			}

			const TypedArray<Transform3D> xforms = triple[0];
			if (xforms.is_empty()) {
				continue;
			}

			const Vector3 region_global_offset = v2iv3(region_loc) * real_t(p_region_size) * p_vertex_spacing;
			for (int xi = 0; xi < xforms.size(); xi++) {
				Transform3D t = Transform3D(xforms[xi]);
				t.origin += region_global_offset;
				transformed_xforms.push_back(t);
			}
		}

		if (!transformed_xforms.is_empty()) {
			mesh_instance_build_data[mesh_id] = transformed_xforms;
		}
	}

	return mesh_instance_build_data;
}

void Terrain3DInstanceCollision::_clear_body_shapes(const RID &p_body_rid) {
	if (!p_body_rid.is_valid()) {
		return;
	}
	while (PS->body_get_shape_count(p_body_rid) > 0) {
		PS->body_remove_shape(p_body_rid, 0);
	}
}

void Terrain3DInstanceCollision::_ensure_body_for_mesh(const int p_mesh_id, const Ref<Terrain3DMeshAsset> &p_ma) {
	RID body_rid;
	if (_instance_body_rids.has(p_mesh_id)) {
		body_rid = _instance_body_rids[p_mesh_id];
	}
	if (!body_rid.is_valid()) {
		body_rid = PS->body_create();
		PS->body_set_mode(body_rid, PhysicsServer3D::BODY_MODE_STATIC);
		PS->body_set_space(body_rid, _terrain->get_world_3d()->get_space());
		PS->body_attach_object_instance_id(body_rid, _terrain->get_instance_id());
		_instance_body_rids[p_mesh_id] = body_rid;
	}

	PS->body_set_collision_mask(body_rid, p_ma->get_instance_collision_mask());
	PS->body_set_collision_layer(body_rid, p_ma->get_instance_collision_layers());
	PS->body_set_collision_priority(body_rid, _priority);

	if (!p_ma->get_instance_physics_material().is_valid()) {
		PS->body_set_param(body_rid, PhysicsServer3D::BODY_PARAM_BOUNCE, 0.f);
		PS->body_set_param(body_rid, PhysicsServer3D::BODY_PARAM_FRICTION, 1.f);
	} else {
		real_t computed_bounce = p_ma->get_instance_physics_material()->get_bounce() * (p_ma->get_instance_physics_material()->is_absorbent() ? -1.f : 1.f);
		real_t computed_friction = p_ma->get_instance_physics_material()->get_friction() * (p_ma->get_instance_physics_material()->is_rough() ? -1.f : 1.f);
		PS->body_set_param(body_rid, PhysicsServer3D::BODY_PARAM_BOUNCE, computed_bounce);
		PS->body_set_param(body_rid, PhysicsServer3D::BODY_PARAM_FRICTION, computed_friction);
	}
}

RID Terrain3DInstanceCollision::_create_shape_by_type(const int p_shape_type) const {
	switch (p_shape_type) {
		case PhysicsServer3D::ShapeType::SHAPE_SPHERE:
			return PS->sphere_shape_create();
		case PhysicsServer3D::ShapeType::SHAPE_BOX:
			return PS->box_shape_create();
		case PhysicsServer3D::ShapeType::SHAPE_CAPSULE:
			return PS->capsule_shape_create();
		case PhysicsServer3D::ShapeType::SHAPE_CYLINDER:
			return PS->cylinder_shape_create();
		case PhysicsServer3D::ShapeType::SHAPE_CONVEX_POLYGON:
			return PS->convex_polygon_shape_create();
		case PhysicsServer3D::ShapeType::SHAPE_CONCAVE_POLYGON:
			return PS->concave_polygon_shape_create();
		default:
			break;
	}
	return RID();
}

void Terrain3DInstanceCollision::_destroy_master_shapes_for_mesh(const int p_mesh_id) {
	if (!_mesh_master_shape_rids.has(p_mesh_id)) {
		return;
	}
	LocalVector<RID> &shapes = _mesh_master_shape_rids[p_mesh_id];
	for (int i = 0; i < shapes.size(); i++) {
		if (shapes[i].is_valid()) {
			PS->free_rid(shapes[i]);
		}
	}
	_mesh_master_shape_rids.erase(p_mesh_id);
}

void Terrain3DInstanceCollision::_ensure_master_shapes_for_mesh(const int p_mesh_id, const Ref<Terrain3DMeshAsset> &p_ma) {
	const int shape_count = p_ma->get_shape_count();
	if (shape_count <= 0) {
		_destroy_master_shapes_for_mesh(p_mesh_id);
		return;
	}

	bool needs_rebuild = true;
	if (_mesh_master_shape_rids.has(p_mesh_id)) {
		needs_rebuild = _mesh_master_shape_rids[p_mesh_id].size() != shape_count;
	}
	if (!needs_rebuild) {
		return;
	}

	_destroy_master_shapes_for_mesh(p_mesh_id);
	LocalVector<RID> master_shapes;
	master_shapes.reserve(shape_count);
	for (int i = 0; i < shape_count; i++) {
		const Ref<Shape3D> ma_shape = cast_to<Shape3D>(p_ma->get_shapes()[i]);
		if (!ma_shape.is_valid()) {
			continue;
		}
		const RID source_shape_rid = ma_shape->get_rid();
		const int shape_type = PS->shape_get_type(source_shape_rid);
		RID master_shape_rid = _create_shape_by_type(shape_type);
		if (!master_shape_rid.is_valid()) {
			continue;
		}
		PS->shape_set_data(master_shape_rid, PS->shape_get_data(source_shape_rid));
		master_shapes.push_back(master_shape_rid);
	}
	_mesh_master_shape_rids[p_mesh_id] = master_shapes;
}

uint64_t Terrain3DInstanceCollision::_make_slot_key(const RID &p_body_rid, const int p_shape_index) const {
	return (uint64_t(uint32_t(p_body_rid.get_id())) << 32) ^ uint64_t(uint32_t(p_shape_index));
}

void Terrain3DInstanceCollision::_destroy_debug_mesh_instances() {
	LocalVector<uint64_t> keys;
	keys.reserve(_debug_mesh_slot_pairs.size());
	for (const KeyValue<uint64_t, RID> &entry : _debug_mesh_slot_pairs) {
		keys.push_back(entry.key);
	}
	for (int i = 0; i < keys.size(); i++) {
		const uint64_t key = keys[i];
		if (!_debug_mesh_slot_pairs.has(key)) {
			continue;
		}
		const RID visual_rid = _debug_mesh_slot_pairs[key];
		if (visual_rid.is_valid()) {
			RS->free_rid(visual_rid);
		}
		_debug_mesh_slot_pairs.erase(key);
	}
}

void Terrain3DInstanceCollision::_create_or_update_debug_mesh_instance(const uint64_t p_slot_key, const Transform3D &p_xform, const Ref<ArrayMesh> &p_debug_mesh) {
	if (!is_editor_mode() || !_terrain->is_inside_tree() || !p_debug_mesh.is_valid()) {
		return;
	}
	if (_debug_mesh_slot_pairs.has(p_slot_key)) {
		const RID visual_rid = _debug_mesh_slot_pairs[p_slot_key];
		if (visual_rid.is_valid()) {
			RS->instance_set_transform(visual_rid, p_xform);
			RS->instance_set_base(visual_rid, p_debug_mesh->get_rid());
			return;
		}
	}
	const RID visual_rid = RS->instance_create();
	RS->instance_set_scenario(visual_rid, _terrain->get_world_3d()->get_scenario());
	RS->instance_set_base(visual_rid, p_debug_mesh->get_rid());
	RS->instance_set_transform(visual_rid, p_xform);
	_debug_mesh_slot_pairs[p_slot_key] = visual_rid;
}

void Terrain3DInstanceCollision::update() {
	IS_INIT(VOID);
	if (!is_enabled() || (IS_EDITOR && !is_editor_mode())) {
		return;
	}
	if (!_terrain->is_inside_world()) {
		return;
	}

	const int time = Time::get_singleton()->get_ticks_usec();
	const int region_size = _terrain->get_region_size();
	const real_t vertex_spacing = _terrain->get_vertex_spacing();
	const int cell_size = Terrain3DInstancer::CELL_SIZE;
	const Vector3 target_pos = _terrain->get_collision_target_position();
	const Vector2i snapped_pos = _snap_to_cell_grid(target_pos, vertex_spacing, cell_size);
	const real_t radius_descaled = _radius / vertex_spacing;

	if (!_dirty && (_last_snapped_pos - snapped_pos).length_squared() == 0) {
		return;
	}
	if (!_terrain->get_data()->has_regionp(target_pos)) {
		return;
	}

	if (_dirty) {
		_dirty = false;
		destroy();
	}

	const InstanceCellList cells_to_build = _get_instance_cells_to_build(snapped_pos, radius_descaled, region_size, cell_size);
	_active_instance_cells.clear();
	for (int i = 0; i < cells_to_build.size(); i++) {
		_active_instance_cells[cells_to_build[i]] = true;
	}
	const MeshInstanceBuildData build_data = _get_instance_build_data(cells_to_build, region_size, cell_size, vertex_spacing);

	if (is_editor_mode()) {
		_destroy_debug_mesh_instances();
	}
	for (const KeyValue<int, RID> &entry : _instance_body_rids) {
		_clear_body_shapes(entry.value);
	}

	for (const KeyValue<int, InstanceTransforms> &mesh_entry : build_data) {
		const int mesh_id = mesh_entry.key;
		const Ref<Terrain3DMeshAsset> ma = _terrain->get_assets()->get_mesh_asset(mesh_id);
		if (!ma.is_valid() || !ma->is_enabled() || !ma->is_instance_collision_enabled()) {
			continue;
		}

		_ensure_body_for_mesh(mesh_id, ma);
		_ensure_master_shapes_for_mesh(mesh_id, ma);
		if (!_mesh_master_shape_rids.has(mesh_id) || !_instance_body_rids.has(mesh_id)) {
			continue;
		}

		const LocalVector<RID> &master_shapes = _mesh_master_shape_rids[mesh_id];
		if (master_shapes.is_empty()) {
			continue;
		}
		const RID body_rid = _instance_body_rids[mesh_id];
		const InstanceTransforms &instance_xforms = mesh_entry.value;
		for (int x = 0; x < instance_xforms.size(); x++) {
			const Transform3D instance_xform = instance_xforms[x];
			for (int s = 0; s < master_shapes.size(); s++) {
				if (s >= ma->get_shape_transforms().size()) {
					continue;
				}
				const RID shape_rid = master_shapes[s];
				if (!shape_rid.is_valid()) {
					continue;
				}
				const Transform3D this_transform = instance_xform * Transform3D(ma->get_shape_transforms()[s]);
				PS->body_add_shape(body_rid, shape_rid, this_transform);

				if (is_editor_mode() && s < ma->get_shapes().size()) {
					const Ref<Shape3D> ma_shape = cast_to<Shape3D>(ma->get_shapes()[s]);
					if (ma_shape.is_valid()) {
						const int shape_idx = PS->body_get_shape_count(body_rid) - 1;
						const uint64_t slot_key = _make_slot_key(body_rid, shape_idx);
						_create_or_update_debug_mesh_instance(slot_key, this_transform, ma_shape->get_debug_mesh());
					}
				}
			}
		}
	}

	_last_snapped_pos = snapped_pos;
	LOG(EXTREME, "Instance collision active cells: ", _active_instance_cells.size(), ", update time: ", Time::get_singleton()->get_ticks_usec() - time, " us");
}

void Terrain3DInstanceCollision::destroy() {
	if (is_editor_mode()) {
		_destroy_debug_mesh_instances();
	}

	for (const KeyValue<int, RID> &body_entry : _instance_body_rids) {
		const RID &body_rid = body_entry.value;
		_clear_body_shapes(body_rid);
		if (body_rid.is_valid()) {
			PS->free_rid(body_rid);
		}
	}
	_instance_body_rids.clear();

	LocalVector<int> mesh_ids;
	mesh_ids.reserve(_mesh_master_shape_rids.size());
	for (const KeyValue<int, LocalVector<RID>> &entry : _mesh_master_shape_rids) {
		mesh_ids.push_back(entry.key);
	}
	for (int i = 0; i < mesh_ids.size(); i++) {
		_destroy_master_shapes_for_mesh(mesh_ids[i]);
	}
	_mesh_master_shape_rids.clear();

	_active_instance_cells.clear();
	_last_snapped_pos = V2I_MAX;
}
