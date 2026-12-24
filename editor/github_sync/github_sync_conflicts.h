/**************************************************************************/
/*  github_sync_conflicts.h                                               */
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

#include "scene/gui/dialogs.h"

class GitHubSync;
class ItemList;
class RichTextLabel;
class Button;

// Lists the conflicts the sync kept aside in .godotgit/conflicts/ and lets the user compare the two
// versions line by line and choose which one the project keeps.
class GitHubSyncConflictDialog : public AcceptDialog {
	GDCLASS(GitHubSyncConflictDialog, AcceptDialog);

	struct Entry {
		String stamp;
		String path; // Project-relative path of the conflicted file.
		String aside; // "local" or "remote": which version was set aside.
		String aside_file; // Absolute res:// path of the set-aside copy.
	};

	GitHubSync *sync = nullptr;
	ItemList *list = nullptr;
	RichTextLabel *diff = nullptr;
	Button *use_other_button = nullptr;
	Button *keep_button = nullptr;
	Vector<Entry> entries;

	void _scan();
	void _selected(int p_index);
	void _use_other();
	void _keep_current();
	void _remove_entry(int p_index);
	String _diff_text(const Entry &p_entry) const;

public:
	// Number of unresolved conflicts kept on disk for the current project.
	static int count_conflicts();

	void popup_conflicts();
	void set_sync(GitHubSync *p_sync) { sync = p_sync; }
	GitHubSyncConflictDialog();
};
