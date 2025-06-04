// Copyright © 2023-2026 Cory Petkovsek, Roope Palmroos, and Contributors.

#include "terrain_3d_collision.h"
#include "constants.h"
#include "godot_compat.h"
#include "logger.h"
#include "terrain_3d.h"
#include "terrain_3d_data.h"
#include "terrain_3d_util.h"

///////////////////////////
// Private Functions
///////////////////////////

// Calculates shape data from top left position. Assumes descaled and snapped.
Dictionary Terrain3DCollision::_get_shape_data(const Vector2i &p_position, const int p_size) {
	IS_DATA_INIT_MESG("Terrain not initialized", Dictionary());
	const Terrain3DData *data = _terrain->get_data();

	// Get region_loc of top left corner of descaled and grid snapped collision shape position
	Vector2i region_loc = V2I_DIVIDE_FLOOR(p_position, _terrain->get_region_size());
	const Terrain3DRegion *region = data->get_region_ptr(region_loc);
	if (!region || region->is_deleted()) {
		LOG(EXTREME, "Region not found at: ", region_loc, ". Returning blank");
		return Dictionary();
	}

	int hshape_size = p_size + 1; // Calculate last vertex at end
	const PackedRealArray heights_arr = data->get_modified_heights(Rect2i(p_position, V2I(hshape_size)));
	const real_t *heights = heights_arr.ptr();
	PackedRealArray map_data = PackedRealArray();
	map_data.resize(hshape_size * hshape_size);
	real_t *map_data_ptr = map_data.ptrw();
	real_t min_height = FLT_MAX;
	real_t max_height = -FLT_MAX;

	for (int z = 0; z < hshape_size; z++) {
		for (int x = 0; x < hshape_size; x++) {
			// Choose array indexing to match triangulation of heightmapshape with the mesh
			// https://stackoverflow.com/questions/16684856/rotating-a-2d-pixel-array-by-90-degrees
			// Normal array index rotated Y=0 - shape rotation Y=0 (xform below)
			// int index = z * hshape_size + x;
			// Array Index Rotated Y=-90 - must rotate shape Y=+90 (xform below)
			int index = hshape_size - 1 - z + x * hshape_size;
			real_t height = heights[z * hshape_size + x];
			map_data_ptr[index] = height;
			if (!std::isnan(height)) {
				min_height = MIN(min_height, height);
				max_height = MAX(max_height, height);
			}
		}
	}

	// Non rotated shape for normal array index above
	//Transform3D xform = Transform3D(Basis(), global_pos);
	// Rotated shape Y=90 for -90 rotated array index
	Transform3D xform = Transform3D(Basis(V3_UP, Math::PI * .5), v2iv3(p_position + V2I(p_size / 2)));
	Dictionary shape_data;
	shape_data["width"] = hshape_size;
	shape_data["depth"] = hshape_size;
	shape_data["heights"] = map_data;
	shape_data["xform"] = xform;
	shape_data["min_height"] = min_height;
	shape_data["max_height"] = max_height;
	return shape_data;
}

void Terrain3DCollision::_shape_set_disabled(const int p_shape_id, const bool p_disabled) {
	if (is_editor_mode()) {
		CollisionShape3D *shape = _shapes[p_shape_id];
		shape->set_disabled(p_disabled);
		shape->set_visible(!p_disabled);
	} else {
		PS->body_set_shape_disabled(_static_body_rid, p_shape_id, p_disabled);
	}
}

void Terrain3DCollision::_shape_set_transform(const int p_shape_id, const Transform3D &p_xform) {
	if (is_editor_mode()) {
		CollisionShape3D *shape = _shapes[p_shape_id];
		shape->set_transform(p_xform);
	} else {
		PS->body_set_shape_transform(_static_body_rid, p_shape_id, p_xform);
	}
}

Vector3 Terrain3DCollision::_shape_get_position(const int p_shape_id) const {
	if (is_editor_mode()) {
		return _shapes[p_shape_id]->get_global_position();
	} else {
		return PS->body_get_shape_transform(_static_body_rid, p_shape_id).origin;
	}
}

void Terrain3DCollision::_shape_set_data(const int p_shape_id, const Dictionary &p_dict) {
	if (is_editor_mode()) {
		CollisionShape3D *shape = _shapes[p_shape_id];
		Ref<HeightMapShape3D> hshape = shape->get_shape();
		hshape->set_map_data(p_dict["heights"]);
	} else {
		RID shape_rid = PS->body_get_shape(_static_body_rid, p_shape_id);
		PS->shape_set_data(shape_rid, p_dict);
	}
}

void Terrain3DCollision::_reload_physics_material() {
	if (is_editor_mode()) {
		if (_static_body) {
			_static_body->set_physics_material_override(_physics_material);
		}
	} else {
		if (_static_body_rid.is_valid()) {
			if (_physics_material.is_null()) {
				PS->body_set_param(_static_body_rid, PhysicsServer3D::BODY_PARAM_BOUNCE, 0.f);
				PS->body_set_param(_static_body_rid, PhysicsServer3D::BODY_PARAM_FRICTION, 1.f);
			} else {
				real_t computed_bounce = _physics_material->get_bounce() * (_physics_material->is_absorbent() ? -1.f : 1.f);
				real_t computed_friction = _physics_material->get_friction() * (_physics_material->is_rough() ? -1.f : 1.f);
				PS->body_set_param(_static_body_rid, PhysicsServer3D::BODY_PARAM_BOUNCE, computed_bounce);
				PS->body_set_param(_static_body_rid, PhysicsServer3D::BODY_PARAM_FRICTION, computed_friction);
			}
		}
	}
	if (_physics_material.is_valid()) {
		LOG(DEBUG, "Setting PhysicsMaterial bounce: ", _physics_material->get_bounce(), ", friction: ", _physics_material->get_friction());
	}
}

Terrain3DCollision::InstanceCellList Terrain3DCollision::_get_instance_cells_to_build(const Vector2i &p_snapped_pos, const real_t p_radius, const int p_region_size, const int p_cell_size, const real_t p_vertex_spacing) {
	if (!is_instance_collision_enabled()) {
		return InstanceCellList();
	}
	LOG(EXTREME, "Building list of instance cells within the radius (descaled units)");
	InstanceCellList instance_cells_to_build;
	const int cells_per_region = p_region_size / p_cell_size;

	// p_snapped_pos is descaled (vertex units), p_radius_descaled is descaled (vertex units)
	const real_t radius_sq = p_radius * p_radius;
	// number of cell steps to cover radius
	const int cell_radius = int(Math::ceil(p_radius / real_t(p_cell_size)));

	for (int x = -cell_radius; x <= cell_radius; ++x) {
		for (int y = -cell_radius; y <= cell_radius; ++y) {
			const Vector2i grid_pos = p_snapped_pos + Vector2i(x * p_cell_size, y * p_cell_size);
			const Vector2i region_loc = V2I_DIVIDE_FLOOR(grid_pos, p_region_size);

			// If the region for this cell is not loaded, skip it.
			const Terrain3DRegion *region = _terrain->get_data()->get_region_ptr(region_loc);
			if (!region || region->is_deleted()) {
				continue;
			}

			// region-local grid coordinate (vertex/grid units)
			const Vector2i region_local_coord = grid_pos - region_loc * p_region_size;
			const Vector2i local_cell = V2I_DIVIDE_FLOOR(region_local_coord, p_cell_size);
			const Vector2i cell_loc = region_loc * cells_per_region + local_cell; // global cell index

			// Compute cell bounds in descaled (vertex) units
			const Vector2 cell_min = Vector2(cell_loc) * real_t(p_cell_size);
			const Vector2 cell_max = cell_min + Vector2(real_t(p_cell_size), real_t(p_cell_size));

			// Closest point on AABB to the p_snapped_pos

			Vector2 closest;
			closest.x = CLAMP(p_snapped_pos.x, cell_min.x, cell_max.x);
			closest.y = CLAMP(p_snapped_pos.y, cell_min.y, cell_max.y);

			// Distance compare in descaled space using closest point (AABB-circle test)
			if ((closest - p_snapped_pos).length_squared() > radius_sq) {
				continue;
			}

			// Only build cells we don't already have active
			if (_active_instance_cells.has(cell_loc)) {
				continue;
			}

			instance_cells_to_build.push_back(cell_loc);
		}
	}

	return instance_cells_to_build;
}

