/**************************************************************************/
/*  github_sync_plugin.cpp                                                */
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

#include "github_sync_plugin.h"

#include "core/object/callable_mp.h"
#include "editor/editor_node.h"
#include "editor/github_sync/github_sync.h"
#include "editor/github_sync/github_sync_dock.h"
#include "editor/gui/editor_bottom_panel.h"
#include "editor/gui/editor_toaster.h"
#include "scene/gui/button.h"

GitHubSyncEditorPlugin::GitHubSyncEditorPlugin() {
	sync = memnew(GitHubSync);
	add_child(sync);

	dock = memnew(GitHubSyncDock);
	dock->set_sync(sync);
	dock->build();

	toolbar_button = memnew(Button);
	toolbar_button->set_flat(true);
	toolbar_button->set_text(TTR("GitHub") + String::utf8(" ○"));
	toolbar_button->set_tooltip_text(TTR("GitHub sync status (click to open the panel)"));
	toolbar_button->connect(SceneStringName(pressed), callable_mp(this, &GitHubSyncEditorPlugin::_toolbar_pressed));

	sync->connect("status_changed", callable_mp(this, &GitHubSyncEditorPlugin::_on_status_changed));
	sync->connect("activity_updated", callable_mp(this, &GitHubSyncEditorPlugin::_on_activity));
	sync->connect("transfer_progress", callable_mp(this, &GitHubSyncEditorPlugin::_on_transfer_progress));
	sync->connect("login_required", callable_mp(this, &GitHubSyncEditorPlugin::_toolbar_pressed));
	connect("scene_saved", callable_mp(this, &GitHubSyncEditorPlugin::_on_scene_saved));
	connect("resource_saved", callable_mp(this, &GitHubSyncEditorPlugin::_on_resource_saved));
}

void GitHubSyncEditorPlugin::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			EditorNode::get_bottom_panel()->add_item(TTR("GitHub"), dock);
			// Next to the renderer selector, not after the spacer that keeps clear of the window buttons.
			EditorNode::get_right_menu()->add_child(toolbar_button);
			EditorNode::get_right_menu()->move_child(toolbar_button, 0);
			// Let the editor finish starting up before touching the network and the filesystem.
			callable_mp(sync, &GitHubSync::start).call_deferred();
		} break;

		case NOTIFICATION_EXIT_TREE: {
			sync->shutdown();
			// The bottom panel and the toolbar only detach what they were given; we own both controls.
			EditorNode::get_bottom_panel()->remove_item(dock);
			if (toolbar_button->get_parent()) {
				toolbar_button->get_parent()->remove_child(toolbar_button);
			}
			memdelete(dock);
			memdelete(toolbar_button);
			dock = nullptr;
			toolbar_button = nullptr;
		} break;
	}
}

void GitHubSyncEditorPlugin::_toolbar_pressed() {
	EditorNode::get_bottom_panel()->make_item_visible(dock);
}

void GitHubSyncEditorPlugin::_on_scene_saved(const String &p_path) {
	sync->notify_local_change();
}

void GitHubSyncEditorPlugin::_on_resource_saved(const Ref<Resource> &p_resource) {
	sync->notify_local_change();
}

void GitHubSyncEditorPlugin::_on_transfer_progress(bool p_upload, int p_done, int p_total, const String &p_file) {
	if (!toolbar_button) {
		return;
	}
	if (p_total <= 0) {
		return; // The status handler restores the normal text.
	}
	const String arrow = p_upload ? String::utf8("↑") : String::utf8("↓");
	toolbar_button->set_text(vformat("%s %s %d%%", TTR("GitHub"), arrow, (int)(100.0 * p_done / p_total)));
	toolbar_button->set_tooltip_text(vformat("%s %d/%d: %s", p_upload ? TTR("Uploading") : TTR("Downloading"), MIN(p_done + 1, p_total), p_total, p_file));
}

// Tells the user when somebody else pushed to the branch (the files themselves arrive with the next sync).
void GitHubSyncEditorPlugin::_on_activity(const Array &p_entries) {
	if (p_entries.is_empty()) {
		return;
	}
	const Dictionary newest = p_entries[0];
	const String sha = newest.get("sha", "");
	if (last_seen_commit.is_empty()) {
		last_seen_commit = sha; // First load: nothing is new.
		return;
	}
	if (sha == last_seen_commit) {
		return;
	}
	// Everything newer than the last commit we saw, oldest first, skipping our own.
	Vector<Dictionary> fresh;
	for (const Variant &v : p_entries) {
		const Dictionary e = v;
		if (String(e.get("sha", "")) == last_seen_commit) {
			break;
		}
		fresh.push_back(e);
	}
	last_seen_commit = sha;
	const String me = sync->get_account_login();
	for (int i = fresh.size() - 1; i >= 0; i--) {
		const String author = fresh[i].get("author", "");
		if (author.nocasecmp_to(me) == 0) {
			continue;
		}
		EditorToaster *toaster = EditorToaster::get_singleton();
		if (toaster) {
			toaster->popup_str(vformat(TTR("%s pushed to GitHub: %s"), author, String(fresh[i].get("message", ""))), EditorToaster::SEVERITY_INFO);
		}
	}
}

void GitHubSyncEditorPlugin::_on_status_changed(const String &p_text, int p_status) {
	if (!toolbar_button) {
		return;
	}
	String icon = String::utf8("○");
	switch (p_status) {
		case GitHubSync::STATUS_IDLE: {
			icon = String::utf8("●");
		} break;
		case GitHubSync::STATUS_SYNCING: {
			icon = String::utf8("◐");
		} break;
		case GitHubSync::STATUS_ERROR: {
			icon = String::utf8("▲");
		} break;
		default: {
		} break;
	}
	toolbar_button->set_text(TTR("GitHub") + " " + icon);
	toolbar_button->set_tooltip_text(p_text);

	// Make a new error visible even when the GitHub panel is closed.
	if (p_status == GitHubSync::STATUS_ERROR && last_status != GitHubSync::STATUS_ERROR) {
		EditorToaster *toaster = EditorToaster::get_singleton();
		if (toaster) {
			toaster->popup_str(TTR("GitHub sync: ") + p_text, EditorToaster::SEVERITY_WARNING);
		}
	}
	last_status = p_status;
}
