/**************************************************************************/
/*  ai_assistant_dock.h                                                   */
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

#include "editor/ai_assistant/ai_types.h"
#include "scene/gui/box_container.h"
#include "scene/gui/dialogs.h"

class AIAssistant;
class Button;
class CheckBox;
class GridContainer;
class ItemList;
class Label;
class LineEdit;
class MenuButton;
class OptionButton;
class RichTextLabel;
class SpinBox;
class TextEdit;
class InputEvent;

// Dialog to add, edit and remove AI providers (ChatGPT, Claude, Gemini and any OpenAI-compatible server).
class AIProvidersDialog : public ConfirmationDialog {
	GDCLASS(AIProvidersDialog, ConfirmationDialog);

	AIAssistant *assistant = nullptr;
	Vector<AIProviderConfig> working;
	String selected_id; // Provider used by the chat.
	int current = -1;
	bool loading_form = false;

	ItemList *list = nullptr;
	MenuButton *add_button = nullptr;
	Button *remove_button = nullptr;
	LineEdit *name_edit = nullptr;
	OptionButton *type_option = nullptr;
	LineEdit *url_edit = nullptr;
	LineEdit *model_edit = nullptr;
	OptionButton *model_list = nullptr;
	Button *fetch_button = nullptr;
	LineEdit *key_edit = nullptr;
	Label *key_hint = nullptr;
	SpinBox *tokens_spin = nullptr;
	Label *tokens_label = nullptr;
	Button *test_button = nullptr;
	Label *result_label = nullptr;
	Button *use_button = nullptr;

	void _refresh_list();
	void _load_form();
	void _commit_form();
	void _item_selected(int p_index);
	void _add_selected(int p_id);
	void _remove_pressed();
	void _type_changed(int p_index);
	void _model_picked(int p_index);
	void _fetch_pressed();
	void _test_pressed();
	void _use_pressed();
	void _confirmed();
	void _show_result(const String &p_text, bool p_error);

protected:
	void _notification(int p_what);

public:
	void set_assistant(AIAssistant *p_assistant) { assistant = p_assistant; }
	void build();
	void open();

	AIProvidersDialog();
};

// Bottom panel "AI": chat with the model, which can read and change the project through tools.
class AIAssistantDock : public VBoxContainer {
	GDCLASS(AIAssistantDock, VBoxContainer);

	AIAssistant *assistant = nullptr;
	AIProvidersDialog *providers_dialog = nullptr;

	OptionButton *chat_picker = nullptr;
	Button *new_chat_button = nullptr;
	Button *delete_chat_button = nullptr;
	OptionButton *provider_picker = nullptr;
	LineEdit *model_edit = nullptr;
	Button *settings_button = nullptr;
	RichTextLabel *transcript = nullptr;
	VBoxContainer *approval_box = nullptr;
	RichTextLabel *approval_preview = nullptr;
	Button *approve_button = nullptr;
	Button *reject_button = nullptr;
	TextEdit *input = nullptr;
	Button *send_button = nullptr;
	Button *stop_button = nullptr;
	Button *retry_button = nullptr;
	CheckBox *ask_check = nullptr;
	Button *undo_button = nullptr;
	Label *status_label = nullptr;
	bool updating_ui = false;

	void _refresh_chats();
	void _refresh_providers();
	void _rebuild_transcript();
	void _update_buttons();

	void _chat_selected(int p_index);
	void _new_chat();
	void _delete_chat();
	void _provider_selected(int p_index);
	void _model_submitted(const String &p_text);
	void _open_settings();
	void _send_pressed();
	void _input_gui_input(const Ref<InputEvent> &p_event);
	void _undo_pressed();
	void _ask_toggled(bool p_pressed);

	void _on_message_added(int p_index);
	void _on_busy_changed(bool p_busy, const String &p_status);
	void _on_approval_requested(const String &p_preview);

protected:
	void _notification(int p_what);

public:
	void set_assistant(AIAssistant *p_assistant) { assistant = p_assistant; }
	void build();

	AIAssistantDock();
};
