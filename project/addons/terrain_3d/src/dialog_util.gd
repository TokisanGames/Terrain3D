# Copyright © 2023-2026 Cory Petkovsek, Roope Palmroos, and Contributors.
# Dialog helpers for Terrain3D
@tool
extends RefCounted


## Hides and frees a dialog. Use this instead of queue_free(). The editor moves its progress dialog into the
## window in front, eg. while scanning files, and leaves it there. If freed along with our dialog, the editor
## crashes the next time it shows progress, such as when saving the scene.
static func free_dialog(p_dialog: Window) -> void:
	if not is_instance_valid(p_dialog) or p_dialog.is_queued_for_deletion():
		return
	p_dialog.hide()
	for node: Node in p_dialog.find_children("*", "ProgressDialog", true, false):
		node.get_parent().remove_child(node)
		EditorInterface.get_base_control().add_child(node)
	p_dialog.queue_free()