HashMap<int, Terrain3DCollision::InstanceShapeGroups> Terrain3DCollision::_get_recyclable_instances(const Vector2i &p_snapped_pos, const real_t p_radius_descaled, const int p_cell_size, const real_t p_vertex_spacing) {
	HashMap<int, InstanceShapeGroups> recyclable_mesh_instance_shapes;
	LOG(EXTREME, "Decomposing cells beyond (descaled radius): ", p_radius_descaled, " of ", p_snapped_pos);
	const real_t radius_sq = p_radius_descaled * p_radius_descaled;
	LocalVector<Vector2i> cells_to_remove;

	for (const KeyValue<Vector2i, HashMap<int, InstanceShapeGroups>> &cell_pair : _active_instance_cells) {
		const Vector2i cell_origin = cell_pair.key;
		// cell_origin is global cell index (cell units)
		const Vector2 cell_min = Vector2(cell_origin) * real_t(p_cell_size);
		const Vector2 cell_max = cell_min + Vector2(real_t(p_cell_size), real_t(p_cell_size));

		// Closest point on AABB to the brush center
		Vector2 closest;
		closest.x = CLAMP(p_snapped_pos.x, cell_min.x, cell_max.x);
		closest.y = CLAMP(p_snapped_pos.y, cell_min.y, cell_max.y);

		// If closest point is within radius, keep the cell
		if ((closest - p_snapped_pos).length_squared() <= radius_sq) {
			continue;
		}

		// This cell is outside the desired radius and should be decomposed.
		LOG(EXTREME, "Decomposing at ", cell_origin);
		const HashMap<int, InstanceShapeGroups> &active_instances_dict = cell_pair.value;
		for (const KeyValue<int, InstanceShapeGroups> &mesh_pair : active_instances_dict) {
			const int mesh_asset_id = mesh_pair.key;
			const InstanceShapeGroups &active_instances_arr = mesh_pair.value;
			// Grab existing vector of unused assets for this mesh type and append
			InstanceShapeGroups *unused_assets = recyclable_mesh_instance_shapes.getptr(mesh_asset_id);
			if (!unused_assets) {
				recyclable_mesh_instance_shapes[mesh_asset_id] = InstanceShapeGroups();
				unused_assets = recyclable_mesh_instance_shapes.getptr(mesh_asset_id);
				if (!unused_assets) {
					continue;
				}
			}
			for (int i = 0; i < active_instances_arr.size(); i++) {
				unused_assets->push_back(active_instances_arr[i]);
			}
			LOG(EXTREME, "Stashed ", active_instances_arr.size(), " * mesh asset ID ", mesh_asset_id);
		}
		cells_to_remove.push_back(cell_origin);
	}

	for (int i = 0; i < cells_to_remove.size(); i++) {
		_active_instance_cells.erase(cells_to_remove[i]);
	}
	return recyclable_mesh_instance_shapes;
}

HashMap<int, HashMap<Vector2i, Terrain3DCollision::InstanceTransforms>> Terrain3DCollision::_get_instance_build_data(const InstanceCellList &p_instance_cells_to_build, const int p_region_size, const int p_cell_size, const real_t p_vertex_spacing) {
	if (!is_instance_collision_enabled()) {
		return HashMap<int, HashMap<Vector2i, InstanceTransforms>>();
	}
	HashMap<int, HashMap<Vector2i, InstanceTransforms>> mesh_instance_build_data;
	const int cells_per_region = p_region_size / p_cell_size;
	LOG(EXTREME, "Building instance data");

	const int mesh_count = _terrain->get_assets()->get_mesh_count();
	for (int mesh_id = 0; mesh_id < mesh_count; mesh_id++) {
		// Verify mesh id is valid and has some meshes
		LOG(EXTREME, "Checking mesh id ", mesh_id);
		const Ref<Terrain3DMeshAsset> ma = _terrain->get_assets()->get_mesh_asset(mesh_id);

		if (!ma.is_valid()) {
			LOG(WARN, "MeshAsset ", mesh_id, " is null, skipping");
			continue;
		}

		if (!ma->is_enabled()) {
			continue;
		}

		if (!ma->is_instance_collision_enabled()) {
			continue;
		}

		if (ma->get_shape_count() == 0) {
			LOG(EXTREME, "MeshAsset ", mesh_id, " valid but has no collision shapes, skipping");
			continue;
		}

		HashMap<Vector2i, InstanceTransforms> cells;

		for (const Vector2i cell_position : p_instance_cells_to_build) {
			const Vector2i region_loc = Vector2i((Vector2(cell_position) / real_t(cells_per_region)).floor());
			const Terrain3DRegion *region = _terrain->get_data()->get_region_ptr(region_loc);

			if (!region) {
				LOG(WARN, "Could not get region ", region_loc, " for cell at ", cell_position);
				continue;
			}

			const Vector2i cell_loc = cell_position - (region_loc * cells_per_region);
			const Dictionary mesh_inst_dict = region->get_instances();

			// This could be checked once per region, if the layout was {region: { cell }} instead
			// But right now it may be tested many times for the same region
			if (!mesh_inst_dict.has(mesh_id)) {
				continue;
			}

			const Dictionary cell_inst_dict = mesh_inst_dict[mesh_id];
			if (!cell_inst_dict.has(cell_loc)) {
				// no instances in this cell
				continue;
			}

			const Array triple = cell_inst_dict[cell_loc];
			if (triple.is_empty()) {
				LOG(WARN, "Triple is empty");
				continue;
			}

			TypedArray<Transform3D> xforms = triple[0];
			if (xforms.is_empty()) {
				// no instances to add
				continue;
			}

			LOG(DEBUG, xforms.size(), " instances of ", mesh_id, " to build in ", cell_position);

			// Compute region global offset once (Vector3) to avoid integer/implicit op errors.
			const Vector3 region_global_offset = v2iv3(region_loc) * real_t(p_region_size) * p_vertex_spacing;

			// Make an explicit local copy of region_space transforms before mutating to global.
			InstanceTransforms transformed_xforms;
			transformed_xforms.resize(xforms.size());
			for (int xi = 0; xi < xforms.size(); xi++) {
				Transform3D t = Transform3D(xforms[xi]); // region-local
				t.origin += region_global_offset; // global transform
				transformed_xforms[xi] = t;
			}

			cells[cell_position] = transformed_xforms;

			// Next cell
		}

		if (cells.size() > 0) {
			mesh_instance_build_data[mesh_id] = cells;
		}

		// Next mesh type
	}
	return mesh_instance_build_data;
}

