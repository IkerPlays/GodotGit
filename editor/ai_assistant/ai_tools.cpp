/**************************************************************************/
/*  ai_tools.cpp                                                          */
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

#include "ai_tools.h"

#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/io/resource_loader.h"
#include "core/object/editor_language.h"
#include "core/object/script_language.h"
#include "core/os/time.h"
#include "core/variant/variant_utility.h"
#include "editor/ai_assistant/ai_store.h"
#include "editor/editor_interface.h"
#include "editor/editor_log.h"
#include "editor/editor_node.h"
#include "editor/file_system/editor_file_system.h"
#include "editor/script/script_editor_plugin.h"
#include "scene/resources/packed_scene.h"

static const int64_t MAX_READ_CHARS = 100000;
static const int64_t MAX_WRITE_BYTES = 4 * 1024 * 1024;
static const int MAX_LIST_ENTRIES = 500;
static const int MAX_SEARCH_RESULTS = 120;

// Folders the model can never see or touch.
static const char *PROTECTED_DIRS[] = { ".git", ".godot", ".godotgit", ".godot_ai", ".import", ".mono", nullptr };
// Files it can read but not overwrite directly (the editor owns them).
static const char *READ_ONLY_FILES[] = { "project.godot", ".godot_github.cfg", nullptr };
static const char *TEXT_EXTENSIONS[] = { "gd", "tscn", "tres", "cfg", "md", "txt", "json", "shader", "gdshader", "gdshaderinc", "csv", "ini", "xml", "html", "css", "js", "cs", "yml", "yaml", "toml", "import", "svg", "po", "glsl", nullptr };

static int _counter = 0;

// ------------------------------------------------------------------- Helpers

static Dictionary _prop(const String &p_type, const String &p_description) {
	Dictionary d;
	d["type"] = p_type;
	d["description"] = p_description;
	return d;
}

static Dictionary _tool(const String &p_name, const String &p_description, const Dictionary &p_properties, const Array &p_required) {
	Dictionary params;
	params["type"] = "object";
	params["properties"] = p_properties;
	if (!p_required.is_empty()) {
		params["required"] = p_required;
	}
	Dictionary t;
	t["name"] = p_name;
	t["description"] = p_description;
	t["parameters"] = params;
	return t;
}

static AITools::Result _error(const String &p_message) {
	AITools::Result r;
	r.is_error = true;
	r.text = p_message;
	return r;
}

static AITools::Result _ok(const String &p_message) {
	AITools::Result r;
	r.text = p_message;
	return r;
}

static bool _is_protected_segment(const String &p_segment) {
	for (int i = 0; PROTECTED_DIRS[i]; i++) {
		if (p_segment == PROTECTED_DIRS[i]) {
			return true;
		}
	}
	return false;
}

static bool _is_text_extension(const String &p_file) {
	const String ext = p_file.get_extension().to_lower();
	for (int i = 0; TEXT_EXTENSIONS[i]; i++) {
		if (ext == TEXT_EXTENSIONS[i]) {
			return true;
		}
	}
	return false;
}

// Accepts "res://a/b", "a/b" or "/a/b" and returns the clean "res://a/b".
bool AITools::_normalize_path(const String &p_input, String &r_path, String &r_error, bool p_for_write) {
	String p = p_input.strip_edges().replace("\\", "/");
	if (p.begins_with("res://")) {
		p = p.trim_prefix("res://");
	} else if (p.contains("://") || p.contains(":")) {
		r_error = TTR("Only paths inside the project (res://) are allowed.");
		return false;
	}
	while (p.begins_with("/")) {
		p = p.trim_prefix("/");
	}
	p = p.simplify_path();
	while (p.ends_with("/")) {
		p = p.trim_suffix("/");
	}
	if (p == ".") {
		p = String();
	}
	if (p.begins_with("../") || p == ".." || p.contains("/../")) {
		r_error = TTR("Paths cannot leave the project folder.");
		return false;
	}
	const PackedStringArray parts = p.split("/", false);
	for (const String &part : parts) {
		if (_is_protected_segment(part)) {
			r_error = vformat(TTR("'%s' is an internal folder and is not accessible."), part);
			return false;
		}
	}
	if (p_for_write) {
		if (p.is_empty()) {
			r_error = TTR("A file path is required.");
			return false;
		}
		for (int i = 0; READ_ONLY_FILES[i]; i++) {
			if (p == READ_ONLY_FILES[i]) {
				r_error = p == "project.godot" ? TTR("project.godot is managed by the editor: use set_project_setting to change project settings.") : vformat(TTR("%s is managed by the editor and cannot be modified."), p);
				return false;
			}
		}
	}
	r_path = String("res://") + p;
	return true;
}

