/**************************************************************************/
/*  github_sync_conflicts.cpp                                             */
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

#include "github_sync_conflicts.h"

#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/object/callable_mp.h"
#include "editor/github_sync/github_sync.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/box_container.h"
#include "scene/gui/button.h"
#include "scene/gui/item_list.h"
#include "scene/gui/rich_text_label.h"
#include "scene/gui/split_container.h"

static String _conflicts_root() {
	return String("res://") + GitHubSync::DATA_DIR_NAME + "/conflicts";
}

static void _collect_files(const String &p_dir, const String &p_prefix, Vector<String> &r_files) {
	Ref<DirAccess> dir = DirAccess::open(p_dir);
	if (dir.is_null()) {
		return;
	}
	dir->set_include_hidden(true);
	for (const String &sub : dir->get_directories()) {
		_collect_files(p_dir.path_join(sub), p_prefix.is_empty() ? sub : p_prefix + "/" + sub, r_files);
	}
	for (const String &file : dir->get_files()) {
		r_files.push_back(p_prefix.is_empty() ? file : p_prefix + "/" + file);
	}
}

int GitHubSyncConflictDialog::count_conflicts() {
	int total = 0;
	Ref<DirAccess> root = DirAccess::open(_conflicts_root());
	if (root.is_null()) {
		return 0;
	}
	for (const String &stamp : root->get_directories()) {
		for (const String &tag : { String("local"), String("remote") }) {
			Vector<String> files;
			_collect_files(_conflicts_root().path_join(stamp).path_join(tag), String(), files);
			total += files.size();
		}
	}
	return total;
}

void GitHubSyncConflictDialog::_scan() {
	entries.clear();
	list->clear();
	Ref<DirAccess> root = DirAccess::open(_conflicts_root());
	if (root.is_valid()) {
		Vector<String> stamps = root->get_directories();
		stamps.sort();
		for (const String &stamp : stamps) {
			for (const String &tag : { String("local"), String("remote") }) {
				const String base = _conflicts_root().path_join(stamp).path_join(tag);
				Vector<String> files;
				_collect_files(base, String(), files);
				for (const String &rel : files) {
					Entry e;
					e.stamp = stamp;
					e.path = rel;
					e.aside = tag;
					e.aside_file = base.path_join(rel);
					entries.push_back(e);
					list->add_item(rel);
					list->set_item_tooltip(list->get_item_count() - 1, vformat(TTR("Conflict of %s"), stamp));
				}
			}
		}
	}
	diff->clear();
	use_other_button->set_disabled(true);
	keep_button->set_disabled(true);
	if (entries.is_empty()) {
		diff->add_text(TTR("No conflicts. Everything is resolved."));
	} else {
		diff->add_text(TTR("Select a file to compare its two versions."));
	}
}

static bool _looks_binary(const Vector<uint8_t> &p_bytes) {
	for (int64_t i = 0; i < p_bytes.size() && i < 8000; i++) {
		if (p_bytes[i] == 0) {
			return true;
		}
	}
	return false;
}

static Vector<String> _lines(const Vector<uint8_t> &p_bytes) {
	String text;
	text.append_utf8((const char *)p_bytes.ptr(), p_bytes.size());
	return text.replace("\r\n", "\n").split("\n", true);
}

// Line diff (longest common subsequence). Lines only in the current file are red "-", lines only in the
// set-aside copy are green "+".
String GitHubSyncConflictDialog::_diff_text(const Entry &p_entry) const {
	const Vector<uint8_t> current = FileAccess::get_file_as_bytes(String("res://") + p_entry.path);
	const Vector<uint8_t> other = FileAccess::get_file_as_bytes(p_entry.aside_file);
	if (_looks_binary(current) || _looks_binary(other)) {
		return vformat(TTR("Binary file: the current version has %d bytes and the other one has %d bytes."), (int)current.size(), (int)other.size());
	}
	const Vector<String> a = _lines(current);
	const Vector<String> b = _lines(other);
	const int64_t n = a.size();
	const int64_t m = b.size();
	if (n * m > 4000000) {
		return TTR("The files are too big to compare here. Open both versions in an external diff tool.");
	}
	Vector<int> table;
	table.resize((n + 1) * (m + 1));
	table.fill(0);
	int *t = table.ptrw();
	for (int64_t i = n - 1; i >= 0; i--) {
		for (int64_t j = m - 1; j >= 0; j--) {
			t[i * (m + 1) + j] = a[i] == b[j] ? t[(i + 1) * (m + 1) + j + 1] + 1 : MAX(t[(i + 1) * (m + 1) + j], t[i * (m + 1) + j + 1]);
		}
	}
	String out;
	int64_t i = 0;
	int64_t j = 0;
	int changes = 0;
	while (i < n || j < m) {
		if (i < n && j < m && a[i] == b[j]) {
			out += "  " + a[i].replace("[", "[lb]") + "\n";
			i++;
			j++;
		} else if (j >= m || (i < n && t[(i + 1) * (m + 1) + j] >= t[i * (m + 1) + j + 1])) {
			out += "[color=#ff7070]- " + a[i].replace("[", "[lb]") + "[/color]\n";
			i++;
			changes++;
		} else {
			out += "[color=#70d070]+ " + b[j].replace("[", "[lb]") + "[/color]\n";
			j++;
			changes++;
		}
	}
	if (changes == 0) {
		return TTR("Both versions are identical.");
	}
	return out;
}