HashMap<int, Terrain3DCollision::RecyclableShapePool> Terrain3DCollision::_get_unused_instance_shapes(const HashMap<int, HashMap<Vector2i, InstanceTransforms>> &p_instance_build_data, HashMap<int, InstanceShapeGroups> &p_recyclable_instance_shapes) {
	HashMap<int, RecyclableShapePool> unused_instance_shapes;
	LOG(EXTREME, "Decomposing spare assets");
	LocalVector<int> spare_instance_keys;
	for (const KeyValue<int, InstanceShapeGroups> &entry : p_recyclable_instance_shapes) {
		spare_instance_keys.push_back(entry.key);
	}
	LOG(DEBUG, spare_instance_keys.size(), " types of instance to decompose");
	for (int key_idx = 0; key_idx < spare_instance_keys.size(); key_idx++) {
		const int mesh_id = spare_instance_keys[key_idx];
		LOG(EXTREME, "Decomposing spare mesh id ", mesh_id);

		if (!p_recyclable_instance_shapes.has(mesh_id)) {
			continue;
		}

		InstanceShapeGroups *ma_arr = p_recyclable_instance_shapes.getptr(mesh_id);
		if (!ma_arr || ma_arr->is_empty()) {
			LOG(ERROR, "Unexpectedly found no more assets to decompose");
			continue;
		}

		int keep_count = 0;
		if (p_instance_build_data.has(mesh_id)) {
			const HashMap<Vector2i, InstanceTransforms> &cell_data = p_instance_build_data[mesh_id];
			for (const KeyValue<Vector2i, InstanceTransforms> &cell_pair : cell_data) {
				const InstanceTransforms &cell_xforms = cell_pair.value;
				keep_count += cell_xforms.size();
			}
		}

		LOG(DEBUG, "Decomposing all but ", keep_count, " assets of type ", mesh_id);

		// Number of instances we can fully decompose into shapes while leaving
		// enough instances to match those we will rebuild
		const int nb_instances_to_decompose = MAX(0, int(ma_arr->size()) - keep_count);
		for (int i = 0; i < nb_instances_to_decompose; i++) {
			InstanceShapeGroup ma_instance = ma_arr->pop_back();
			for (int rid_i = 0; rid_i < ma_instance.size(); rid_i++) {
				const RID rid = ma_instance[rid_i];
				// Determine shape type to place it in the unused pool keyed by type
				const int shape_type = PS->shape_get_type(rid);
				if (!rid.is_valid()) {
					LOG(WARN, "Tried to decompose shape with invalid RID");
					continue;
				}
				RecyclableShapePool *unused_shapes = unused_instance_shapes.getptr(shape_type);
				if (!unused_shapes) {
					unused_instance_shapes[shape_type] = RecyclableShapePool();
					unused_shapes = unused_instance_shapes.getptr(shape_type);
					if (!unused_shapes) {
						continue;
					}
				}
				unused_shapes->push_back(rid);
				LOG(EXTREME, "Stored shape ", rid);
			}
		}

		if (ma_arr->is_empty()) {
			p_recyclable_instance_shapes.erase(mesh_id);
		}
	}

	return unused_instance_shapes;
}

void Terrain3DCollision::_rebuild_instance_shape_index_map() {
	LOG(EXTREME, "Rebuilding shape indices");
	_RID_index_map.clear();
	for (const KeyValue<int, RID> &mesh_pair : _instance_body_rids) {
		const RID body_rid = mesh_pair.value;
		if (!body_rid.is_valid()) {
			continue;
		}
		for (int i = 0; i < PS->body_get_shape_count(body_rid); i++) {
			RIDBodyShapeData body_shape_data;
			body_shape_data.body_rid = body_rid;
			body_shape_data.shape_index = i;
			_RID_index_map[PS->body_get_shape(body_rid, i)] = body_shape_data;
		}
	}
}

void Terrain3DCollision::_rebuild_instance_shape_index_map_for_body(const RID &p_body_rid) {
	if (!p_body_rid.is_valid()) {
		return;
	}

	LocalVector<RID> stale_shape_rids;
	for (const KeyValue<RID, RIDBodyShapeData> &entry : _RID_index_map) {
		if (entry.value.body_rid == p_body_rid) {
			stale_shape_rids.push_back(entry.key);
		}
	}
	for (int i = 0; i < stale_shape_rids.size(); i++) {
		_RID_index_map.erase(stale_shape_rids[i]);
	}

	for (int i = 0; i < PS->body_get_shape_count(p_body_rid); i++) {
		RIDBodyShapeData body_shape_data;
		body_shape_data.body_rid = p_body_rid;
		body_shape_data.shape_index = i;
		_RID_index_map[PS->body_get_shape(p_body_rid, i)] = body_shape_data;
	}
}

void Terrain3DCollision::_destroy_remaining_instance_shapes(HashMap<int, RecyclableShapePool> &p_unused_instance_shapes) {
	LOG(EXTREME, "Destroying unused shapes");
	for (const KeyValue<int, RecyclableShapePool> &entry : p_unused_instance_shapes) {
		const int shape_type = entry.key;
		const RecyclableShapePool &inactive_shapes = entry.value;
		LOG(DEBUG, "    Shape type: ", shape_type, " Found ", inactive_shapes.size(), " shapes");
		for (int rid_i = 0; rid_i < inactive_shapes.size(); rid_i++) {
			const RID shape_rid = inactive_shapes[rid_i];
			if (!shape_rid.is_valid()) {
				LOG(WARN, "Attempted to destroy an invalid shape");
				continue;
			}
			_queue_debug_mesh_update(shape_rid, Transform3D(), Ref<ArrayMesh>(), DebugMeshInstanceData::Action::DESTROY);
			PS->free_rid(shape_rid);
			LOG(EXTREME, "Destroyed ", shape_rid);
		}
	}
	p_unused_instance_shapes.clear();
}

