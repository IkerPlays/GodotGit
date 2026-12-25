/**************************************************************************/
/*  github_sync_pulls.cpp                                                 */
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

#include "github_sync_pulls.h"

#include "core/object/callable_mp.h"
#include "core/object/object.h"
#include "core/os/os.h"
#include "editor/github_sync/github_sync.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/box_container.h"
#include "scene/gui/button.h"
#include "scene/gui/item_list.h"
#include "scene/gui/label.h"

void GitHubSyncPullsDialog::_load() {
	list->clear();
	urls.clear();
	if (!sync) {
		return;
	}
	message->set_text(TTR("Loading pull requests..."));
	const ObjectID id = get_instance_id();
	sync->list_pull_requests([id, this](const Array &p_entries, const String &p_error) {
		if (!ObjectDB::get_instance(id)) {
			return;
		}
		if (!p_error.is_empty()) {
			message->set_text(p_error);
			return;
		}
		for (const Variant &v : p_entries) {
			const Dictionary e = v;
			urls.push_back(e.get("url", ""));
			list->add_item(vformat("#%d  %s  (%s -> %s, by %s)", int(e.get("number", 0)), e.get("title", ""), e.get("head", ""), e.get("base", ""), e.get("author", "")));
		}
		message->set_text(p_entries.is_empty() ? TTR("There are no open pull requests.") : vformat(TTR("%d open pull request(s). Double-click one to open it."), p_entries.size()));
	});
}

void GitHubSyncPullsDialog::_open_selected() {
	const PackedInt32Array sel = list->get_selected_items();
	if (!sel.is_empty() && sel[0] < urls.size() && urls[sel[0]].begins_with("https://github.com/")) {
		OS::get_singleton()->shell_open(urls[sel[0]]);
	}
}

void GitHubSyncPullsDialog::_new_pull_request() {
	if (sync) {
		OS::get_singleton()->shell_open(vformat("https://github.com/%s/%s/compare/%s?expand=1", sync->get_repo_owner(), sync->get_repo_name(), sync->get_branch().uri_encode()));
	}
}

void GitHubSyncPullsDialog::popup_pulls() {
	popup_centered(Size2(760, 420) * EDSCALE);
	_load();
}

GitHubSyncPullsDialog::GitHubSyncPullsDialog() {
	set_title(TTR("GitHub pull requests"));
	set_ok_button_text(TTR("Close"));

	VBoxContainer *box = memnew(VBoxContainer);
	add_child(box);

	list = memnew(ItemList);
	list->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	list->set_custom_minimum_size(Size2(0, 260) * EDSCALE);
	list->connect("item_activated", callable_mp(this, &GitHubSyncPullsDialog::_open_selected).unbind(1));
	box->add_child(list);

	message = memnew(Label);
	message->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	box->add_child(message);

	HBoxContainer *row = memnew(HBoxContainer);
	box->add_child(row);
	Button *open = memnew(Button);
	open->set_text(TTR("Open the selected one"));
	open->connect(SceneStringName(pressed), callable_mp(this, &GitHubSyncPullsDialog::_open_selected));
	row->add_child(open);
	Button *create = memnew(Button);
	create->set_text(TTR("New pull request from this branch"));
	create->connect(SceneStringName(pressed), callable_mp(this, &GitHubSyncPullsDialog::_new_pull_request));
	row->add_child(create);
	Button *reload = memnew(Button);
	reload->set_text(TTR("Refresh"));
	reload->connect(SceneStringName(pressed), callable_mp(this, &GitHubSyncPullsDialog::_load));
	row->add_child(reload);
}
