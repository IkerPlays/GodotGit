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

SelfUpdateEditorPlugin::SelfUpdateEditorPlugin() {
	updater = memnew(SelfUpdater);
	add_child(updater);
	updater->connect("state_changed", callable_mp(this, &SelfUpdateEditorPlugin::_on_state_changed));
}

void SelfUpdateEditorPlugin::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			add_tool_menu_item(TTR("Check for GodotGit Updates"), callable_mp(this, &SelfUpdateEditorPlugin::_check_now));
			callable_mp(this, &SelfUpdateEditorPlugin::_start).call_deferred();
		} break;

		case NOTIFICATION_EXIT_TREE: {
			remove_tool_menu_item(TTR("Check for GodotGit Updates"));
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
	updater->check_now(true);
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
			if (SelfUpdater::get_mode() != SelfUpdater::MODE_AUTO && !manual_check) {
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