void Terrain3DCollision::_generate_instances(const HashMap<int, HashMap<Vector2i, InstanceTransforms>> &p_instance_build_data, HashMap<int, InstanceShapeGroups> &p_recyclable_instances, HashMap<int, RecyclableShapePool> &p_unused_instance_shapes) {
	LOG(EXTREME, "Generating instances");
	for (const KeyValue<int, HashMap<Vector2i, InstanceTransforms>> &mesh_entry : p_instance_build_data) {
		const int mesh_id = mesh_entry.key;
		const Ref<Terrain3DMeshAsset> ma = _terrain->get_assets()->get_mesh_asset(mesh_id);
		if (!ma.is_valid()) {
			continue;
		}
		RID body_rid;
		if (_instance_body_rids.has(mesh_id)) {
			body_rid = _instance_body_rids[mesh_id];
		}
		if (!body_rid.is_valid()) {
			body_rid = PS->body_create();
			PS->body_set_mode(body_rid, PhysicsServer3D::BODY_MODE_STATIC);
			PS->body_set_space(body_rid, _terrain->get_world_3d()->get_space());
			PS->body_attach_object_instance_id(body_rid, _terrain->get_instance_id());
			_instance_body_rids[mesh_id] = body_rid;
		}

		PS->body_set_collision_mask(body_rid, ma->get_instance_collision_mask());
		PS->body_set_collision_layer(body_rid, ma->get_instance_collision_layers());
		PS->body_set_collision_priority(body_rid, _priority);

		if (!ma->get_instance_physics_material().is_valid()) {
			PS->body_set_param(body_rid, PhysicsServer3D::BODY_PARAM_BOUNCE, 0.f);
			PS->body_set_param(body_rid, PhysicsServer3D::BODY_PARAM_FRICTION, 1.f);
		} else {
			real_t computed_bounce = ma->get_instance_physics_material()->get_bounce() * (ma->get_instance_physics_material()->is_absorbent() ? -1.f : 1.f);
			real_t computed_friction = ma->get_instance_physics_material()->get_friction() * (ma->get_instance_physics_material()->is_rough() ? -1.f : 1.f);
			PS->body_set_param(body_rid, PhysicsServer3D::BODY_PARAM_BOUNCE, computed_bounce);
			PS->body_set_param(body_rid, PhysicsServer3D::BODY_PARAM_FRICTION, computed_friction);
		}
	}

	for (const KeyValue<int, HashMap<Vector2i, InstanceTransforms>> &mesh_entry : p_instance_build_data) {
		const int mesh_id = mesh_entry.key;
		const HashMap<Vector2i, InstanceTransforms> &cell_data = mesh_entry.value;
		if (cell_data.is_empty()) {
			// No new instances of this type are needed
			continue;
		}
		const Ref<Terrain3DMeshAsset> ma = _terrain->get_assets()->get_mesh_asset(mesh_id);
		if (ma.is_valid()) {
			if (!ma->is_enabled()) {
				LOG(ERROR, mesh_id, " is not enabled. This shouldn't happen.");
				continue;
			}
			if (!ma->is_instance_collision_enabled()) {
				continue;
			}
			if (ma->get_shapes().is_empty()) {
				LOG(ERROR, "MeshAsset ", mesh_id, " valid but has no collision shapes, skipping. This shouldn't happen.");
				continue;
			}
		} else {
			LOG(ERROR, "MeshAsset ", mesh_id, " is null, skipping. This shouldn't happen.");
			continue;
		}

		const RID target_body = _instance_body_rids[mesh_id];
		for (const KeyValue<Vector2i, InstanceTransforms> &cell_entry : cell_data) {
			const Vector2i &cell_pos = cell_entry.key;
			const InstanceTransforms &xforms = cell_entry.value;

			if (xforms.is_empty()) {
				LOG(ERROR, "No instances of type ", mesh_id, " in cell ", cell_pos, " to create. This shouldn't happen.");
				continue;
			}

			for (int x = 0; x < xforms.size(); x++) {
				const Transform3D xform = xforms[x];
				InstanceShapeGroup shapes;
				HashMap<int, InstanceShapeGroups> *active_instances_dict = _active_instance_cells.getptr(cell_pos);
				if (!active_instances_dict) {
					_active_instance_cells[cell_pos] = HashMap<int, InstanceShapeGroups>();
					active_instances_dict = _active_instance_cells.getptr(cell_pos);
					if (!active_instances_dict) {
						continue;
					}
				}

				InstanceShapeGroups *active_instances_arr = active_instances_dict->getptr(mesh_id);
				if (!active_instances_arr) {
					(*active_instances_dict)[mesh_id] = InstanceShapeGroups();
					active_instances_arr = active_instances_dict->getptr(mesh_id);
					if (!active_instances_arr) {
						continue;
					}
				}

				InstanceShapeGroups *reusable_assets = p_recyclable_instances.getptr(mesh_id);
				if (reusable_assets && !reusable_assets->is_empty()) {
					// If we have a fully formed instance (array of RIDs) available then
					// pop one and reposition its member shapes rather than creating new shapes.
					InstanceShapeGroup reusable_shapes = reusable_assets->pop_back();
					if (reusable_assets->is_empty()) {
						p_recyclable_instances.erase(mesh_id);
					}
					for (int s = 0; s < reusable_shapes.size(); s++) {
						const Transform3D shape_transform = ma->get_shape_transforms()[s];
						const Transform3D this_transform = xform * shape_transform;
						const RID shape_rid = reusable_shapes[s];
						// Get the shape index and body from the map if present
						if (!_RID_index_map.has(shape_rid)) {
							LOG(ERROR, shape_rid, " does not have an entry in RID_index_map. This shouldn't happen.");
							continue;
						}
						const RIDBodyShapeData map_entry = _RID_index_map[shape_rid];
						RID current_body = map_entry.body_rid;
						int shape_id = map_entry.shape_index;

						// If the shape is on a different body, move it to target body
						if (current_body != target_body) {
							if (current_body.is_valid()) {
								PS->body_remove_shape(current_body, shape_id);
								_rebuild_instance_shape_index_map_for_body(current_body);
							}
							// Add to target body
							PS->body_add_shape(target_body, shape_rid, this_transform);
							RIDBodyShapeData moved_shape_data;
							moved_shape_data.body_rid = target_body;
							moved_shape_data.shape_index = PS->body_get_shape_count(target_body) - 1;
							_RID_index_map[shape_rid] = moved_shape_data;
							LOG(EXTREME, "Reparented shape ", shape_rid, " to body for mesh ", mesh_id);
						} else {
							// Same body so just update transform
							PS->body_set_shape_transform(target_body, shape_id, this_transform);
						}
						if (is_instance_collision_editor_mode()) {
							const Ref<Shape3D> &ma_shape = cast_to<Shape3D>(ma->get_shapes()[s]);
							_queue_debug_mesh_update(shape_rid, this_transform, ma_shape->get_debug_mesh(), DebugMeshInstanceData::Action::UPDATE);
						}
					}
					active_instances_arr->push_back(reusable_shapes);
				} else {
					// No shapes to recycle, create new ones or reuse spare shapes
					LOG(DEBUG, "No instances of ", mesh_id, " to recycle");
					for (int i = 0; i < ma->get_shape_count(); i++) {
						const Ref<Shape3D> ma_shape = cast_to<Shape3D>(ma->get_shapes()[i]);
						const Transform3D shape_transforms = ma->get_shape_transforms()[i];
						const int shape_type = PS->shape_get_type(ma_shape->get_rid());
						const Transform3D this_transform = xform * shape_transforms;
						RID shape_rid = RID();
						// Check for a shape in the unused shapes pool
						RecyclableShapePool *unused_shapes = p_unused_instance_shapes.getptr(shape_type);

						if (unused_shapes && !unused_shapes->is_empty()) {
							const int unused_back_idx = unused_shapes->size() - 1;
							shape_rid = (*unused_shapes)[unused_back_idx];
							unused_shapes->remove_at(unused_back_idx);
							if (unused_shapes->is_empty()) {
								p_unused_instance_shapes.erase(shape_type);
							}
							// If shape belonged to another body, reparent it
							if (_RID_index_map.has(shape_rid)) {
								const RIDBodyShapeData me = _RID_index_map[shape_rid];
								RID current_body = me.body_rid;
								int current_idx = me.shape_index;

								if (current_body != target_body) {
									if (current_body.is_valid()) {
										PS->body_remove_shape(current_body, current_idx);
										_rebuild_instance_shape_index_map_for_body(current_body);
									}
									PS->body_add_shape(target_body, shape_rid, this_transform);
									RIDBodyShapeData moved_shape_data;
									moved_shape_data.body_rid = target_body;
									moved_shape_data.shape_index = PS->body_get_shape_count(target_body) - 1;
									_RID_index_map[shape_rid] = moved_shape_data;
									LOG(EXTREME, "Reparented shape ", shape_rid, " to body for mesh ", mesh_id);
								} else {
									// same body: update transform
									PS->body_set_shape_transform(target_body, current_idx, this_transform);
								}
							}
							// Copy geometry and set transform if newly created or moved
							PS->shape_set_data(shape_rid, PS->shape_get_data(ma_shape->get_rid()));
							// If shape was newly added to body, we need to set map entry later when rebuilding
							shapes.push_back(shape_rid);
							if (is_instance_collision_editor_mode()) {
								_queue_debug_mesh_update(shape_rid, this_transform, ma_shape->get_debug_mesh(), DebugMeshInstanceData::Action::UPDATE);
							}
						}
						// If we didn't find a shape to recycle, create a new one
						if (!shape_rid.is_valid()) {
							LOG(DEBUG, "No shapes to recycle. Creating new shape for ", ma_shape->get_name(), " type: ", shape_type);
							// Create shape using PS
							// Different methods are required to create different shapes
							switch (shape_type) {
								case PhysicsServer3D::ShapeType::SHAPE_SPHERE:
									shape_rid = PS->sphere_shape_create();
									break;
								case PhysicsServer3D::ShapeType::SHAPE_BOX:
									shape_rid = PS->box_shape_create();
									break;
								case PhysicsServer3D::ShapeType::SHAPE_CAPSULE:
									shape_rid = PS->capsule_shape_create();
									break;
								case PhysicsServer3D::ShapeType::SHAPE_CYLINDER:
									shape_rid = PS->cylinder_shape_create();
									break;
								case PhysicsServer3D::ShapeType::SHAPE_CONVEX_POLYGON:
									shape_rid = PS->convex_polygon_shape_create();
									break;
								case PhysicsServer3D::ShapeType::SHAPE_CONCAVE_POLYGON:
									shape_rid = PS->concave_polygon_shape_create();
									break;
								default:
									LOG(WARN, "Tried to use unsupported shape type : ", shape_type);
									break;
							}
							if (!shape_rid.is_valid()) {
								LOG(ERROR, "Failed to create shape type : ", shape_type);
								continue;
							}
							// Add the shape to the target body
							PS->shape_set_data(shape_rid, PS->shape_get_data(ma_shape->get_rid()));
							PS->body_add_shape(target_body, shape_rid, this_transform);
							shapes.push_back(shape_rid);
							if (is_instance_collision_editor_mode()) {
								_queue_debug_mesh_update(shape_rid, this_transform, ma_shape->get_debug_mesh(), DebugMeshInstanceData::Action::CREATE);
							}
						}
						// next shape++
					}
					active_instances_arr->push_back(shapes);
				}
			}
		}
	}
}