void GitHubSyncConflictDialog::_selected(int p_index) {
	if (p_index < 0 || p_index >= entries.size()) {
		return;
	}
	const Entry &e = entries[p_index];
	const bool other_is_remote = e.aside == "remote";
	diff->clear();
	diff->append_text(vformat(TTR("[b]%s[/b]\nRed (-): the version in your project now (%s).\nGreen (+): the set-aside version (%s).\n\n"), e.path, other_is_remote ? TTR("yours") : TTR("GitHub's"), other_is_remote ? TTR("GitHub's") : TTR("yours")));
	diff->append_text(_diff_text(e));
	use_other_button->set_text(other_is_remote ? TTR("Use GitHub's version") : TTR("Use my version"));
	keep_button->set_text(TTR("Keep current version"));
	use_other_button->set_disabled(false);
	keep_button->set_disabled(false);
}

void GitHubSyncConflictDialog::_remove_entry(int p_index) {
	const Entry e = entries[p_index];
	DirAccess::remove_absolute(e.aside_file);
	// Clean up empty folders left behind, up to the conflicts root.
	String dir = e.aside_file.get_base_dir();
	while (dir.length() > _conflicts_root().length()) {
		Ref<DirAccess> d = DirAccess::open(dir);
		if (d.is_null()) {
			break;
		}
		d->set_include_hidden(true);
		if (!d->get_files().is_empty() || !d->get_directories().is_empty()) {
			break;
		}
		d.unref();
		DirAccess::remove_absolute(dir);
		dir = dir.get_base_dir();
	}
}

void GitHubSyncConflictDialog::_use_other() {
	const PackedInt32Array sel = list->get_selected_items();
	if (sel.is_empty()) {
		return;
	}
	const Entry e = entries[sel[0]];
	const Vector<uint8_t> bytes = FileAccess::get_file_as_bytes(e.aside_file);
	const String target = String("res://") + e.path;
	DirAccess::make_dir_recursive_absolute(target.get_base_dir());
	Ref<FileAccess> f = FileAccess::open(target, FileAccess::WRITE);
	if (f.is_null()) {
		return;
	}
	if (bytes.size() > 0) {
		f->store_buffer(bytes.ptr(), bytes.size());
	}
	f.unref();
	_remove_entry(sel[0]);
	if (sync) {
		sync->notify_local_change(); // The chosen version is uploaded like any other edit.
	}
	_scan();
}

void GitHubSyncConflictDialog::_keep_current() {
	const PackedInt32Array sel = list->get_selected_items();
	if (sel.is_empty()) {
		return;
	}
	_remove_entry(sel[0]);
	_scan();
}

void GitHubSyncConflictDialog::popup_conflicts() {
	_scan();
	popup_centered(Size2(900, 560) * EDSCALE);
}

GitHubSyncConflictDialog::GitHubSyncConflictDialog() {
	set_title(TTR("GitHub conflicts"));
	set_ok_button_text(TTR("Close"));

	HSplitContainer *split = memnew(HSplitContainer);
	split->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	add_child(split);

	list = memnew(ItemList);
	list->set_custom_minimum_size(Size2(260, 0) * EDSCALE);
	list->connect("item_selected", callable_mp(this, &GitHubSyncConflictDialog::_selected));
	split->add_child(list);

	VBoxContainer *right = memnew(VBoxContainer);
	right->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	split->add_child(right);

	diff = memnew(RichTextLabel);
	diff->set_use_bbcode(true);
	diff->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	diff->set_selection_enabled(true);
	right->add_child(diff);

	HBoxContainer *buttons = memnew(HBoxContainer);
	right->add_child(buttons);
	use_other_button = memnew(Button);
	use_other_button->set_text(TTR("Use the other version"));
	use_other_button->connect(SceneStringName(pressed), callable_mp(this, &GitHubSyncConflictDialog::_use_other));
	buttons->add_child(use_other_button);
	keep_button = memnew(Button);
	keep_button->set_text(TTR("Keep current version"));
	keep_button->connect(SceneStringName(pressed), callable_mp(this, &GitHubSyncConflictDialog::_keep_current));
	buttons->add_child(keep_button);
}
