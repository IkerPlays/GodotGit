/**************************************************************************/
/*  self_update_plugin.cpp                                                */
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

#include "self_update_plugin.h"

#include "core/object/callable_mp.h"
#include "editor/gui/editor_toaster.h"
#include "editor/self_update/self_update.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/dialogs.h"
#include "scene/gui/item_list.h"
#include "scene/gui/rich_text_label.h"

SelfUpdateEditorPlugin::SelfUpdateEditorPlugin() {
	updater = memnew(SelfUpdater);
	add_child(updater);
	updater->connect("state_changed", callable_mp(this, &SelfUpdateEditorPlugin::_on_state_changed));
	updater->connect("releases_listed", callable_mp(this, &SelfUpdateEditorPlugin::_older_listed));

	whats_new = memnew(ConfirmationDialog);
	whats_new->set_title(TTR("GodotGit update available"));
	whats_new->set_ok_button_text(TTR("Install and restart"));
	whats_new->set_cancel_button_text(TTR("Later"));
	whats_new_text = memnew(RichTextLabel);
	whats_new_text->set_custom_minimum_size(Size2(520, 260) * EDSCALE);
	whats_new->add_child(whats_new_text);
	whats_new->connect("confirmed", callable_mp(this, &SelfUpdateEditorPlugin::_install_confirmed));
	add_child(whats_new);

	older = memnew(ConfirmationDialog);
	older->set_title(TTR("Install a previous GodotGit version"));
	older->set_ok_button_text(TTR("Install selected"));
	older_list = memnew(ItemList);
	older_list->set_custom_minimum_size(Size2(480, 240) * EDSCALE);
	older->add_child(older_list);
	older->connect("confirmed", callable_mp(this, &SelfUpdateEditorPlugin::_install_older));
	add_child(older);
}

void SelfUpdateEditorPlugin::_install_confirmed() {
	updater->install_available();
}

void SelfUpdateEditorPlugin::_open_older() {
	if (!SelfUpdater::is_online_allowed()) {
		EditorToaster::get_singleton()->popup_str(TTR("Turn on the online network mode in Editor Settings (Network > Connection) to list the versions."), EditorToaster::SEVERITY_WARNING);
		return;
	}
	older_list->clear();
	older_list->add_item(TTR("Loading..."));
	older->popup_centered();
	updater->list_releases();
}

void SelfUpdateEditorPlugin::_older_listed() {
	older_list->clear();
	const int current = SelfUpdater::get_build_id();
	for (const SelfUpdater::Release &r : updater->get_listed_releases()) {
		const String label = vformat(TTR("Build %d%s"), r.build, r.build == current ? TTR("  (running now)") : String());
		older_list->add_item(label);
		older_list->set_item_metadata(older_list->get_item_count() - 1, r.build);
	}
	if (older_list->get_item_count() == 0) {
		older_list->add_item(TTR("Couldn't load the versions."));
	}
}

void SelfUpdateEditorPlugin::_install_older() {
	const PackedInt32Array sel = older_list->get_selected_items();
	if (sel.is_empty() || older_list->get_item_metadata(sel[0]).get_type() != Variant::INT) {
		return;
	}
	manual_check = true;
	updater->install_release(older_list->get_item_metadata(sel[0]));
}

void SelfUpdateEditorPlugin::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			add_tool_menu_item(TTR("Check for GodotGit Updates"), callable_mp(this, &SelfUpdateEditorPlugin::_check_now));
			add_tool_menu_item(TTR("Install a Previous GodotGit Version..."), callable_mp(this, &SelfUpdateEditorPlugin::_open_older));
			callable_mp(this, &SelfUpdateEditorPlugin::_start).call_deferred();
		} break;

		case NOTIFICATION_EXIT_TREE: {
			remove_tool_menu_item(TTR("Check for GodotGit Updates"));
			remove_tool_menu_item(TTR("Install a Previous GodotGit Version..."));
		} break;
	}
}

void SelfUpdateEditorPlugin::_start() {
	updater->start();
}

void SelfUpdateEditorPlugin::_check_now() {
	if (!SelfUpdater::is_online_allowed()) {
		EditorToaster::get_singleton()->popup_str(TTR("Turn on the online network mode in Editor Settings (Network > Connection) to check for updates."), EditorToaster::SEVERITY_WARNING);
		return;
	}
	manual_check = true;
	updater->check_now(false); // Shows what is new and asks before installing.
	if (updater->get_state() == SelfUpdater::STATE_DEV_BUILD) {
		EditorToaster::get_singleton()->popup_str(updater->get_message());
		manual_check = false;
	}
}

void SelfUpdateEditorPlugin::_on_state_changed(int p_state, const String &p_message) {
	EditorToaster *toaster = EditorToaster::get_singleton();
	if (!toaster) {
		return;
	}
	switch ((SelfUpdater::State)p_state) {
		case SelfUpdater::STATE_AVAILABLE:
			if (manual_check) {
				const SelfUpdater::Release &rel = updater->get_release();
				whats_new_text->clear();
				whats_new_text->add_text(vformat(TTR("Build %d is available (you have build %d).\n\n"), rel.build, SelfUpdater::get_build_id()));
				whats_new_text->add_text(rel.notes.is_empty() ? TTR("No release notes.") : rel.notes);
				whats_new->popup_centered();
				manual_check = false;
			} else if (SelfUpdater::get_mode() != SelfUpdater::MODE_AUTO) {
				toaster->popup_str(p_message + " " + TTR("Use Project > Tools > Check for GodotGit Updates to install it."));
			}
			break;
		case SelfUpdater::STATE_DOWNLOADING:
			if (manual_check && updater->get_progress() == 0.0) {
				toaster->popup_str(p_message);
			}
			break;
		case SelfUpdater::STATE_UP_TO_DATE:
			if (manual_check) {
				toaster->popup_str(p_message);
				manual_check = false;
			}
			break;
		case SelfUpdater::STATE_INSTALLED:
			toaster->popup_str(p_message, EditorToaster::SEVERITY_INFO);
			manual_check = false;
			break;
		case SelfUpdater::STATE_ERROR:
			if (manual_check) {
				toaster->popup_str(p_message, EditorToaster::SEVERITY_WARNING);
				manual_check = false;
			}
			break;
		default:
			break;
	}
}
