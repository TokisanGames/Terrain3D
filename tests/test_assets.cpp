// Copyright © 2023-2026 Cory Petkovsek, Roope Palmroos, and Contributors.

#include "terrain_3d.h"
#include "terrain_3d_assets.h"
#include "terrain_3d_material.h"
#include "terrain_3d_mesh_asset.h"
#include "terrain_3d_texture_asset.h"
#include "tests.h"

using namespace Terrain3DTests;

// Tests the asset lists keep ids and slots consistent, and asset settings are clamped

namespace {

Ref<Terrain3DTextureAsset> make_texture(const String &p_name) {
	Ref<Terrain3DTextureAsset> texture;
	texture.instantiate();
	texture->set_name(p_name);
	return texture;
}

// Every asset's id matches its slot
bool ids_match(const Ref<Terrain3DAssets> &p_assets) {
	const TypedArray<Terrain3DTextureAsset> list = p_assets->get_texture_list();
	for (int i = 0; i < list.size(); i++) {
		Ref<Terrain3DTextureAsset> texture = list[i];
		if (texture.is_null() || texture->get_id() != i) {
			return false;
		}
	}
	return true;
}

void test_texture_list(Terrain3D *p_terrain) {
	Ref<Terrain3DAssets> assets = p_terrain->get_assets();
	Ref<Terrain3DTextureAsset> a = make_texture("a"), b = make_texture("b"), c = make_texture("c");
	assets->set_texture_asset(0, a);
	assets->set_texture_asset(1, b);
	assets->set_texture_asset(10, c); // Past the end is appended
	EXPECT_EQ(assets->get_texture_count(), 3);
	EXPECT_TRUE(assets->get_texture_asset(2) == c);
	EXPECT_TRUE(ids_match(assets));

	// Changing an asset's id swaps it with the asset in that slot
	c->set_id(0);
	EXPECT_TRUE(assets->get_texture_asset(0) == c && assets->get_texture_asset(2) == a);
	EXPECT_TRUE(ids_match(assets));
	b->set_id(-5); // Clamped to the first slot
	EXPECT_TRUE(assets->get_texture_asset(0) == b && assets->get_texture_asset(1) == c);
	EXPECT_TRUE(ids_match(assets));
	a->set_id(100); // Clamped to the last slot, where it already is
	EXPECT_TRUE(assets->get_texture_asset(2) == a);
	EXPECT_TRUE(ids_match(assets));

	// Loading a list with duplicate and invalid ids gives each asset a unique slot
	Ref<Terrain3DTextureAsset> d = make_texture("d"), e = make_texture("e");
	TypedArray<Terrain3DTextureAsset> list;
	list.push_back(d);
	list.push_back(e);
	d->set_id(1);
	e->set_id(1);
	assets->set_texture_list(list);
	EXPECT_EQ(assets->get_texture_count(), 2);
	EXPECT_TRUE(ids_match(assets));

	// Invalid ids and nulls
	{
		Terrain3DTests::ExpectErrors expect_errors;
		assets->set_texture_asset(-1, make_texture("x"));
		assets->set_texture_asset(Terrain3DAssets::MAX_TEXTURES, make_texture("x"));
	}
	EXPECT_EQ(assets->get_texture_count(), 2);
	EXPECT_TRUE(assets->get_texture_asset(-1).is_null());
	EXPECT_TRUE(assets->get_texture_asset(1000).is_null());
	assets->set_texture_asset(1, Ref<Terrain3DTextureAsset>()); // Removes the last
	EXPECT_EQ(assets->get_texture_count(), 1);
	assets->set_texture_asset(20, Ref<Terrain3DTextureAsset>()); // Nothing to remove
	EXPECT_EQ(assets->get_texture_count(), 1);
	EXPECT_TRUE(ids_match(assets));

	// The shader arrays have an entry for each texture
	EXPECT_EQ(assets->get_texture_colors().size(), assets->get_texture_count());
	assets->clear_textures(true);
	EXPECT_EQ(assets->get_texture_count(), 0);
}

void test_texture_settings() {
	Ref<Terrain3DTextureAsset> texture = make_texture("t");
	texture->set_uv_scale(0.f);
	EXPECT_EQ(texture->get_uv_scale(), .001f);
	texture->set_uv_scale(1e9f);
	EXPECT_EQ(texture->get_uv_scale(), 100.f);
	texture->set_roughness(-5.f);
	EXPECT_EQ(texture->get_roughness(), -1.f);
	texture->set_normal_depth(5.f);
	EXPECT_EQ(texture->get_normal_depth(), 2.f);

	// Textures must be the same size and format to fit in a texture array
	texture->set_albedo_texture(Ref<Texture2D>());
	EXPECT_TRUE(texture->get_albedo_texture().is_null());
}

void test_mesh_settings() {
	Ref<Terrain3DMeshAsset> mesh;
	mesh.instantiate();
	mesh->set_generated_type(Terrain3DMeshAsset::TYPE_TEXTURE_CARD);
	mesh->set_height_offset(1000.f);
	EXPECT_EQ(mesh->get_height_offset(), 50.f);
	mesh->set_density(0.f);
	EXPECT_EQ(mesh->get_density(), .01f);
	mesh->set_generated_faces(10);
	EXPECT_EQ(mesh->get_generated_faces(), 3);
	mesh->set_last_lod(5); // A generated mesh has one lod
	EXPECT_EQ(mesh->get_last_lod(), 0);
	mesh->set_lod_range(0, -10.f);
	EXPECT_EQ(mesh->get_lod_range(0), 0.f);
	{
		Terrain3DTests::ExpectErrors expect_errors;
		mesh->set_lod_range(-1, 10.f);
		mesh->set_lod_range(Terrain3DMeshAsset::MAX_LOD_COUNT, 10.f);
	}
	EXPECT_EQ(mesh->get_lod_range(Terrain3DMeshAsset::MAX_LOD_COUNT), -1.f);
}

// Materials and assets can outlive their terrain, eg. in a cached scene. They must not keep a pointer to
// it, or the next terrain to use them crashes.
void test_outliving_terrain(Terrain3D *p_terrain) {
	Terrain3D *terrain = create_test_terrain(p_terrain);
	const Ref<Terrain3DMaterial> material = terrain->get_material();
	const Ref<Terrain3DAssets> assets = terrain->get_assets();
	EXPECT_TRUE(material->is_initialized() && assets->is_initialized());

	// Terrain freed while in the tree, as with free() in a script
	memdelete(terrain);
	EXPECT_FALSE(material->is_initialized());
	EXPECT_FALSE(assets->is_initialized());

	// Replaced by others
	terrain = create_test_terrain(p_terrain);
	terrain->set_material(material);
	terrain->set_assets(assets);
	terrain->set_material(Ref<Terrain3DMaterial>());
	terrain->set_assets(Ref<Terrain3DAssets>());
	EXPECT_FALSE(material->is_initialized());
	EXPECT_FALSE(assets->is_initialized());

	// Shared by two terrains, and the one they don't point to is freed
	terrain->set_material(material);
	terrain->set_assets(assets);
	Terrain3D *other = create_test_terrain(p_terrain);
	other->set_material(material);
	other->set_assets(assets);
	free_test_terrain(terrain);
	EXPECT_TRUE(material->is_initialized());
	EXPECT_TRUE(assets->is_initialized());
	free_test_terrain(other);
}

} // namespace

void test_assets(Terrain3D *p_terrain) {
	Terrain3D *terrain = create_test_terrain(p_terrain);
	test_texture_list(terrain);
	test_texture_settings();
	test_mesh_settings();
	free_test_terrain(terrain);
	test_outliving_terrain(p_terrain);
}