bool AITools::_is_binary(const Vector<uint8_t> &p_bytes) {
	const int n = MIN(p_bytes.size(), 8000);
	for (int i = 0; i < n; i++) {
		if (p_bytes[i] == 0) {
			return true;
		}
	}
	return false;
}

// The model must not overwrite an open scene that has unsaved edits in the editor.
bool AITools::_check_writable(const String &p_path, String &r_error) {
	EditorInterface *ei = EditorInterface::get_singleton();
	if (ei && ei->get_unsaved_scenes().has(p_path)) {
		r_error = vformat(TTR("%s is open in the editor with unsaved changes. Ask the user to save or close it first."), p_path);
		return false;
	}
	return true;
}

// Saves the current content of `p_path` (if any) and records the change for undo.
String AITools::_backup_file(const String &p_path, const String &p_chat_id, Array &r_changes) {
	Dictionary change;
	change["kind"] = "file";
	change["path"] = p_path;
	const bool existed = FileAccess::exists(p_path);
	change["existed"] = existed;
	if (existed) {
		AIStore::ensure_data_dir();
		const String dir = AIStore::backups_dir().path_join(p_chat_id.is_empty() ? "misc" : p_chat_id);
		DirAccess::make_dir_recursive_absolute(dir);
		const String name = vformat("%d_%d_%s", (int64_t)(Time::get_singleton()->get_unix_time_from_system() * 1000), ++_counter, p_path.trim_prefix("res://").replace("/", "__"));
		const String backup = dir.path_join(name);
		const Vector<uint8_t> bytes = FileAccess::get_file_as_bytes(p_path);
		Ref<FileAccess> f = FileAccess::open(backup, FileAccess::WRITE);
		if (f.is_null()) {
			return TTR("Could not create a backup of the file; nothing was changed.");
		}
		if (bytes.size() > 0) {
			f->store_buffer(bytes.ptr(), bytes.size());
		}
		change["backup"] = backup;
	}
	r_changes.push_back(change);
	return String();
}

// ----------------------------------------------------------------- Definitions

Array AITools::get_tool_definitions() {
	Array tools;
	{
		Dictionary p;
		p["path"] = _prop("string", "Folder to list, e.g. \"res://\" or \"scenes/\". Defaults to the project root.");
		p["recursive"] = _prop("boolean", "List subfolders too (default false).");
		tools.push_back(_tool("list_files", "List the files and folders of the Godot project. Use it to explore the project structure.", p, Array()));
	}
	{
		Dictionary p;
		p["path"] = _prop("string", "File path, e.g. \"scripts/player.gd\".");
		p["start_line"] = _prop("integer", "First line to return (1-based). Optional.");
		p["end_line"] = _prop("integer", "Last line to return (inclusive). Optional.");
		Array req;
		req.push_back("path");
		tools.push_back(_tool("read_file", "Read a text file of the project (scripts, scenes .tscn, resources .tres, configs...). Always read a file before editing it.", p, req));
	}
	{
		Dictionary p;
		p["query"] = _prop("string", "Text to look for.");
		p["path"] = _prop("string", "Folder to search in. Defaults to the whole project.");
		p["case_sensitive"] = _prop("boolean", "Default false.");
		Array req;
		req.push_back("query");
		tools.push_back(_tool("search_files", "Search text in the project's text files. Returns matching lines as path:line: text.", p, req));
	}
	{
		Dictionary p;
		p["path"] = _prop("string", "File path to create or overwrite, e.g. \"scripts/enemy.gd\". Missing folders are created.");
		p["content"] = _prop("string", "The complete new content of the file.");
		Array req;
		req.push_back("path");
		req.push_back("content");
		tools.push_back(_tool("write_file", "Create a new file or completely replace an existing one. For small changes to an existing file prefer edit_file. Scenes use Godot's text format (.tscn).", p, req));
	}
	{
		Dictionary p;
		p["path"] = _prop("string", "File to modify.");
		p["old_text"] = _prop("string", "Exact text to replace, including whitespace. It must appear exactly once unless replace_all is true.");
		p["new_text"] = _prop("string", "The replacement text.");
		p["replace_all"] = _prop("boolean", "Replace every occurrence (default false).");
		Array req;
		req.push_back("path");
		req.push_back("old_text");
		req.push_back("new_text");
		tools.push_back(_tool("edit_file", "Replace text in an existing file. Read the file first and copy old_text exactly.", p, req));
	}
	{
		Dictionary p;
		p["path"] = _prop("string", "File to delete.");
		Array req;
		req.push_back("path");
		tools.push_back(_tool("delete_file", "Delete a file of the project (the user can undo it).", p, req));
	}
	{
		Dictionary p;
		p["from"] = _prop("string", "Current path.");
		p["to"] = _prop("string", "New path.");
		Array req;
		req.push_back("from");
		req.push_back("to");
		tools.push_back(_tool("move_file", "Move or rename a file of the project.", p, req));
	}
	{
		Dictionary p;
		p["path"] = _prop("string", "Path of a .gd script.");
		Array req;
		req.push_back("path");
		tools.push_back(_tool("validate_script", "Check a GDScript file for syntax and type errors using Godot's own parser. Run it after writing or editing scripts.", p, req));
	}
	{
		Dictionary p;
		p["path"] = _prop("string", "Path of a .tscn scene.");
		Array req;
		req.push_back("path");
		tools.push_back(_tool("get_scene_tree", "Show the node tree of a scene (node names, types and instanced scenes) without reading the whole .tscn file.", p, req));
	}
	tools.push_back(_tool("validate_project", "Check every GDScript file of the project (except addons) with Godot's own parser and list all the errors. Use it to find and fix what is broken, e.g. when the user says the project has errors.", Dictionary(), Array()));
	{
		Dictionary props;
		Dictionary lines_prop;
		lines_prop["type"] = "integer";
		lines_prop["description"] = "How many of the latest lines to return (default 80, max 300).";
		props["lines"] = lines_prop;
		Dictionary problems_prop;
		problems_prop["type"] = "boolean";
		problems_prop["description"] = "Only errors and warnings (default true).";
		props["only_problems"] = problems_prop;
		tools.push_back(_tool("get_output", "Read the latest lines of the editor's Output panel (errors and warnings from running the game or from the editor). Use it to see why the game crashed or what went wrong at runtime.", props, Array()));
	}
	tools.push_back(_tool("get_project_info", "Get the project name, Godot version, main scene, autoloads, the scenes currently open in the editor and the input actions.", Dictionary(), Array()));
	{
		Dictionary p;
		p["name"] = _prop("string", "Setting path, e.g. \"application/run/main_scene\", \"display/window/size/viewport_width\" or \"autoload/Globals\" (value \"*res://globals.gd\").");
		p["value"] = _prop("string", "New value as JSON: a number, true/false, or a quoted string like \"res://main.tscn\".");
		Array req;
		req.push_back("name");
		req.push_back("value");
		tools.push_back(_tool("set_project_setting", "Change a project setting (project.godot). Input actions are not supported.", p, req));
	}
	return tools;
}