void Terrain3DCollision::update_instance_collision() {
	IS_INIT(VOID);
	if (!is_instance_collision_enabled() || (IS_EDITOR && !is_instance_collision_editor_mode())) {
		return;
	}
	const int time = Time::get_singleton()->get_ticks_usec();
	const int region_size = _terrain->get_region_size();
	const real_t vertex_spacing = _terrain->get_vertex_spacing();
	const real_t radius_world = _instance_collision_radius;
	const int cell_size = Terrain3DInstancer::CELL_SIZE;
	const Vector3 target_pos = _terrain->get_collision_target_position();
	// snapped_pos is in descaled (vertex) units
	const Vector2i snapped_pos = _snap_to_grid(target_pos / vertex_spacing);

	// Convert radius from world units to descaled (vertex) units for cell selection and recycling
	const real_t radius_descaled = radius_world / vertex_spacing;

	// Skip if location hasn't moved to next step
	if (!_instance_collision_is_dirty && (_last_snapped_pos_instance_collision - snapped_pos).length_squared() == 0) {
		return;
	}
	if (_instance_collision_is_dirty) {
		_instance_collision_is_dirty = false;
		destroy_instance_collision();
	}
	if (!_terrain->get_data()->has_regionp(target_pos)) {
		return;
	}
	LOG(EXTREME, "Updating instance collision at ", snapped_pos);

	// Determine which cells need to be built (snapped_pos and radius_descaled in descaled units)
	const InstanceCellList instance_cells_to_build = _get_instance_cells_to_build(snapped_pos, radius_descaled, region_size, cell_size, vertex_spacing);

	// Decompose cells outside of radius (snapped_pos and radius_descaled in descaled units)
	HashMap<int, InstanceShapeGroups> recyclable_instances = _get_recyclable_instances(snapped_pos, radius_descaled, cell_size, vertex_spacing);

	// Build a list of instances to create
	HashMap<int, HashMap<Vector2i, InstanceTransforms>> instance_build_data = _get_instance_build_data(instance_cells_to_build, region_size, cell_size, vertex_spacing);

	// Decompose assets which will not be recycled in full
	HashMap<int, RecyclableShapePool> unused_instance_shapes = _get_unused_instance_shapes(instance_build_data, recyclable_instances);

	// Do the instancing
	_generate_instances(instance_build_data, recyclable_instances, unused_instance_shapes);

	// Destroy any remaining unused shapes
	_destroy_remaining_instance_shapes(unused_instance_shapes);

	// Rebuild RID -> [body, index] mapping once after all shape mutations this update
	_rebuild_instance_shape_index_map();

	_last_snapped_pos_instance_collision = snapped_pos;

	LOG(EXTREME, "Active instance collision cell count : ", _active_instance_cells.size());
	LOG(EXTREME, "Instance collision update time: ", Time::get_singleton()->get_ticks_usec() - time, " us");
}

void Terrain3DCollision::destroy_instance_collision() {
	LOG(INFO, "Destroying instance collision");
	const int time = Time::get_singleton()->get_ticks_usec();
	_destroy_debug_mesh_instances();
	for (const KeyValue<int, RID> &body_entry : _instance_body_rids) {
		const RID &body_rid = body_entry.value;
		while (PS->body_get_shape_count(body_rid) > 0) {
			const RID shape_rid = PS->body_get_shape(body_rid, 0);
			PS->body_remove_shape(body_rid, 0);
			PS->free_rid(shape_rid);
			LOG(EXTREME, "Destroyed shape ", shape_rid);
		}
		PS->free_rid(body_rid);
		LOG(EXTREME, "Destroyed body ", body_rid);
	}
	_instance_body_rids.clear();
	_RID_index_map.clear();
	_active_instance_cells.clear();
	_last_snapped_pos_instance_collision = V2I_MAX;
	LOG(EXTREME, "Destroy instance collision update time: ", Time::get_singleton()->get_ticks_usec() - time, " us");
}

void Terrain3DCollision::_create_debug_mesh_instance(const RID &p_shape_rid, const Transform3D &p_xform, const Ref<ArrayMesh> &p_debug_mesh) {
	if (!is_instance_collision_editor_mode()) {
		return;
	}
	const int time = Time::get_singleton()->get_ticks_usec();
	if (!p_xform.is_finite()) {
		LOG(WARN, "Transform invalid for shape ", p_shape_rid);
		LOG(WARN, "xform: ", p_xform);
		return;
	}
	if (!p_debug_mesh.is_valid()) {
		LOG(WARN, "Invalid debug mesh for shape ", p_shape_rid);
		return;
	}
	if (_shape_debug_mesh_pairs.has(p_shape_rid)) {
		LOG(WARN, "Debug mesh instance already exists for shape ", p_shape_rid);
		return;
	}
	const RID visual_rid = RS->instance_create();
	RS->instance_set_scenario(visual_rid, _terrain->get_world_3d()->get_scenario());
	RS->instance_set_base(visual_rid, p_debug_mesh->get_rid());
	RS->instance_set_transform(visual_rid, p_xform);
	_shape_debug_mesh_pairs[p_shape_rid] = visual_rid;
	LOG(EXTREME, "Created visual rid ", visual_rid, "to pair with ", p_shape_rid, " at ", p_xform.origin, " in ", Time::get_singleton()->get_ticks_usec() - time, " us");
}

void Terrain3DCollision::_update_debug_mesh_instance(const RID &p_shape_rid, const Transform3D &p_xform, const Ref<ArrayMesh> &p_debug_mesh) {
	if (!is_instance_collision_editor_mode()) {
		return;
	}
	const int time = Time::get_singleton()->get_ticks_usec();
	if (!p_xform.is_finite()) {
		LOG(WARN, "Transform invalid for shape ", p_shape_rid);
		LOG(WARN, "xform: ", p_xform);
		return;
	}
	if (!_shape_debug_mesh_pairs.has(p_shape_rid)) {
		LOG(EXTREME, "Shape RID not paired with a debug mesh instance, skipping");
		return;
	}
	const RID *visual_rid_ptr = _shape_debug_mesh_pairs.getptr(p_shape_rid);
	if (!visual_rid_ptr) {
		return;
	}
	const RID visual_rid = *visual_rid_ptr;
	if (!visual_rid.is_valid()) {
		LOG(WARN, "Debug mesh instance RID for shape ", p_shape_rid, " was invalid, skipping");
		return;
	}
	RS->instance_set_transform(visual_rid, p_xform);
	RS->instance_set_base(visual_rid, p_debug_mesh->get_rid());
	LOG(EXTREME, "Updated debug mesh instance in : ", Time::get_singleton()->get_ticks_usec() - time, " us");
}

void Terrain3DCollision::_destroy_debug_mesh_instance(const RID &p_shape_rid) {
	const int time = Time::get_singleton()->get_ticks_usec();
	if (!_shape_debug_mesh_pairs.has(p_shape_rid)) {
		LOG(EXTREME, "Shape RID not paired with a visual instance, skipping");
		return;
	}
	const RID *visual_rid_ptr = _shape_debug_mesh_pairs.getptr(p_shape_rid);
	if (!visual_rid_ptr) {
		return;
	}
	const RID visual_rid = *visual_rid_ptr;
	_shape_debug_mesh_pairs.erase(p_shape_rid);
	if (!visual_rid.is_valid()) {
		LOG(EXTREME, "Debug mesh instance RID invalid, skipping");
		return;
	}
	RS->free_rid(visual_rid);
	LOG(EXTREME, "Destroyed debug mesh instance ", visual_rid, " which was paired with shape ", p_shape_rid, "in : ", Time::get_singleton()->get_ticks_usec() - time, " us");
}

void Terrain3DCollision::_destroy_debug_mesh_instances() {
	LOG(INFO, "Destroying visual instances");
	const int time = Time::get_singleton()->get_ticks_usec();

	_debug_visual_instance_queue.clear();
	if (RS->is_connected("frame_pre_draw", callable_mp(this, &Terrain3DCollision::_process_debug_mesh_updates))) {
		LOG(DEBUG, "Disconnect from RS::frame_pre_draw signal");
		RS->disconnect("frame_pre_draw", callable_mp(this, &Terrain3DCollision::_process_debug_mesh_updates));
	}

	// Collect keys first so we can erase from _shape_debug_mesh_pairs safely.
	LocalVector<RID> shape_rids;
	shape_rids.reserve(_shape_debug_mesh_pairs.size());
	for (const KeyValue<RID, RID> &shape_pair : _shape_debug_mesh_pairs) {
		shape_rids.push_back(shape_pair.key);
	}
	for (int i = 0; i < shape_rids.size(); i++) {
		_destroy_debug_mesh_instance(shape_rids[i]);
	}
	LOG(EXTREME, "Destroyed all debug mesh instances in : ", Time::get_singleton()->get_ticks_usec() - time, " us");
}

