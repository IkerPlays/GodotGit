/**************************************************************************/
/*  self_update_plugin.h                                                  */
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

#include "editor/plugins/editor_plugin.h"

class ConfirmationDialog;
class ItemList;
class RichTextLabel;
class SelfUpdater;

// Built-in editor plugin: runs the GodotGit self-updater inside the editor and tells about it with toasts.
// (The Project Manager has its own UI for the same updater, see EngineUpdateLabel.)
class SelfUpdateEditorPlugin : public EditorPlugin {
	GDCLASS(SelfUpdateEditorPlugin, EditorPlugin);

	SelfUpdater *updater = nullptr;
	bool manual_check = false;

	ConfirmationDialog *whats_new = nullptr;
	RichTextLabel *whats_new_text = nullptr;
	ConfirmationDialog *older = nullptr;
	ItemList *older_list = nullptr;

	void _install_confirmed();
	void _open_older();
	void _older_listed();
	void _install_older();

	void _on_state_changed(int p_state, const String &p_message);
	void _check_now();
	void _start();

protected:
	void _notification(int p_what);

public:
	virtual String get_plugin_name() const override { return "SelfUpdate"; }

	SelfUpdateEditorPlugin();
};