bool AITools::is_mutating(const String &p_tool) {
	return p_tool == "write_file" || p_tool == "edit_file" || p_tool == "delete_file" || p_tool == "move_file" || p_tool == "set_project_setting";
}

String AITools::describe_call(const AIToolCall &p_call) {
	const Dictionary &a = p_call.args;
	const String &n = p_call.name;
	if (n == "write_file") {
		return vformat(TTR("Write %s"), String(a.get("path", "?")));
	} else if (n == "edit_file") {
		return vformat(TTR("Edit %s"), String(a.get("path", "?")));
	} else if (n == "delete_file") {
		return vformat(TTR("Delete %s"), String(a.get("path", "?")));
	} else if (n == "move_file") {
		return vformat(TTR("Move %s to %s"), String(a.get("from", "?")), String(a.get("to", "?")));
	} else if (n == "set_project_setting") {
		return vformat(TTR("Set %s = %s"), String(a.get("name", "?")), String(a.get("value", "?")));
	} else if (n == "read_file") {
		return vformat(TTR("Read %s"), String(a.get("path", "?")));
	} else if (n == "list_files") {
		return vformat(TTR("List %s"), String(a.get("path", "res://")));
	} else if (n == "search_files") {
		return vformat(TTR("Search \"%s\""), String(a.get("query", "?")));
	} else if (n == "validate_script") {
		return vformat(TTR("Validate %s"), String(a.get("path", "?")));
	} else if (n == "validate_project") {
		return TTR("Validate all scripts");
	} else if (n == "get_output") {
		return TTR("Read the Output panel");
	} else if (n == "get_scene_tree") {
		return vformat(TTR("Read the node tree of %s"), String(a.get("path", "?")));
	} else if (n == "get_project_info") {
		return TTR("Get project info");
	}
	return n;
}

String AITools::preview_call(const AIToolCall &p_call) {
	String out = describe_call(p_call);
	const Dictionary &a = p_call.args;
	auto clip = [](const String &p_text) {
		return p_text.length() > 1200 ? p_text.substr(0, 1200) + "\n..." : p_text;
	};
	if (p_call.name == "write_file") {
		out += "\n" + clip(a.get("content", ""));
	} else if (p_call.name == "edit_file") {
		out += "\n- " + clip(a.get("old_text", "")).replace("\n", "\n- ") + "\n+ " + clip(a.get("new_text", "")).replace("\n", "\n+ ");
	}
	return out;
}

// -------------------------------------------------------------------- Execution