void Terrain3DCollision::_queue_debug_mesh_update(const RID &p_shape_rid, const Transform3D &p_xform, const Ref<ArrayMesh> &p_debug_mesh, const DebugMeshInstanceData::Action &p_action) {
	DebugMeshInstanceData vi;
	vi.shape_rid = p_shape_rid;
	vi.xform = p_xform;
	vi.debug_mesh = p_debug_mesh;
	vi.action = p_action;
	_debug_visual_instance_queue.push_back(vi);
	if (!RS->is_connected("frame_pre_draw", callable_mp(this, &Terrain3DCollision::_process_debug_mesh_updates))) {
		LOG(DEBUG, "Connect to RS::frame_pre_draw signal");
		RS->connect("frame_pre_draw", callable_mp(this, &Terrain3DCollision::_process_debug_mesh_updates));
	}
}

void Terrain3DCollision::_process_debug_mesh_updates() {
	if (RS->is_connected("frame_pre_draw", callable_mp(this, &Terrain3DCollision::_process_debug_mesh_updates))) {
		LOG(DEBUG, "Disconnect from RS::frame_pre_draw signal");
		RS->disconnect("frame_pre_draw", callable_mp(this, &Terrain3DCollision::_process_debug_mesh_updates));
	}
	for (const DebugMeshInstanceData &vi : _debug_visual_instance_queue) {
		if (vi.action == DebugMeshInstanceData::Action::CREATE && _terrain->is_inside_tree()) {
			_create_debug_mesh_instance(vi.shape_rid, vi.xform, vi.debug_mesh);
		} else if (vi.action == DebugMeshInstanceData::Action::UPDATE && _terrain->is_inside_tree()) {
			_update_debug_mesh_instance(vi.shape_rid, vi.xform, vi.debug_mesh);
		} else if (vi.action == DebugMeshInstanceData::Action::DESTROY) {
			_destroy_debug_mesh_instance(vi.shape_rid);
		}
	}
	_debug_visual_instance_queue.clear();
}

///////////////////////////
// Public Functions
///////////////////////////

void Terrain3DCollision::initialize(Terrain3D *p_terrain) {
	if (p_terrain) {
		_terrain = p_terrain;
	} else {
		return;
	}
	if (!IS_EDITOR && is_editor_mode()) {
		LOG(WARN, "Change collision mode to a non-editor mode for releases");
	}
	build();
}

void Terrain3DCollision::build() {
	IS_DATA_INIT(VOID);
	if (!_terrain->is_inside_world()) {
		LOG(ERROR, "Terrain isn't inside world. Returning.");
		return;
	}

	// Clear collision as the user might change modes in the editor
	destroy();

	// Build only in applicable modes
	if (!is_enabled() || (IS_EDITOR && !is_editor_mode())) {
		return;
	}

	// Create StaticBody3D
	if (is_editor_mode()) {
		LOG(INFO, "Building editor collision");
		_static_body = memnew(StaticBody3D);
		_static_body->set_name("StaticBody3D");
		_static_body->set_as_top_level(true);
		_terrain->add_child(_static_body, true);
		_static_body->set_owner(_terrain);
		_static_body->set_collision_mask(_mask);
		_static_body->set_collision_layer(_layer);
		_static_body->set_collision_priority(_priority);
	} else {
		LOG(INFO, "Building collision with Physics Server");
		_static_body_rid = PS->body_create();
		PS->body_set_mode(_static_body_rid, PhysicsServer3D::BODY_MODE_STATIC);
		PS->body_set_space(_static_body_rid, _terrain->get_world_3d()->get_space());
		PS->body_attach_object_instance_id(_static_body_rid, _terrain->get_instance_id());
		PS->body_set_collision_mask(_static_body_rid, _mask);
		PS->body_set_collision_layer(_static_body_rid, _layer);
		PS->body_set_collision_priority(_static_body_rid, _priority);
	}
	_reload_physics_material();

	// Create CollisionShape3Ds
	int shape_count;
	int hshape_size;
	if (is_dynamic_mode()) {
		int grid_width = _radius * 2 / _shape_size;
		grid_width = int_ceil_pow2(grid_width, 4);
		shape_count = grid_width * grid_width;
		hshape_size = _shape_size + 1;
		LOG(DEBUG, "Grid width: ", grid_width);
	} else {
		shape_count = _terrain->get_data()->get_region_count();
		hshape_size = _terrain->get_region_size() + 1;
	}
	// Preallocate memory for push_back()
	if (is_editor_mode()) {
		_shapes.reserve(shape_count);
	}
	LOG(DEBUG, "Shape count: ", shape_count);
	LOG(DEBUG, "Shape size: ", _shape_size, ", hshape_size: ", hshape_size);
	Transform3D xform(Basis(), V3_MAX);
	for (int i = 0; i < shape_count; i++) {
		if (is_editor_mode()) {
			CollisionShape3D *col_shape = memnew(CollisionShape3D);
			_shapes.push_back(col_shape);
			col_shape->set_name("CollisionShape3D");
			col_shape->set_disabled(true);
			col_shape->set_visible(true);
			col_shape->set_enable_debug_fill(false);
			Ref<HeightMapShape3D> hshape;
			hshape.instantiate();
			hshape->set_map_width(hshape_size);
			hshape->set_map_depth(hshape_size);
			col_shape->set_shape(hshape);
			_static_body->add_child(col_shape, true);
			col_shape->set_owner(_static_body);
			col_shape->set_transform(xform);
		} else {
			RID shape_rid = PS->heightmap_shape_create();
			PS->body_add_shape(_static_body_rid, shape_rid, xform, true);
			LOG(EXTREME, "Adding shape: ", i, ", rid: ", shape_rid.get_id(), " pos: ", _shape_get_position(i));
		}
	}
	_initialized = true;
	update();
}

