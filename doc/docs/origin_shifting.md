Origin Shifting
=================

Standard builds of Godot store positions as 32-bit floats, which lose precision as you move away from the world origin. Around 10k-40k meters out, movement, physics, and rendering become jittery. One solution is to build Godot with [double precision](double_precision.md). Another is origin shifting, also known as a floating origin or world rebasing: when the player gets too far from the origin, move the player and everything else back towards it.

`Terrain3D.shift_origin()` moves the terrain as part of this. Region data, region locations, and files on disk don't change, only where the terrain is placed in the world. It doesn't rebuild the terrain, so it is fast enough to call during gameplay.

## How to Use It

Call `shift_origin()` with how far you want everything to move. The terrain can only move by whole regions, so the amount is rounded to the nearest multiple of `region_size * vertex_spacing` on X and Z. Y is ignored. It returns the shift it applied, which you must then add to the position of everything else.

```gdscript
@export var terrain: Terrain3D
@export var player: Node3D
@export var world: Node3D # Parent of everything else that needs to move

const MAX_DISTANCE: float = 4096.0

func _physics_process(_delta: float) -> void:
	var pos: Vector3 = player.global_position
	if maxf(absf(pos.x), absf(pos.z)) > MAX_DISTANCE:
		var shift: Vector3 = terrain.shift_origin(-pos)
		player.global_position += shift
		for node: Node3D in world.get_children():
			node.global_position += shift
```

Move everything in the same frame. `MAX_DISTANCE` should be larger than one region.

The `origin_shifted` signal is emitted with the shift applied, which is useful for nodes that manage their own position.

## Converting Positions

All functions that take or return a global position, such as `Terrain3DData.get_height()`, expect current global positions. Region locations always refer to the data, so don't change.

`Terrain3D.get_origin_shift()` returns the sum of all shifts. Use it to convert to positions that don't change, e.g. for save files or multiplayer.

```gdscript
var saved_position: Vector3 = player.global_position - terrain.get_origin_shift()
player.global_position = saved_position + terrain.get_origin_shift()
```

## Limitations

* It only works in a running game, not in the editor.
* The maximum terrain size is still 32 x 32 regions.
* Navigation meshes, baked meshes, and occluders made from the terrain are separate objects. You need to move them.
* If you use a customized override shader made with an earlier version, add `_origin_offset` to it. Search for it in the generated shader or in `extras/shaders/minimum.gdshader` to see where it is used. For a customized ocean shader, look for `_origin_position` in `ocean_shader.gdshader`.