AITools::Result AITools::execute(const AIToolCall &p_call, const String &p_chat_id) {
	const String &n = p_call.name;
	if (n == "list_files") {
		return _list_files(p_call.args);
	} else if (n == "read_file") {
		return _read_file(p_call.args);
	} else if (n == "search_files") {
		return _search_files(p_call.args);
	} else if (n == "write_file") {
		return _write_file(p_call.args, p_chat_id);
	} else if (n == "edit_file") {
		return _edit_file(p_call.args, p_chat_id);
	} else if (n == "delete_file") {
		return _delete_file(p_call.args, p_chat_id);
	} else if (n == "move_file") {
		return _move_file(p_call.args, p_chat_id);
	} else if (n == "validate_script") {
		return _validate_script(p_call.args);
	} else if (n == "validate_project") {
		return _validate_project();
	} else if (n == "get_output") {
		return _get_output(p_call.args);
	} else if (n == "get_scene_tree") {
		return _get_scene_tree(p_call.args);
	} else if (n == "get_project_info") {
		return _get_project_info();
	} else if (n == "set_project_setting") {
		return _set_project_setting(p_call.args);
	}
	return _error(vformat(TTR("Unknown tool '%s'."), n));
}

static void _list_dir(const String &p_dir, const String &p_prefix, bool p_recursive, Vector<String> &r_lines, bool &r_truncated) {
	Ref<DirAccess> dir = DirAccess::open(p_dir);
	if (dir.is_null()) {
		return;
	}
	Vector<String> dirs = dir->get_directories();
	Vector<String> files = dir->get_files();
	dirs.sort();
	files.sort();
	for (const String &d : dirs) {
		if (d.begins_with(".") || _is_protected_segment(d)) {
			continue;
		}
		if (r_lines.size() >= MAX_LIST_ENTRIES) {
			r_truncated = true;
			return;
		}
		r_lines.push_back(p_prefix + d + "/");
		if (p_recursive) {
			_list_dir(p_dir.path_join(d), p_prefix + d + "/", true, r_lines, r_truncated);
		}
	}
	for (const String &f : files) {
		if (f.begins_with(".")) {
			continue;
		}
		if (r_lines.size() >= MAX_LIST_ENTRIES) {
			r_truncated = true;
			return;
		}
		Ref<FileAccess> fa = FileAccess::open(p_dir.path_join(f), FileAccess::READ);
		r_lines.push_back(vformat("%s%s (%d bytes)", p_prefix, f, fa.is_valid() ? (int64_t)fa->get_length() : 0));
	}
}

AITools::Result AITools::_list_files(const Dictionary &p_args) {
	String path;
	String err;
	if (!_normalize_path(p_args.get("path", "res://"), path, err)) {
		return _error(err);
	}
	if (!DirAccess::dir_exists_absolute(path)) {
		return _error(vformat(TTR("Folder %s does not exist."), path));
	}
	Vector<String> lines;
	bool truncated = false;
	_list_dir(path, String(), p_args.get("recursive", false), lines, truncated);
	if (lines.is_empty()) {
		return _ok(vformat(TTR("%s is empty."), path));
	}
	String out;
	for (const String &l : lines) {
		out += l + "\n";
	}
	if (truncated) {
		out += vformat(TTR("... (list truncated at %d entries; list a subfolder for more)"), MAX_LIST_ENTRIES);
	}
	return _ok(out);
}

AITools::Result AITools::_read_file(const Dictionary &p_args) {
	String path;
	String err;
	if (!_normalize_path(p_args.get("path", ""), path, err)) {
		return _error(err);
	}
	if (!FileAccess::exists(path)) {
		return _error(vformat(TTR("%s does not exist."), path));
	}
	const Vector<uint8_t> bytes = FileAccess::get_file_as_bytes(path);
	if (_is_binary(bytes)) {
		return _ok(vformat(TTR("%s is a binary file (%d bytes); it cannot be shown as text."), path, bytes.size()));
	}
	String text = String::utf8((const char *)bytes.ptr(), bytes.size());
	const PackedStringArray lines = text.split("\n");
	const int total = lines.size();
	const int start = MAX(1, (int)p_args.get("start_line", 1));
	int end = (int)p_args.get("end_line", total);
	if (end <= 0 || end > total) {
		end = total;
	}
	String out;
	for (int i = start - 1; i < end && i < total; i++) {
		out += lines[i] + "\n";
		if (out.length() > MAX_READ_CHARS) {
			out += vformat(TTR("... (truncated; the file has %d lines, continue with start_line=%d)"), total, i + 2);
			break;
		}
	}
	return _ok(out.is_empty() ? TTR("(empty file)") : out);
}

