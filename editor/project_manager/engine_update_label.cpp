/**************************************************************************/
/*  engine_update_label.cpp                                               */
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

#include "engine_update_label.h"

#include "core/object/callable_mp.h"
#include "core/os/os.h"
#include "editor/editor_string_names.h"
#include "editor/self_update/self_update.h"
#include "editor/settings/editor_settings.h"
#include "scene/main/scene_tree.h"
#include "scene/main/timer.h"

bool EngineUpdateLabel::_can_check_updates() const {
	return SelfUpdater::is_online_allowed() && SelfUpdater::get_mode() != SelfUpdater::MODE_DISABLED;
}

void EngineUpdateLabel::_show_offline() {
	applying_theme = true;
	offline = true;
	current_state = -1;
	current_message = TTRC("Offline mode, update checks disabled.");
	set_text(TTR(current_message));
	set_disabled(false);
	add_theme_color_override(SceneStringName(font_color), theme_cache.disabled_color);
	set_tooltip_text(TTR("Click to open the quick settings."));
	applying_theme = false;
}

void EngineUpdateLabel::_on_state_changed(int p_state, const String &p_message) {
	offline = false;
	current_state = p_state;
	current_message = p_message;
	_apply_state();
}

void EngineUpdateLabel::_apply_state() {
	applying_theme = true;
	set_text(current_message);
	set_tooltip_text(String());
	Color color = theme_cache.default_color;
	bool clickable = false;
	switch ((SelfUpdater::State)current_state) {
		case SelfUpdater::STATE_AVAILABLE:
			color = theme_cache.update_color;
			clickable = true;
			set_tooltip_text(TTR("Click to download and install the update."));
			break;
		case SelfUpdater::STATE_ERROR:
			color = theme_cache.error_color;
			clickable = true;
			set_tooltip_text(TTR("An error has occurred. Click to try again."));
			break;
		case SelfUpdater::STATE_INSTALLED:
			color = theme_cache.update_color;
			break;
		default:
			color = theme_cache.disabled_color;
			break;
	}
	add_theme_color_override(SceneStringName(font_color), color);
	set_disabled(!clickable);
	applying_theme = false;
}

void EngineUpdateLabel::_on_installed(int p_build) {
#ifndef ANDROID_ENABLED
	// Nothing is open in the Project Manager, so it is safe to restart into the new version right away.
	restart_timer->start(2.0);
#endif
}

void EngineUpdateLabel::_restart() {
	const List<String> args = OS::get_singleton()->get_cmdline_args();
	const String exe = updater->get_installed_executable();
	if (!exe.is_empty()) {
		// Start the new version explicitly: the running program's own path may now point at the renamed old file.
		OS::get_singleton()->create_process(exe, args);
	} else {
		OS::get_singleton()->set_restart_on_exit(true, args);
	}
	get_tree()->quit();
}

void EngineUpdateLabel::_notification(int p_what) {
	switch (p_what) {
		case EditorSettings::NOTIFICATION_EDITOR_SETTINGS_CHANGED: {
			if (!EditorSettings::get_singleton()->check_changed_settings_in_group("network/connection")) {
				break;
			}
			if (_can_check_updates()) {
				updater->start();
				updater->check_now(SelfUpdater::get_mode() == SelfUpdater::MODE_AUTO);
			} else {
				_show_offline();
			}
		} break;

		case NOTIFICATION_THEME_CHANGED: {
			if (applying_theme) {
				break; // Our own color override triggers this notification again.
			}
			theme_cache.default_color = get_theme_color(SceneStringName(font_color), "Button");
			theme_cache.disabled_color = get_theme_color("font_disabled_color", "Button");
			theme_cache.error_color = get_theme_color("error_color", EditorStringName(Editor));
			theme_cache.update_color = get_theme_color("warning_color", EditorStringName(Editor));
			if (offline) {
				_show_offline();
			} else if (!current_message.is_empty()) {
				_apply_state();
			}
		} break;

		case NOTIFICATION_READY: {
			if (_can_check_updates()) {
				updater->start();
				updater->check_now(SelfUpdater::get_mode() == SelfUpdater::MODE_AUTO);
			} else if (SelfUpdater::get_build_id() == 0 && SelfUpdater::is_online_allowed()) {
				updater->start(); // Reports "development build".
			} else {
				_show_offline();
			}
		} break;
	}
}

void EngineUpdateLabel::_bind_methods() {
	ADD_SIGNAL(MethodInfo("offline_clicked"));
}

void EngineUpdateLabel::pressed() {
	if (offline) {
		emit_signal("offline_clicked");
		return;
	}
	switch ((SelfUpdater::State)current_state) {
		case SelfUpdater::STATE_AVAILABLE: {
			updater->install_available();
		} break;

		case SelfUpdater::STATE_ERROR: {
			updater->check_now(true);
		} break;

		default: {
		}
	}
}

EngineUpdateLabel::EngineUpdateLabel() {
	set_underline_mode(UNDERLINE_MODE_ON_HOVER);
	set_auto_translate_mode(AUTO_TRANSLATE_MODE_DISABLED);

	updater = memnew(SelfUpdater);
	add_child(updater);
	updater->connect("state_changed", callable_mp(this, &EngineUpdateLabel::_on_state_changed));
	updater->connect("installed", callable_mp(this, &EngineUpdateLabel::_on_installed));

	restart_timer = memnew(Timer);
	restart_timer->set_one_shot(true);
	restart_timer->connect("timeout", callable_mp(this, &EngineUpdateLabel::_restart));
	add_child(restart_timer);
}