void Terrain3DCollision::update(const Vector2i &p_region_loc, const bool p_rebuild) {
	IS_INIT(VOID);
	if (!_initialized) {
		return;
	}
	if (p_rebuild && !is_dynamic_mode()) {
		build();
		return;
	}

	int time = Time::get_singleton()->get_ticks_usec();
	real_t spacing = _terrain->get_vertex_spacing();

	if (is_dynamic_mode()) {
		// Snap descaled position to a _shape_size grid (eg. multiples of 16)
		Vector2i snapped_pos = _snap_to_grid(_terrain->get_collision_target_position() / spacing);
		LOG(EXTREME, "Updating collision at ", snapped_pos);

		// Return if target hasn't moved to next grid slot
		if (!p_rebuild && (_last_snapped_pos - snapped_pos).length_squared() == 0) {
			return;
		}

		LOG(EXTREME, "---- 1. Defining area as a radius on a grid ----");
		// Create a 0-N grid, center on snapped_pos
		PackedInt32Array grid;
		int grid_width = _radius * 2 / _shape_size; // 64*2/16 = 8
		grid_width = int_ceil_pow2(grid_width, 4);
		grid.resize(grid_width * grid_width);
		grid.fill(-1);
		int32_t *grid_ptr = grid.ptrw();
		Vector2i grid_offset = -V2I(grid_width / 2); // offset # cells to center of grid
		Vector2i grid_corner = snapped_pos + grid_offset * _shape_size; // Top left of grid
		LOG(EXTREME, "New snapped_pos: ", snapped_pos);
		LOG(EXTREME, "grid_corner: ", grid_corner);
		LOG(EXTREME, "radius: ", _radius, ", grid_width: ", grid_width, ", grid_offset: ", grid_offset, ", # cells: ", grid.size());
		LOG(EXTREME, "shape_size: ", _shape_size);

		LOG(EXTREME, "---- 2. Checking existing shapes ----");
		// If shape is within area, skip
		// Else, mark unused

		// Stores index into _shapes array
		TypedArray<int> inactive_shape_ids;

		real_t radius_sqr = real_t(_radius * _radius);
		Vector2i shape_offset = V2I(_shape_size / 2); // offset meters to top left corner of shape
		int shape_count = is_editor_mode() ? _shapes.size() : PS->body_get_shape_count(_static_body_rid);
		for (int i = 0; i < shape_count; i++) {
			Vector3 shape_global_pos = _shape_get_position(i);
			if (p_rebuild || shape_global_pos.x > 1e20f) {
				inactive_shape_ids.push_back(i);
				_shape_set_disabled(i, true);
				LOG(EXTREME, "Shape ", i, " marked inactive (rebuild or out of bounds)");
				continue;
			}

			// Descale global position of shape center
			Vector3 shape_center = shape_global_pos / spacing;
			// Unique key: Top left corner of shape, snapped to grid
			Vector2i shape_pos = _snap_to_grid(v3v2i(shape_center) - shape_offset);
			if (v3v2i(shape_center).distance_squared_to(snapped_pos) <= radius_sqr) {
				// Get index into shape array
				Vector2i grid_loc = (shape_pos - grid_corner) / _shape_size;
				int idx = grid_loc.y * grid_width + grid_loc.x;
				if (idx >= 0 && idx < grid.size()) {
					grid_ptr[idx] = i;
					_shape_set_disabled(i, false);
					LOG(EXTREME, "Shape ", i, ": shape_center: ", shape_center, ", shape_pos: ", shape_pos, ", grid_loc: ",
							grid_loc, ", index: ", idx, " active");
					continue;
				}
			}

			inactive_shape_ids.push_back(i);
			_shape_set_disabled(i, true);
			LOG(EXTREME, "Shape ", i, ": shape_center: ", shape_center, ", shape_pos: ", shape_pos,
					" out of bounds, marking inactive");
		}
		LOG(EXTREME, "_inactive_shapes size: ", inactive_shape_ids.size());

		LOG(EXTREME, "---- 3. Review grid cells in area ----");
		// If cell is full, skip
		// Else assign shape and form it

		for (int i = 0; i < grid.size(); i++) {
			Vector2i grid_loc(i % grid_width, i / grid_width);
			if (!p_rebuild && grid[i] >= 0) {
				LOG(EXTREME, "grid[", i, ":", grid_loc, "] already active, skipping");
				continue;
			}

			// Unique key: Top left corner of shape, snapped to grid
			Vector2i shape_pos = grid_corner + grid_loc * _shape_size;
			Vector2i shape_center = shape_pos + shape_offset;
			if (shape_center.distance_squared_to(snapped_pos) > radius_sqr) {
				LOG(EXTREME, "grid[", i, ":", grid_loc, "] shape_pos : ", shape_pos, " out of circle, skipping");
				continue;
			}
			if (inactive_shape_ids.is_empty()) {
				LOG(ERROR, "No more unused shapes! Aborting!");
				break;
			}
			Dictionary shape_data = _get_shape_data(shape_pos, _shape_size);
			if (shape_data.is_empty()) {
				LOG(EXTREME, "grid[", i, ":", grid_loc, "] shape_pos : ", shape_pos, " No region found");
				continue;
			}
			int shape_id = inactive_shape_ids.pop_back();
			Transform3D xform = shape_data["xform"];
			LOG(EXTREME, "grid[", i, ":", grid_loc, "] shape_pos : ", shape_pos, " act ", v3v2i(xform.origin) - shape_offset, " placing shape id ", shape_id);
			xform.scale(Vector3(spacing, 1.f, spacing));
			_shape_set_transform(shape_id, xform);
			_shape_set_disabled(shape_id, false);
			_shape_set_data(shape_id, shape_data);
		}
		_last_snapped_pos = snapped_pos;
		LOG(EXTREME, "Setting _last_snapped_pos: ", _last_snapped_pos);
		LOG(EXTREME, "inactive_shape_ids size: ", inactive_shape_ids.size());
		LOG(EXTREME, "Terrain collision update time: ", Time::get_singleton()->get_ticks_usec() - time, " us");
	} else {
		// Full collision
		int shape_count = _terrain->get_data()->get_region_count();
		int region_size = _terrain->get_region_size();
		TypedArray<Vector2i> region_locs = _terrain->get_data()->get_region_locations();
		for (int i = 0; i < region_locs.size(); i++) {
			Vector2i region_loc = region_locs[i];
			if (p_region_loc != V2I_MAX && region_loc != p_region_loc) {
				continue;
			}
			Vector2i shape_pos = region_loc * region_size;
			Dictionary shape_data = _get_shape_data(shape_pos, region_size);
			if (shape_data.is_empty()) {
				LOG(ERROR, "Can't get shape data for ", region_loc);
				continue;
			}
			Transform3D xform = shape_data["xform"];
			xform.scale(Vector3(spacing, 1.f, spacing));
			_shape_set_transform(i, xform);
			_shape_set_disabled(i, false);
			_shape_set_data(i, shape_data);
		}
		LOG(EXTREME, "Terrain collision update time: ", Time::get_singleton()->get_ticks_usec() - time, " us");
	}
}

void Terrain3DCollision::destroy() {
	_initialized = false;
	_last_snapped_pos = V2I_MAX;

	// Physics Server
	if (_static_body_rid.is_valid()) {
		// Shape IDs change as they are freed, so it's not safe to iterate over them while freeing.
		while (PS->body_get_shape_count(_static_body_rid) > 0) {
			RID rid = PS->body_get_shape(_static_body_rid, 0);
			LOG(DEBUG, "Freeing CollisionShape RID ", rid);
			PS->free_rid(rid);
		}

		LOG(DEBUG, "Freeing StaticBody RID");
		PS->free_rid(_static_body_rid);
		_static_body_rid = RID();
	}

	// Scene Tree
	for (int i = 0; i < _shapes.size(); i++) {
		CollisionShape3D *shape = _shapes[i];
		LOG(DEBUG, "Freeing CollisionShape3D ", i, " ", shape->get_name());
		remove_from_tree(shape);
		memdelete_safely(shape);
	}
	_shapes.clear();
	if (_static_body) {
		LOG(DEBUG, "Freeing StaticBody3D");
		remove_from_tree(_static_body);
		memdelete_safely(_static_body);
	}
	destroy_instance_collision();
}

void Terrain3DCollision::set_mode(const CollisionMode p_mode) {
	SET_IF_DIFF(_mode, p_mode);
	LOG(INFO, "Setting collision mode: ", p_mode);
	if (is_enabled()) {
		build();
	} else {
		destroy();
	}
}

void Terrain3DCollision::set_instance_collision_mode(const InstanceCollisionMode p_mode) {
	SET_IF_DIFF(_instance_collision_mode, p_mode);
	LOG(INFO, "Setting instance collision mode: ", p_mode);
	destroy_instance_collision();
}

void Terrain3DCollision::set_instance_collision_radius(const real_t p_radius) {
	real_t radius = CLAMP(p_radius, 16.f, 256.f);
	SET_IF_DIFF(_instance_collision_radius, radius);
	LOG(INFO, "Setting instance collision radius: ", radius);
	if (is_instance_collision_enabled()) {
		set_instance_collision_dirty();
	}
}

void Terrain3DCollision::set_shape_size(const uint16_t p_size) {
	uint16_t size = CLAMP(p_size, 8, 64);
	size = int_round_mult(size, uint16_t(8));
	SET_IF_DIFF(_shape_size, size);
	LOG(INFO, "Setting collision dynamic shape size: ", _shape_size);
	// Ensure size:radius always results in at least one valid shape
	if (_shape_size > _radius - 8) {
		set_radius(_shape_size + 16);
	} else if (is_dynamic_mode()) {
		build();
	}
}

void Terrain3DCollision::set_radius(const uint16_t p_radius) {
	uint16_t radius = CLAMP(p_radius, 16, 256);
	radius = int_ceil_pow2(radius, uint16_t(16));
	SET_IF_DIFF(_radius, radius);
	LOG(INFO, "Setting collision dynamic radius: ", _radius);
	// Ensure size:radius always results in at least one valid shape
	if (_radius < _shape_size + 8) {
		set_shape_size(_radius - 8);
	} else if (_shape_size < 16 && _radius > 128) {
		set_shape_size(16);
	} else if (is_dynamic_mode()) {
		build();
	}
}