static void _search_dir(const String &p_dir, const String &p_query, bool p_case_sensitive, Vector<String> &r_results) {
	Ref<DirAccess> dir = DirAccess::open(p_dir);
	if (dir.is_null()) {
		return;
	}
	for (const String &d : dir->get_directories()) {
		if (!d.begins_with(".") && !_is_protected_segment(d)) {
			_search_dir(p_dir.path_join(d), p_query, p_case_sensitive, r_results);
		}
		if (r_results.size() >= MAX_SEARCH_RESULTS) {
			return;
		}
	}
	for (const String &f : dir->get_files()) {
		if (f.begins_with(".") || !_is_text_extension(f)) {
			continue;
		}
		const String path = p_dir.path_join(f);
		const String content = FileAccess::get_file_as_string(path);
		if (content.length() > 1000000) {
			continue;
		}
		const PackedStringArray lines = content.split("\n");
		for (int i = 0; i < lines.size(); i++) {
			const bool hit = p_case_sensitive ? lines[i].contains(p_query) : lines[i].containsn(p_query);
			if (hit) {
				String shown = lines[i].strip_edges();
				if (shown.length() > 200) {
					shown = shown.substr(0, 200) + "...";
				}
				r_results.push_back(vformat("%s:%d: %s", path, i + 1, shown));
				if (r_results.size() >= MAX_SEARCH_RESULTS) {
					return;
				}
			}
		}
	}
}

AITools::Result AITools::_search_files(const Dictionary &p_args) {
	const String query = p_args.get("query", "");
	if (query.is_empty()) {
		return _error(TTR("A query is required."));
	}
	String path;
	String err;
	if (!_normalize_path(p_args.get("path", "res://"), path, err)) {
		return _error(err);
	}
	Vector<String> results;
	_search_dir(path, query, p_args.get("case_sensitive", false), results);
	if (results.is_empty()) {
		return _ok(TTR("No matches."));
	}
	String out;
	for (const String &r : results) {
		out += r + "\n";
	}
	if (results.size() >= MAX_SEARCH_RESULTS) {
		out += TTR("... (more matches not shown; narrow the search)");
	}
	return _ok(out);
}

AITools::Result AITools::_write_file(const Dictionary &p_args, const String &p_chat_id) {
	String path;
	String err;
	if (!_normalize_path(p_args.get("path", ""), path, err, true) || !_check_writable(path, err)) {
		return _error(err);
	}
	if (!p_args.has("content")) {
		return _error(TTR("The 'content' argument is required."));
	}
	const String content = p_args["content"];
	const CharString utf8 = content.utf8();
	if (utf8.length() > MAX_WRITE_BYTES) {
		return _error(TTR("The content is too large."));
	}
	if (DirAccess::dir_exists_absolute(path)) {
		return _error(vformat(TTR("%s is a folder."), path));
	}

	Result r;
	err = _backup_file(path, p_chat_id, r.changes);
	if (!err.is_empty()) {
		return _error(err);
	}
	DirAccess::make_dir_recursive_absolute(path.get_base_dir());
	Ref<FileAccess> f = FileAccess::open(path, FileAccess::WRITE);
	if (f.is_null()) {
		return _error(vformat(TTR("Could not write %s."), path));
	}
	f->store_buffer((const uint8_t *)utf8.get_data(), utf8.length());
	f.unref();
	const bool existed = Dictionary(r.changes[r.changes.size() - 1]).get("existed", false);
	r.text = vformat(existed ? TTR("Overwrote %s (%d bytes).") : TTR("Created %s (%d bytes)."), path, utf8.length());
	return r;
}

AITools::Result AITools::_edit_file(const Dictionary &p_args, const String &p_chat_id) {
	String path;
	String err;
	if (!_normalize_path(p_args.get("path", ""), path, err, true) || !_check_writable(path, err)) {
		return _error(err);
	}
	if (!FileAccess::exists(path)) {
		return _error(vformat(TTR("%s does not exist; use write_file to create it."), path));
	}
	const Vector<uint8_t> bytes = FileAccess::get_file_as_bytes(path);
	if (_is_binary(bytes)) {
		return _error(vformat(TTR("%s is a binary file."), path));
	}
	String text = String::utf8((const char *)bytes.ptr(), bytes.size());
	String old_text = p_args.get("old_text", "");
	String new_text = p_args.get("new_text", "");
	if (old_text.is_empty()) {
		return _error(TTR("old_text cannot be empty."));
	}
	// Match regardless of the file's line endings.
	const bool crlf = text.contains("\r\n");
	if (crlf) {
		text = text.replace("\r\n", "\n");
	}
	old_text = old_text.replace("\r\n", "\n");
	new_text = new_text.replace("\r\n", "\n");

	const int count = text.count(old_text);
	if (count == 0) {
		return _error(TTR("old_text was not found. Read the file again and copy the text exactly (including indentation)."));
	}
	const bool replace_all = p_args.get("replace_all", false);
	if (count > 1 && !replace_all) {
		return _error(vformat(TTR("old_text matches %d places. Add more surrounding context to make it unique, or set replace_all."), count));
	}
	text = replace_all ? text.replace(old_text, new_text) : text.replace_first(old_text, new_text);
	if (crlf) {
		text = text.replace("\n", "\r\n");
	}

	Result r;
	err = _backup_file(path, p_chat_id, r.changes);
	if (!err.is_empty()) {
		return _error(err);
	}
	const CharString utf8 = text.utf8();
	Ref<FileAccess> f = FileAccess::open(path, FileAccess::WRITE);
	if (f.is_null()) {
		return _error(vformat(TTR("Could not write %s."), path));
	}
	f->store_buffer((const uint8_t *)utf8.get_data(), utf8.length());
	r.text = vformat(TTR("Edited %s (%d replacement(s))."), path, replace_all ? count : 1);
	return r;
}

