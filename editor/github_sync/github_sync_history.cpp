/**************************************************************************/
/*  github_sync_history.cpp                                               */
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

#include "github_sync_history.h"

#include "core/object/callable_mp.h"
#include "core/object/object.h"
#include "editor/github_sync/github_sync.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/box_container.h"
#include "scene/gui/button.h"
#include "scene/gui/item_list.h"
#include "scene/gui/label.h"
#include "scene/gui/line_edit.h"

void GitHubSyncHistoryDialog::_load() {
	list->clear();
	shas.clear();
	restore_button->set_disabled(true);
	const String path = path_edit->get_text().strip_edges().trim_prefix("res://");
	if (!sync || path.is_empty()) {
		message->set_text(TTR("Write the path of a project file, e.g. scripts/player.gd"));
		return;
	}
	message->set_text(TTR("Loading history..."));
	const ObjectID id = get_instance_id();
	sync->list_file_history(path, [id, this](const Array &p_entries, const String &p_error) {
		if (!ObjectDB::get_instance(id)) {
			return;
		}
		if (!p_error.is_empty()) {
			message->set_text(p_error);
			return;
		}
		for (const Variant &v : p_entries) {
			const Dictionary e = v;
			shas.push_back(e.get("sha", ""));
			list->add_item(vformat("%s  %s  -  %s", String(e.get("date", "")).replace("T", " ").replace("Z", "").substr(0, 16), e.get("author", ""), e.get("message", "")));
		}
		message->set_text(p_entries.is_empty() ? TTR("No commits touched this file.") : vformat(TTR("%d version(s). Select one to restore it."), p_entries.size()));
	});
}

void GitHubSyncHistoryDialog::_selected(int p_index) {
	restore_button->set_disabled(p_index < 0 || p_index >= shas.size());
}

void GitHubSyncHistoryDialog::_restore() {
	const PackedInt32Array sel = list->get_selected_items();
	if (sel.is_empty() || sel[0] >= shas.size() || !sync) {
		return;
	}
	const String path = path_edit->get_text().strip_edges().trim_prefix("res://");
	restore_button->set_disabled(true);
	message->set_text(TTR("Restoring..."));
	const ObjectID id = get_instance_id();
	sync->restore_file_version(path, shas[sel[0]], [id, this](const String &p_error) {
		if (!ObjectDB::get_instance(id)) {
			return;
		}
		message->set_text(p_error.is_empty() ? TTR("Version restored. It will be uploaded as a new commit.") : p_error);
		restore_button->set_disabled(false);
	});
}

void GitHubSyncHistoryDialog::popup_history(const String &p_path) {
	if (!p_path.is_empty()) {
		path_edit->set_text(p_path.trim_prefix("res://"));
	}
	popup_centered(Size2(760, 460) * EDSCALE);
	_load();
}

GitHubSyncHistoryDialog::GitHubSyncHistoryDialog() {
	set_title(TTR("GitHub file history"));
	set_ok_button_text(TTR("Close"));

	VBoxContainer *box = memnew(VBoxContainer);
	add_child(box);

	HBoxContainer *row = memnew(HBoxContainer);
	box->add_child(row);
	path_edit = memnew(LineEdit);
	path_edit->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	path_edit->set_placeholder(TTR("scripts/player.gd"));
	path_edit->connect("text_submitted", callable_mp(this, &GitHubSyncHistoryDialog::_load).unbind(1));
	row->add_child(path_edit);
	Button *load = memnew(Button);
	load->set_text(TTR("Show history"));
	load->connect(SceneStringName(pressed), callable_mp(this, &GitHubSyncHistoryDialog::_load));
	row->add_child(load);

	list = memnew(ItemList);
	list->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	list->set_custom_minimum_size(Size2(0, 280) * EDSCALE);
	list->connect("item_selected", callable_mp(this, &GitHubSyncHistoryDialog::_selected));
	box->add_child(list);

	message = memnew(Label);
	message->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	box->add_child(message);

	restore_button = memnew(Button);
	restore_button->set_text(TTR("Restore the selected version"));
	restore_button->set_disabled(true);
	restore_button->connect(SceneStringName(pressed), callable_mp(this, &GitHubSyncHistoryDialog::_restore));
	box->add_child(restore_button);
}