void Terrain3DCollision::set_layer(const uint32_t p_layers) {
	SET_IF_DIFF(_layer, p_layers);
	LOG(INFO, "Setting collision layers: ", p_layers);
	if (is_editor_mode()) {
		if (_static_body) {
			_static_body->set_collision_layer(_layer);
		}
	} else {
		if (_static_body_rid.is_valid()) {
			PS->body_set_collision_layer(_static_body_rid, _layer);
		}
	}
}

void Terrain3DCollision::set_mask(const uint32_t p_mask) {
	SET_IF_DIFF(_mask, p_mask);
	LOG(INFO, "Setting collision mask: ", p_mask);
	if (is_editor_mode()) {
		if (_static_body) {
			_static_body->set_collision_mask(_mask);
		}
	} else {
		if (_static_body_rid.is_valid()) {
			PS->body_set_collision_mask(_static_body_rid, _mask);
		}
	}
}

void Terrain3DCollision::set_priority(const real_t p_priority) {
	SET_IF_DIFF(_priority, p_priority);
	LOG(INFO, "Setting collision priority: ", p_priority);
	if (is_editor_mode()) {
		if (_static_body) {
			_static_body->set_collision_priority(_priority);
		}
	} else {
		if (_static_body_rid.is_valid()) {
			PS->body_set_collision_priority(_static_body_rid, _priority);
		}
	}
}

void Terrain3DCollision::set_physics_material(const Ref<PhysicsMaterial> &p_mat) {
	if (_physics_material == p_mat) {
		return;
	}
	if (_physics_material.is_valid()) {
		if (_physics_material->is_connected("changed", callable_mp(this, &Terrain3DCollision::_reload_physics_material))) {
			LOG(DEBUG, "Disconnecting _physics_material::changed signal to _reload_physics_material()");
			_physics_material->disconnect("changed", callable_mp(this, &Terrain3DCollision::_reload_physics_material));
		}
	}
	_physics_material = p_mat;
	LOG(INFO, "Setting physics material: ", p_mat);
	if (_physics_material.is_valid()) {
		LOG(DEBUG, "Connecting _physics_material::changed signal to _reload_physics_material()");
		_physics_material->connect("changed", callable_mp(this, &Terrain3DCollision::_reload_physics_material));
	}
	_reload_physics_material();
}

RID Terrain3DCollision::get_rid() const {
	if (!is_editor_mode()) {
		return _static_body_rid;
	} else {
		if (_static_body) {
			return _static_body->get_rid();
		}
	}
	return RID();
}

///////////////////////////
// Protected Functions
///////////////////////////

void Terrain3DCollision::_bind_methods() {
	BIND_ENUM_CONSTANT(CollisionMode::DISABLED);
	BIND_ENUM_CONSTANT(CollisionMode::DYNAMIC_GAME);
	BIND_ENUM_CONSTANT(CollisionMode::DYNAMIC_EDITOR);
	BIND_ENUM_CONSTANT(CollisionMode::FULL_GAME);
	BIND_ENUM_CONSTANT(CollisionMode::FULL_EDITOR);

	BIND_ENUM_CONSTANT(InstanceCollisionMode::INSTANCE_COLLISION_DISABLED);
	BIND_ENUM_CONSTANT(InstanceCollisionMode::INSTANCE_COLLISION_DYNAMIC_GAME);
	BIND_ENUM_CONSTANT(InstanceCollisionMode::INSTANCE_COLLISION_DYNAMIC_EDITOR);

	ClassDB::bind_method(D_METHOD("build"), &Terrain3DCollision::build);
	ClassDB::bind_method(D_METHOD("update", "region_location", "rebuild"), &Terrain3DCollision::update, DEFVAL(V2I_MAX), DEFVAL(false));
	ClassDB::bind_method(D_METHOD("destroy"), &Terrain3DCollision::destroy);
	ClassDB::bind_method(D_METHOD("set_mode", "mode"), &Terrain3DCollision::set_mode);
	ClassDB::bind_method(D_METHOD("get_mode"), &Terrain3DCollision::get_mode);
	ClassDB::bind_method(D_METHOD("is_enabled"), &Terrain3DCollision::is_enabled);
	ClassDB::bind_method(D_METHOD("is_editor_mode"), &Terrain3DCollision::is_editor_mode);
	ClassDB::bind_method(D_METHOD("is_dynamic_mode"), &Terrain3DCollision::is_dynamic_mode);

	ClassDB::bind_method(D_METHOD("update_instance_collision"), &Terrain3DCollision::update_instance_collision);
	ClassDB::bind_method(D_METHOD("destroy_instance_collision"), &Terrain3DCollision::destroy_instance_collision);
	ClassDB::bind_method(D_METHOD("set_instance_collision_mode", "mode"), &Terrain3DCollision::set_instance_collision_mode);
	ClassDB::bind_method(D_METHOD("get_instance_collision_mode"), &Terrain3DCollision::get_instance_collision_mode);
	ClassDB::bind_method(D_METHOD("is_instance_collision_enabled"), &Terrain3DCollision::is_instance_collision_enabled);
	ClassDB::bind_method(D_METHOD("is_instance_collision_editor_mode"), &Terrain3DCollision::is_instance_collision_editor_mode);
	ClassDB::bind_method(D_METHOD("is_instance_collision_dynamic_mode"), &Terrain3DCollision::is_instance_collision_dynamic_mode);
	ClassDB::bind_method(D_METHOD("set_instance_collision_radius", "radius"), &Terrain3DCollision::set_instance_collision_radius);
	ClassDB::bind_method(D_METHOD("get_instance_collision_radius"), &Terrain3DCollision::get_instance_collision_radius);

	ClassDB::bind_method(D_METHOD("set_shape_size", "size"), &Terrain3DCollision::set_shape_size);
	ClassDB::bind_method(D_METHOD("get_shape_size"), &Terrain3DCollision::get_shape_size);
	ClassDB::bind_method(D_METHOD("set_radius", "radius"), &Terrain3DCollision::set_radius);
	ClassDB::bind_method(D_METHOD("get_radius"), &Terrain3DCollision::get_radius);
	ClassDB::bind_method(D_METHOD("set_layer", "layers"), &Terrain3DCollision::set_layer);
	ClassDB::bind_method(D_METHOD("get_layer"), &Terrain3DCollision::get_layer);
	ClassDB::bind_method(D_METHOD("set_mask", "mask"), &Terrain3DCollision::set_mask);
	ClassDB::bind_method(D_METHOD("get_mask"), &Terrain3DCollision::get_mask);
	ClassDB::bind_method(D_METHOD("set_priority", "priority"), &Terrain3DCollision::set_priority);
	ClassDB::bind_method(D_METHOD("get_priority"), &Terrain3DCollision::get_priority);
	ClassDB::bind_method(D_METHOD("set_physics_material", "material"), &Terrain3DCollision::set_physics_material);
	ClassDB::bind_method(D_METHOD("get_physics_material"), &Terrain3DCollision::get_physics_material);
	ClassDB::bind_method(D_METHOD("get_rid"), &Terrain3DCollision::get_rid);

	ADD_PROPERTY(PropertyInfo(Variant::INT, "mode", PROPERTY_HINT_ENUM, "Disabled,Dynamic / Game,Dynamic / Editor,Full / Game,Full / Editor"), "set_mode", "get_mode");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "shape_size", PROPERTY_HINT_RANGE, "8,64,8"), "set_shape_size", "get_shape_size");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "radius", PROPERTY_HINT_RANGE, "16,256,16"), "set_radius", "get_radius");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "layer", PROPERTY_HINT_LAYERS_3D_PHYSICS), "set_layer", "get_layer");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "mask", PROPERTY_HINT_LAYERS_3D_PHYSICS), "set_mask", "get_mask");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "priority", PROPERTY_HINT_RANGE, "0.1,256,.1"), "set_priority", "get_priority");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "physics_material", PROPERTY_HINT_RESOURCE_TYPE, "PhysicsMaterial"), "set_physics_material", "get_physics_material");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "instance_collision_mode", PROPERTY_HINT_ENUM, "Disabled,Dynamic / Game,Dynamic / Editor"), "set_instance_collision_mode", "get_instance_collision_mode");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "instance_collision_radius", PROPERTY_HINT_RANGE, "1.,256.,1."), "set_instance_collision_radius", "get_instance_collision_radius");
}