AITools::Result AITools::_delete_file(const Dictionary &p_args, const String &p_chat_id) {
	String path;
	String err;
	if (!_normalize_path(p_args.get("path", ""), path, err, true) || !_check_writable(path, err)) {
		return _error(err);
	}
	if (!FileAccess::exists(path)) {
		return _error(vformat(TTR("%s does not exist."), path));
	}
	Result r;
	err = _backup_file(path, p_chat_id, r.changes);
	if (!err.is_empty()) {
		return _error(err);
	}
	DirAccess::remove_absolute(path);
	r.text = vformat(TTR("Deleted %s."), path);
	return r;
}

AITools::Result AITools::_move_file(const Dictionary &p_args, const String &p_chat_id) {
	String from;
	String to;
	String err;
	if (!_normalize_path(p_args.get("from", ""), from, err, true) || !_normalize_path(p_args.get("to", ""), to, err, true) || !_check_writable(from, err) || !_check_writable(to, err)) {
		return _error(err);
	}
	if (!FileAccess::exists(from)) {
		return _error(vformat(TTR("%s does not exist."), from));
	}
	if (FileAccess::exists(to)) {
		return _error(vformat(TTR("%s already exists."), to));
	}
	Result r;
	err = _backup_file(from, p_chat_id, r.changes);
	if (!err.is_empty()) {
		return _error(err);
	}
	err = _backup_file(to, p_chat_id, r.changes); // Records that `to` did not exist.
	DirAccess::make_dir_recursive_absolute(to.get_base_dir());
	const Vector<uint8_t> bytes = FileAccess::get_file_as_bytes(from);
	Ref<FileAccess> f = FileAccess::open(to, FileAccess::WRITE);
	if (f.is_null()) {
		return _error(vformat(TTR("Could not write %s."), to));
	}
	if (bytes.size() > 0) {
		f->store_buffer(bytes.ptr(), bytes.size());
	}
	f.unref();
	DirAccess::remove_absolute(from);
	r.text = vformat(TTR("Moved %s to %s."), from, to);
	return r;
}

AITools::Result AITools::_validate_script(const Dictionary &p_args) {
	String path;
	String err;
	if (!_normalize_path(p_args.get("path", ""), path, err)) {
		return _error(err);
	}
	if (path.get_extension().to_lower() != "gd") {
		return _error(TTR("Only .gd scripts can be validated."));
	}
	if (!FileAccess::exists(path)) {
		return _error(vformat(TTR("%s does not exist."), path));
	}
	ScriptLanguage *lang = ScriptServer::get_language_for_extension("gd");
	EditorLanguage *editor_lang = lang ? lang->get_editor_language() : nullptr;
	if (!editor_lang) {
		return _error(TTR("GDScript validation is not available."));
	}
	List<EditorLanguage::ScriptError> errors;
	List<EditorLanguage::Warning> warnings;
	const bool valid = editor_lang->validate(FileAccess::get_file_as_string(path), path, &errors, &warnings, nullptr, nullptr);
	String out;
	for (const EditorLanguage::ScriptError &e : errors) {
		out += vformat("ERROR %s:%d: %s\n", path, e.start_line + 1, e.message);
	}
	int shown = 0;
	for (const EditorLanguage::Warning &w : warnings) {
		if (shown++ >= 20) {
			break;
		}
		out += vformat("WARNING %s:%d: %s\n", path, w.start_line + 1, w.message);
	}
	if (valid && errors.is_empty()) {
		return _ok(out.is_empty() ? vformat(TTR("%s: no errors."), path) : vformat(TTR("%s: no errors, with warnings:\n"), path) + out);
	}
	Result r = _ok(out.is_empty() ? vformat(TTR("%s: the script is not valid."), path) : out);
	r.is_error = true;
	return r;
}

