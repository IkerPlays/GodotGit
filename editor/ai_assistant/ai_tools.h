/**************************************************************************/
/*  ai_tools.h                                                            */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             GODOT ENGINE                               */
/*                        https://godotengine.org                         */
/**************************************************************************/
/* Copyright (c) 2014-present Godot Engine contributors (see AUTHORS.md). */
/* Copyright (c) 2007-2014 Juan Linietsky, Ariel Manzur.                  */
/*                                                                        */
/* Permission is hereby granted, free of charge, to any person obtaining  */
/* a copy of this software and associated documentation files (the        */
/* "Software"), to deal in the Software without restriction, including    */
/* without limitation the rights to use, copy, modify, merge, publish,    */
/* distribute, sublicense, and/or sell copies of the Software, and to     */
/* permit persons to whom the Software is furnished to do so, subject to  */
/* the following conditions:                                              */
/*                                                                        */
/* The above copyright notice and this permission notice shall be         */
/* included in all copies or substantial portions of the Software.        */
/*                                                                        */
/* THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,        */
/* EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF     */
/* MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. */
/* IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY   */
/* CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,   */
/* TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE      */
/* SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.                 */
/**************************************************************************/

#pragma once

#include "editor/ai_assistant/ai_types.h"

// The functions the model can call to look at and change the project. Every path is confined to res://
// (no "..", no absolute paths, never the hidden internal folders) and every change keeps a backup so the
// user can undo it.
class AITools {
public:
	struct Result {
		String text;
		bool is_error = false;
		Array changes; // [{kind: "file", path, existed, backup} | {kind: "setting", name, existed, old}]
	};

	static Array get_tool_definitions();
	static bool is_mutating(const String &p_tool);
	// One-line, human readable description of a call, for the UI.
	static String describe_call(const AIToolCall &p_call);
	// Longer preview of what a mutating call is about to do (shown when approval is required).
	static String preview_call(const AIToolCall &p_call);

	static Result execute(const AIToolCall &p_call, const String &p_chat_id);
	// Restores what `p_changes` recorded, newest first. Returns the restored paths in r_paths.
	static String undo_changes(const Array &p_changes, Vector<String> &r_paths);

	// Rescans the filesystem and reloads the affected open scenes and scripts.
	static void refresh_editor(const Vector<String> &p_paths);

private:
	static bool _normalize_path(const String &p_input, String &r_path, String &r_error, bool p_for_write = false);
	static bool _is_binary(const Vector<uint8_t> &p_bytes);
	static String _backup_file(const String &p_path, const String &p_chat_id, Array &r_changes);
	static bool _check_writable(const String &p_path, String &r_error);

	static Result _list_files(const Dictionary &p_args);
	static Result _read_file(const Dictionary &p_args);
	static Result _search_files(const Dictionary &p_args);
	static Result _write_file(const Dictionary &p_args, const String &p_chat_id);
	static Result _edit_file(const Dictionary &p_args, const String &p_chat_id);
	static Result _delete_file(const Dictionary &p_args, const String &p_chat_id);
	static Result _move_file(const Dictionary &p_args, const String &p_chat_id);
	static Result _validate_script(const Dictionary &p_args);
	static Result _validate_project();
	static Result _get_scene_tree(const Dictionary &p_args);
	static Result _get_output(const Dictionary &p_args);
	static Result _get_project_info();
	static Result _set_project_setting(const Dictionary &p_args);
};