static void _collect_scripts(const String &p_dir, Vector<String> &r_scripts) {
	Ref<DirAccess> dir = DirAccess::open(p_dir);
	if (dir.is_null()) {
		return;
	}
	for (const String &sub : dir->get_directories()) {
		if (sub == "addons" && p_dir == "res://") {
			continue;
		}
		if (!sub.begins_with(".") && !_is_protected_segment(sub)) {
			_collect_scripts(p_dir.path_join(sub), r_scripts);
		}
	}
	for (const String &file : dir->get_files()) {
		if (file.get_extension().to_lower() == "gd") {
			r_scripts.push_back(p_dir.path_join(file));
		}
	}
}

AITools::Result AITools::_validate_project() {
	ScriptLanguage *lang = ScriptServer::get_language_for_extension("gd");
	EditorLanguage *editor_lang = lang ? lang->get_editor_language() : nullptr;
	if (!editor_lang) {
		return _error(TTR("GDScript validation is not available."));
	}
	Vector<String> scripts;
	_collect_scripts("res://", scripts);
	scripts.sort();
	String out;
	int broken = 0;
	int error_lines = 0;
	for (const String &path : scripts) {
		List<EditorLanguage::ScriptError> errors;
		List<EditorLanguage::Warning> warnings;
		editor_lang->validate(FileAccess::get_file_as_string(path), path, &errors, &warnings, nullptr, nullptr);
		if (errors.is_empty()) {
			continue;
		}
		broken++;
		for (const EditorLanguage::ScriptError &e : errors) {
			if (error_lines++ < 60) {
				out += vformat("ERROR %s:%d: %s\n", path, e.start_line + 1, e.message);
			}
		}
	}
	if (broken == 0) {
		return _ok(vformat(TTR("%d script(s) checked: no errors."), scripts.size()));
	}
	if (error_lines > 60) {
		out += vformat(TTR("... and %d more error(s).\n"), error_lines - 60);
	}
	Result r = _ok(vformat(TTR("%d of %d script(s) have errors:\n"), broken, scripts.size()) + out);
	r.is_error = true;
	return r;
}

AITools::Result AITools::_get_scene_tree(const Dictionary &p_args) {
	String path;
	String err;
	if (!_normalize_path(p_args.get("path", ""), path, err)) {
		return _error(err);
	}
	if (!FileAccess::exists(path)) {
		return _error(vformat(TTR("%s does not exist."), path));
	}
	Ref<PackedScene> scene = ResourceLoader::load(path, "PackedScene");
	if (scene.is_null()) {
		return _error(vformat(TTR("%s is not a valid scene."), path));
	}
	Ref<SceneState> state = scene->get_state();
	String out;
	for (int i = 0; i < state->get_node_count(); i++) {
		const NodePath node_path = state->get_node_path(i);
		const int depth = i == 0 ? 0 : node_path.get_name_count() + 1;
		String line = String("  ").repeat(depth) + (i == 0 ? String(state->get_node_name(i)) : String(node_path.get_name(node_path.get_name_count() - 1)));
		const Ref<PackedScene> instance = state->get_node_instance(i);
		if (instance.is_valid()) {
			line += " (instance of " + instance->get_path() + ")";
		} else {
			line += " (" + String(state->get_node_type(i)) + ")";
		}
		out += line + "\n";
	}
	return _ok(out);
}

AITools::Result AITools::_get_output(const Dictionary &p_args) {
	if (!EditorNode::get_singleton() || !EditorNode::get_log()) {
		return _error(TTR("The Output panel is not available."));
	}
	const int lines = CLAMP(int(p_args.get("lines", 80)), 1, 300);
	const bool only_problems = p_args.get("only_problems", true);
	const String text = EditorNode::get_log()->get_recent_text(lines, only_problems);
	if (text.is_empty()) {
		return _ok(only_problems ? TTR("The Output panel has no errors or warnings.") : TTR("The Output panel is empty."));
	}
	return _ok(text);
}

AITools::Result AITools::_get_project_info() {
	ProjectSettings *ps = ProjectSettings::get_singleton();
	String out;
	out += vformat("Project name: %s\n", String(ps->get_setting("application/config/name", "")));
	out += vformat("Godot version: %s\n", String(Engine::get_singleton()->get_version_info()["string"]));
	out += vformat("Main scene: %s\n", String(ps->get_setting("application/run/main_scene", "(none)")));

	String autoloads;
	String actions;
	List<PropertyInfo> props;
	ps->get_property_list(&props);
	for (const PropertyInfo &pi : props) {
		if (pi.name.begins_with("autoload/")) {
			autoloads += vformat("  %s = %s\n", pi.name.trim_prefix("autoload/"), String(ps->get_setting(pi.name)));
		} else if (pi.name.begins_with("input/")) {
			actions += pi.name.trim_prefix("input/") + ", ";
		}
	}
	out += autoloads.is_empty() ? String("Autoloads: (none)\n") : "Autoloads:\n" + autoloads;
	out += "Input actions: " + (actions.is_empty() ? String("(none)") : actions.trim_suffix(", ")) + "\n";

	EditorInterface *ei = EditorInterface::get_singleton();
	if (ei) {
		const PackedStringArray open = ei->get_open_scenes();
		String list;
		for (const String &s : open) {
			list += "  " + s + (ei->get_unsaved_scenes().has(s) ? " (unsaved changes)" : "") + "\n";
		}
		out += list.is_empty() ? String("Open scenes: (none)\n") : "Open scenes:\n" + list;
	}
	return _ok(out);
}

AITools::Result AITools::_set_project_setting(const Dictionary &p_args) {
	const String name = p_args.get("name", "");
	if (name.is_empty() || !name.contains("/")) {
		return _error(TTR("A setting name like \"application/run/main_scene\" is required."));
	}
	if (name.begins_with("input/")) {
		return _error(TTR("Input actions cannot be changed with this tool."));
	}
	const Variant value_arg = p_args.get("value", Variant());
	Variant value = value_arg;
	if (value_arg.get_type() == Variant::STRING) {
		const String raw = String(value_arg).strip_edges();
		const Variant parsed = JSON::parse_string(raw);
		// A JSON value (number, bool, quoted string...) is used as parsed; a bare word is taken as a string.
		value = (parsed.get_type() != Variant::NIL || raw == "null") ? parsed : value_arg;
	}
	ProjectSettings *ps = ProjectSettings::get_singleton();
	Dictionary change;
	change["kind"] = "setting";
	change["name"] = name;
	change["existed"] = ps->has_setting(name);
	if (ps->has_setting(name)) {
		change["old"] = VariantUtilityFunctions::var_to_str(ps->get_setting(name));
	}
	ps->set_setting(name, value);
	if (ps->save() != OK) {
		return _error(TTR("Could not save project.godot."));
	}
	Result r;
	r.changes.push_back(change);
	r.text = vformat(TTR("Set %s = %s."), name, VariantUtilityFunctions::var_to_str(value));
	return r;
}

// ------------------------------------------------------------------------ Undo

String AITools::undo_changes(const Array &p_changes, Vector<String> &r_paths) {
	int restored = 0;
	int failed = 0;
	for (int i = p_changes.size() - 1; i >= 0; i--) {
		const Dictionary c = p_changes[i];
		const String kind = c.get("kind", "file");
		if (kind == "setting") {
			ProjectSettings *ps = ProjectSettings::get_singleton();
			const String name = c.get("name", "");
			if ((bool)c.get("existed", false)) {
				ps->set_setting(name, VariantUtilityFunctions::str_to_var(c.get("old", "")));
			} else {
				ps->set_setting(name, Variant());
			}
			ps->save();
			restored++;
			continue;
		}
		const String path = c.get("path", "");
		if ((bool)c.get("existed", false)) {
			const String backup = c.get("backup", "");
			if (!FileAccess::exists(backup)) {
				failed++;
				continue;
			}
			const Vector<uint8_t> bytes = FileAccess::get_file_as_bytes(backup);
			DirAccess::make_dir_recursive_absolute(path.get_base_dir());
			Ref<FileAccess> f = FileAccess::open(path, FileAccess::WRITE);
			if (f.is_null()) {
				failed++;
				continue;
			}
			if (bytes.size() > 0) {
				f->store_buffer(bytes.ptr(), bytes.size());
			}
		} else if (FileAccess::exists(path)) {
			DirAccess::remove_absolute(path);
		}
		r_paths.push_back(path);
		restored++;
	}
	return failed == 0 ? vformat(TTR("Restored %d change(s)."), restored) : vformat(TTR("Restored %d change(s); %d could not be restored."), restored, failed);
}

// ------------------------------------------------------------- Editor refresh

void AITools::refresh_editor(const Vector<String> &p_paths) {
	if (p_paths.is_empty()) {
		return;
	}
	EditorFileSystem *efs = EditorFileSystem::get_singleton();
	if (efs && !efs->is_scanning()) {
		efs->scan();
	}
	EditorInterface *ei = EditorInterface::get_singleton();
	if (!ei) {
		return;
	}
	const PackedStringArray open_scenes = ei->get_open_scenes();
	const PackedStringArray unsaved = ei->get_unsaved_scenes();
	for (const String &path : p_paths) {
		if (open_scenes.has(path) && !unsaved.has(path) && FileAccess::exists(path)) {
			ei->reload_scene_from_path(path);
		}
	}
	ScriptEditor *script_editor = ScriptEditor::get_singleton();
	if (script_editor) {
		script_editor->reload_open_files();
	}
}
