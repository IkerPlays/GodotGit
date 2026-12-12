/**************************************************************************/
/*  ai_assistant_dock.cpp                                                 */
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

#include "ai_assistant_dock.h"

#include "core/input/input_event.h"
#include "core/object/callable_mp.h"
#include "core/os/time.h"
#include "editor/ai_assistant/ai_assistant.h"
#include "editor/ai_assistant/ai_store.h"
#include "editor/ai_assistant/ai_tools.h"
#include "editor/editor_string_names.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/button.h"
#include "scene/gui/check_box.h"
#include "scene/gui/grid_container.h"
#include "scene/gui/item_list.h"
#include "scene/gui/label.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/menu_button.h"
#include "scene/gui/option_button.h"
#include "scene/gui/popup_menu.h"
#include "scene/gui/rich_text_label.h"
#include "scene/gui/spin_box.h"
#include "scene/gui/split_container.h"
#include "scene/gui/text_edit.h"

// ------------------------------------------------------------ Markdown -> BBCode

// Square brackets must never be read as BBCode tags.
static String _escape_bbcode(const String &p_text) {
	return p_text.replace("[", "[lb]");
}

static String _inline_markdown(const String &p_line) {
	String out;
	bool code = false;
	bool bold = false;
	for (int i = 0; i < p_line.length(); i++) {
		const char32_t c = p_line[i];
		if (c == '`') {
			code = !code;
			out += code ? "[code]" : "[/code]";
		} else if (!code && c == '*' && i + 1 < p_line.length() && p_line[i + 1] == '*') {
			bold = !bold;
			out += bold ? "[b]" : "[/b]";
			i++;
		} else if (c == '[') {
			out += "[lb]";
		} else {
			out += c;
		}
	}
	if (code) {
		out += "[/code]";
	}
	if (bold) {
		out += "[/b]";
	}
	return out;
}

// A small subset of Markdown (code blocks, inline code, bold, headings, bullets): enough for chat answers.
static String _markdown_to_bbcode(const String &p_text) {
	String out;
	bool fenced = false;
	for (const String &line : p_text.split("\n")) {
		const String stripped = line.strip_edges();
		if (stripped.begins_with("```")) {
			fenced = !fenced;
			out += fenced ? "[code]" : "[/code]\n";
			continue;
		}
		if (fenced) {
			out += _escape_bbcode(line) + "\n";
		} else if (stripped.begins_with("#")) {
			out += "[b]" + _inline_markdown(stripped.lstrip("# ")) + "[/b]\n";
		} else if (stripped.begins_with("- ") || stripped.begins_with("* ")) {
			out += String(U"  • ") + _inline_markdown(stripped.substr(2)) + "\n";
		} else {
			out += _inline_markdown(line) + "\n";
		}
	}
	if (fenced) {
		out += "[/code]";
	}
	return out.strip_edges(false, true);
}

// ================================================================ Providers dialog

AIProvidersDialog::AIProvidersDialog() {
	set_title(TTR("AI Providers"));
	set_ok_button_text(TTR("Save"));
}

void AIProvidersDialog::_notification(int p_what) {
}

void AIProvidersDialog::build() {
	HSplitContainer *split = memnew(HSplitContainer);
	add_child(split);

	// Left: the list of providers.
	VBoxContainer *left = memnew(VBoxContainer);
	left->set_custom_minimum_size(Size2(230, 0) * EDSCALE);
	split->add_child(left);
	list = memnew(ItemList);
	list->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	list->connect("item_selected", callable_mp(this, &AIProvidersDialog::_item_selected));
	left->add_child(list);
	HBoxContainer *list_buttons = memnew(HBoxContainer);
	left->add_child(list_buttons);
	add_button = memnew(MenuButton);
	add_button->set_text(TTR("Add"));
	add_button->set_flat(false);
	PopupMenu *add_menu = add_button->get_popup();
	for (int i = 0; i < AIProviderConfig::TYPE_MAX; i++) {
		add_menu->add_item(AIProviderConfig::type_label((AIProviderConfig::Type)i), i);
	}
	add_menu->connect("id_pressed", callable_mp(this, &AIProvidersDialog::_add_selected));
	list_buttons->add_child(add_button);
	remove_button = memnew(Button);
	remove_button->set_text(TTR("Remove"));
	remove_button->connect(SceneStringName(pressed), callable_mp(this, &AIProvidersDialog::_remove_pressed));
	list_buttons->add_child(remove_button);

	// Right: the form.
	VBoxContainer *right = memnew(VBoxContainer);
	right->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	right->set_custom_minimum_size(Size2(520, 0) * EDSCALE);
	split->add_child(right);

	GridContainer *grid = memnew(GridContainer);
	grid->set_columns(2);
	grid->add_theme_constant_override("h_separation", 12 * EDSCALE);
	right->add_child(grid);

	auto add_label = [&](const String &p_text) {
		Label *l = memnew(Label);
		l->set_text(p_text);
		grid->add_child(l);
		return l;
	};

	add_label(TTR("Name"));
	name_edit = memnew(LineEdit);
	name_edit->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	grid->add_child(name_edit);

	add_label(TTR("Type"));
	type_option = memnew(OptionButton);
	for (int i = 0; i < AIProviderConfig::TYPE_MAX; i++) {
		type_option->add_item(AIProviderConfig::type_label((AIProviderConfig::Type)i), i);
	}
	type_option->connect("item_selected", callable_mp(this, &AIProvidersDialog::_type_changed));
	grid->add_child(type_option);

	add_label(TTR("Server URL"));
	url_edit = memnew(LineEdit);
	url_edit->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	grid->add_child(url_edit);

	add_label(TTR("Model"));
	HBoxContainer *model_row = memnew(HBoxContainer);
	model_row->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	grid->add_child(model_row);
	model_edit = memnew(LineEdit);
	model_edit->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	model_row->add_child(model_edit);
	model_list = memnew(OptionButton);
	model_list->set_custom_minimum_size(Size2(160, 0) * EDSCALE);
	model_list->hide();
	model_list->connect("item_selected", callable_mp(this, &AIProvidersDialog::_model_picked));
	model_row->add_child(model_list);
	fetch_button = memnew(Button);
	fetch_button->set_text(TTR("Fetch models"));
	fetch_button->connect(SceneStringName(pressed), callable_mp(this, &AIProvidersDialog::_fetch_pressed));
	model_row->add_child(fetch_button);

	add_label(TTR("API key"))->set_v_size_flags(Control::SIZE_SHRINK_BEGIN);
	VBoxContainer *key_box = memnew(VBoxContainer);
	key_box->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	grid->add_child(key_box);
	key_edit = memnew(LineEdit);
	key_edit->set_secret(true);
	key_box->add_child(key_edit);
	key_hint = memnew(Label);
	key_hint->set_modulate(Color(1, 1, 1, 0.6));
	key_hint->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	key_hint->set_custom_minimum_size(Size2(420, 0) * EDSCALE);
	key_box->add_child(key_hint);

	tokens_label = add_label(TTR("Max output tokens"));
	tokens_spin = memnew(SpinBox);
	tokens_spin->set_min(256);
	tokens_spin->set_max(128000);
	tokens_spin->set_step(256);
	tokens_spin->set_value(8192);
	grid->add_child(tokens_spin);

	HBoxContainer *actions = memnew(HBoxContainer);
	right->add_child(actions);
	test_button = memnew(Button);
	test_button->set_text(TTR("Test connection"));
	test_button->connect(SceneStringName(pressed), callable_mp(this, &AIProvidersDialog::_test_pressed));
	actions->add_child(test_button);
	use_button = memnew(Button);
	use_button->set_text(TTR("Use this provider"));
	use_button->connect(SceneStringName(pressed), callable_mp(this, &AIProvidersDialog::_use_pressed));
	actions->add_child(use_button);

	result_label = memnew(Label);
	result_label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	result_label->set_custom_minimum_size(Size2(480, 0) * EDSCALE);
	right->add_child(result_label);

	Label *privacy = memnew(Label);
	privacy->set_text(TTR("API keys are stored only in your editor configuration folder (readable by your user only), never in the project. Your messages and the project files the assistant reads are sent to the provider you choose."));
	privacy->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	privacy->set_custom_minimum_size(Size2(480, 0) * EDSCALE);
	privacy->set_modulate(Color(1, 1, 1, 0.6));
	right->add_child(privacy);

	connect(SceneStringName(confirmed), callable_mp(this, &AIProvidersDialog::_confirmed));
}

void AIProvidersDialog::open() {
	working = assistant->get_providers();
	selected_id = assistant->get_selected_provider_id();
	current = 0;
	for (int i = 0; i < working.size(); i++) {
		if (working[i].id == selected_id) {
			current = i;
		}
	}
	result_label->set_text(String());
	model_list->hide();
	_refresh_list();
	_load_form();
	popup_centered_clamped(Size2i(900, 520) * EDSCALE, 0.9);
}

void AIProvidersDialog::_refresh_list() {
	list->clear();
	for (int i = 0; i < working.size(); i++) {
		String label = working[i].name.is_empty() ? working[i].id : working[i].name;
		if (working[i].id == selected_id) {
			label += String(U"  ✓");
		}
		list->add_item(label);
	}
	if (current >= 0 && current < working.size()) {
		list->select(current);
	}
	remove_button->set_disabled(working.size() <= 1);
}

void AIProvidersDialog::_load_form() {
	loading_form = true;
	const bool has = current >= 0 && current < working.size();
	name_edit->set_editable(has);
	url_edit->set_editable(has);
	model_edit->set_editable(has);
	key_edit->set_editable(has);
	type_option->set_disabled(!has);
	test_button->set_disabled(!has);
	fetch_button->set_disabled(!has);
	use_button->set_disabled(!has);
	if (has) {
		const AIProviderConfig &p = working[current];
		name_edit->set_text(p.name);
		type_option->select(p.type);
		url_edit->set_text(p.base_url);
		url_edit->set_placeholder(p.type == AIProviderConfig::TYPE_CUSTOM ? String("http://localhost:11434/v1") : AIProviderConfig::default_base_url(p.type));
		model_edit->set_text(p.model);
		key_edit->set_text(p.api_key);
		tokens_spin->set_value(p.max_tokens);
		tokens_label->set_visible(p.type == AIProviderConfig::TYPE_ANTHROPIC);
		tokens_spin->set_visible(p.type == AIProviderConfig::TYPE_ANTHROPIC);
		switch (p.type) {
			case AIProviderConfig::TYPE_OPENAI:
				key_hint->set_text(TTR("From platform.openai.com. If left empty, the OPENAI_API_KEY environment variable is used."));
				break;
			case AIProviderConfig::TYPE_ANTHROPIC:
				key_hint->set_text(TTR("From console.anthropic.com. If left empty, the ANTHROPIC_API_KEY environment variable is used."));
				break;
			case AIProviderConfig::TYPE_GEMINI:
				key_hint->set_text(TTR("From aistudio.google.com. If left empty, the GEMINI_API_KEY environment variable is used."));
				break;
			default:
				key_hint->set_text(TTR("Optional for local servers (Ollama, LM Studio). Use any server that offers the OpenAI chat completions API: set its URL ending in /v1."));
				break;
		}
	} else {
		name_edit->set_text(String());
		url_edit->set_text(String());
		model_edit->set_text(String());
		key_edit->set_text(String());
	}
	loading_form = false;
}

void AIProvidersDialog::_commit_form() {
	if (current < 0 || current >= working.size()) {
		return;
	}
	AIProviderConfig &p = working.write[current];
	p.name = name_edit->get_text().strip_edges();
	p.type = (AIProviderConfig::Type)type_option->get_selected();
	p.base_url = url_edit->get_text().strip_edges();
	p.model = model_edit->get_text().strip_edges();
	p.api_key = key_edit->get_text().strip_edges();
	p.max_tokens = (int)tokens_spin->get_value();
}

void AIProvidersDialog::_item_selected(int p_index) {
	_commit_form();
	current = p_index;
	model_list->hide();
	result_label->set_text(String());
	_refresh_list();
	_load_form();
}

void AIProvidersDialog::_add_selected(int p_id) {
	_commit_form();
	AIProviderConfig c;
	c.id = AIStore::new_id("prov");
	c.type = (AIProviderConfig::Type)p_id;
	c.name = AIProviderConfig::type_label(c.type);
	c.model = AIProviderConfig::default_model(c.type);
	working.push_back(c);
	current = working.size() - 1;
	model_list->hide();
	_refresh_list();
	_load_form();
}

void AIProvidersDialog::_remove_pressed() {
	if (current < 0 || working.size() <= 1) {
		return;
	}
	const String removed = working[current].id;
	working.remove_at(current);
	if (selected_id == removed) {
		selected_id = working[0].id;
	}
	current = MIN(current, working.size() - 1);
	_refresh_list();
	_load_form();
}

void AIProvidersDialog::_type_changed(int p_index) {
	if (loading_form || current < 0) {
		return;
	}
	const AIProviderConfig::Type old_type = working[current].type;
	_commit_form();
	// Switching the type: replace the old default model with the new type's one.
	if (working[current].model.is_empty() || working[current].model == AIProviderConfig::default_model(old_type)) {
		working.write[current].model = AIProviderConfig::default_model(working[current].type);
	}
	_load_form();
}

void AIProvidersDialog::_model_picked(int p_index) {
	model_edit->set_text(model_list->get_item_text(p_index));
}

void AIProvidersDialog::_show_result(const String &p_text, bool p_error) {
	result_label->set_text(p_text);
	const StringName color_name = p_error ? SNAME("error_color") : SNAME("success_color");
	result_label->add_theme_color_override(SceneStringName(font_color), get_theme_color(color_name, EditorStringName(Editor)));
}

void AIProvidersDialog::_fetch_pressed() {
	_commit_form();
	_show_result(TTR("Fetching models..."), false);
	ObjectID id = get_instance_id();
	const AIProviderConfig cfg = working[current];
	assistant->fetch_models(cfg, [id, this](const Vector<String> &p_models, const String &p_error) {
		if (!ObjectDB::get_instance(id)) {
			return;
		}
		if (!p_error.is_empty()) {
			_show_result(p_error, true);
			return;
		}
		model_list->clear();
		for (const String &m : p_models) {
			model_list->add_item(m);
		}
		model_list->set_visible(!p_models.is_empty());
		_show_result(vformat(TTR("%d model(s) available. Pick one from the list."), p_models.size()), false);
	});
}

void AIProvidersDialog::_test_pressed() {
	_commit_form();
	_show_result(TTR("Testing..."), false);
	ObjectID id = get_instance_id();
	assistant->test_provider(working[current], [id, this](const String &p_error) {
		if (!ObjectDB::get_instance(id)) {
			return;
		}
		_show_result(p_error.is_empty() ? TTR("Connection works.") : p_error, !p_error.is_empty());
	});
}

void AIProvidersDialog::_use_pressed() {
	_commit_form();
	if (current >= 0) {
		selected_id = working[current].id;
		_refresh_list();
	}
}

void AIProvidersDialog::_confirmed() {
	_commit_form();
	if (!working.is_empty()) {
		assistant->set_providers(working, selected_id);
	}
}

// ===================================================================== The dock

AIAssistantDock::AIAssistantDock() {
	set_name(TTRC("AI"));
	set_custom_minimum_size(Size2(0, 300 * EDSCALE));
	set_v_size_flags(Control::SIZE_EXPAND_FILL);
}

void AIAssistantDock::_notification(int p_what) {
	if (p_what == NOTIFICATION_THEME_CHANGED && transcript) {
		_rebuild_transcript();
	}
}

void AIAssistantDock::build() {
	// Top bar.
	HBoxContainer *top = memnew(HBoxContainer);
	add_child(top);
	chat_picker = memnew(OptionButton);
	chat_picker->set_custom_minimum_size(Size2(220, 0) * EDSCALE);
	chat_picker->set_fit_to_longest_item(false);
	chat_picker->connect("item_selected", callable_mp(this, &AIAssistantDock::_chat_selected));
	top->add_child(chat_picker);
	new_chat_button = memnew(Button);
	new_chat_button->set_text(TTR("New chat"));
	new_chat_button->connect(SceneStringName(pressed), callable_mp(this, &AIAssistantDock::_new_chat));
	top->add_child(new_chat_button);
	delete_chat_button = memnew(Button);
	delete_chat_button->set_text(TTR("Delete chat"));
	delete_chat_button->connect(SceneStringName(pressed), callable_mp(this, &AIAssistantDock::_delete_chat));
	top->add_child(delete_chat_button);
	Control *spacer = memnew(Control);
	spacer->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	top->add_child(spacer);
	provider_picker = memnew(OptionButton);
	provider_picker->set_custom_minimum_size(Size2(180, 0) * EDSCALE);
	provider_picker->connect("item_selected", callable_mp(this, &AIAssistantDock::_provider_selected));
	top->add_child(provider_picker);
	model_edit = memnew(LineEdit);
	model_edit->set_custom_minimum_size(Size2(200, 0) * EDSCALE);
	model_edit->set_placeholder(TTR("model"));
	model_edit->connect(SceneStringName(text_submitted), callable_mp(this, &AIAssistantDock::_model_submitted));
	model_edit->connect("focus_exited", callable_mp(this, &AIAssistantDock::_model_submitted).bind(String()));
	top->add_child(model_edit);
	settings_button = memnew(Button);
	settings_button->set_text(TTR("Providers..."));
	settings_button->connect(SceneStringName(pressed), callable_mp(this, &AIAssistantDock::_open_settings));
	top->add_child(settings_button);

	// Transcript.
	transcript = memnew(RichTextLabel);
	transcript->set_use_bbcode(true);
	transcript->set_selection_enabled(true);
	transcript->set_scroll_follow(true);
	transcript->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	add_child(transcript);

	// Approval box (only when "ask before changing files" is on).
	approval_box = memnew(VBoxContainer);
	approval_box->hide();
	add_child(approval_box);
	approval_preview = memnew(RichTextLabel);
	approval_preview->set_custom_minimum_size(Size2(0, 90 * EDSCALE));
	approval_box->add_child(approval_preview);
	HBoxContainer *approval_buttons = memnew(HBoxContainer);
	approval_box->add_child(approval_buttons);
	approve_button = memnew(Button);
	approve_button->set_text(TTR("Apply change"));
	approve_button->connect(SceneStringName(pressed), callable_mp(assistant, &AIAssistant::resolve_pending).bind(true));
	approval_buttons->add_child(approve_button);
	reject_button = memnew(Button);
	reject_button->set_text(TTR("Reject"));
	reject_button->connect(SceneStringName(pressed), callable_mp(assistant, &AIAssistant::resolve_pending).bind(false));
	approval_buttons->add_child(reject_button);

	// Input.
	HBoxContainer *input_row = memnew(HBoxContainer);
	add_child(input_row);
	input = memnew(TextEdit);
	input->set_custom_minimum_size(Size2(0, 70 * EDSCALE));
	input->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	input->set_line_wrapping_mode(TextEdit::LINE_WRAPPING_BOUNDARY);
	input->set_placeholder(TTR("Ask for changes to your game... (Enter to send, Shift+Enter for a new line)"));
	input->connect(SceneStringName(gui_input), callable_mp(this, &AIAssistantDock::_input_gui_input));
	input_row->add_child(input);
	VBoxContainer *send_box = memnew(VBoxContainer);
	input_row->add_child(send_box);
	send_button = memnew(Button);
	send_button->set_text(TTR("Send"));
	send_button->connect(SceneStringName(pressed), callable_mp(this, &AIAssistantDock::_send_pressed));
	send_box->add_child(send_button);
	stop_button = memnew(Button);
	stop_button->set_text(TTR("Stop"));
	stop_button->connect(SceneStringName(pressed), callable_mp(assistant, &AIAssistant::stop));
	send_box->add_child(stop_button);
	retry_button = memnew(Button);
	retry_button->set_text(TTR("Retry"));
	retry_button->connect(SceneStringName(pressed), callable_mp(assistant, &AIAssistant::retry));
	send_box->add_child(retry_button);

	// Footer.
	HBoxContainer *bottom = memnew(HBoxContainer);
	add_child(bottom);
	ask_check = memnew(CheckBox);
	ask_check->set_text(TTR("Ask before changing files"));
	ask_check->connect(SceneStringName(toggled), callable_mp(this, &AIAssistantDock::_ask_toggled));
	bottom->add_child(ask_check);
	undo_button = memnew(Button);
	undo_button->set_text(TTR("Undo last AI changes"));
	undo_button->connect(SceneStringName(pressed), callable_mp(this, &AIAssistantDock::_undo_pressed));
	bottom->add_child(undo_button);
	status_label = memnew(Label);
	status_label->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	status_label->set_horizontal_alignment(HORIZONTAL_ALIGNMENT_RIGHT);
	status_label->set_modulate(Color(1, 1, 1, 0.7));
	bottom->add_child(status_label);

	providers_dialog = memnew(AIProvidersDialog);
	providers_dialog->set_assistant(assistant);
	providers_dialog->build();
	add_child(providers_dialog);

	assistant->connect("providers_changed", callable_mp(this, &AIAssistantDock::_refresh_providers));
	assistant->connect("chat_changed", callable_mp(this, &AIAssistantDock::_refresh_chats));
	assistant->connect("message_added", callable_mp(this, &AIAssistantDock::_on_message_added));
	assistant->connect("busy_changed", callable_mp(this, &AIAssistantDock::_on_busy_changed));
	assistant->connect("approval_requested", callable_mp(this, &AIAssistantDock::_on_approval_requested));

	ask_check->set_pressed_no_signal(assistant->get_ask_before_changes());
	_refresh_providers();
	_refresh_chats();
}

// ------------------------------------------------------------------- Refreshing

void AIAssistantDock::_refresh_chats() {
	updating_ui = true;
	chat_picker->clear();
	const AIChat &chat = assistant->get_chat();
	bool found = false;
	int selected = 0;
	const Vector<Dictionary> chats = assistant->list_chats();
	// The open chat is listed even before its first message is saved.
	for (const Dictionary &c : chats) {
		found = found || String(c.get("id", "")) == chat.id;
	}
	int index = 0;
	if (!found) {
		chat_picker->add_item(TTR("New chat"));
		chat_picker->set_item_metadata(0, chat.id);
		index = 1;
	}
	for (const Dictionary &c : chats) {
		String title = c.get("title", "");
		chat_picker->add_item(title.is_empty() ? TTR("New chat") : title);
		chat_picker->set_item_metadata(index, c.get("id", ""));
		if (String(c.get("id", "")) == chat.id) {
			selected = index;
		}
		index++;
	}
	chat_picker->select(selected);
	updating_ui = false;
	_rebuild_transcript();
	_update_buttons();
}

void AIAssistantDock::_refresh_providers() {
	updating_ui = true;
	provider_picker->clear();
	int selected = 0;
	const Vector<AIProviderConfig> &providers = assistant->get_providers();
	for (int i = 0; i < providers.size(); i++) {
		provider_picker->add_item(providers[i].name.is_empty() ? providers[i].id : providers[i].name);
		provider_picker->set_item_metadata(i, providers[i].id);
		if (providers[i].id == assistant->get_selected_provider_id()) {
			selected = i;
		}
	}
	if (!providers.is_empty()) {
		provider_picker->select(selected);
	}
	model_edit->set_text(assistant->get_effective_model());
	updating_ui = false;
}

void AIAssistantDock::_rebuild_transcript() {
	const Color accent = get_theme_color(SNAME("accent_color"), EditorStringName(Editor));
	const Color error = get_theme_color(SNAME("error_color"), EditorStringName(Editor));
	const Color dim = get_theme_color(SNAME("disabled_font_color"), EditorStringName(Editor));
	const String accent_hex = accent.to_html(false);
	const String error_hex = error.to_html(false);
	const String dim_hex = dim.to_html(false);

	transcript->clear();
	const AIChat &chat = assistant->get_chat();
	if (chat.messages.is_empty()) {
		transcript->append_text(vformat("[color=#%s]%s[/color]", dim_hex, TTR("Ask the assistant to build or change something in your game. It can read your project and create or edit scripts, scenes and resources. You can undo what it changes.")));
		return;
	}
	for (const AIMessage &m : chat.messages) {
		switch (m.role) {
			case AIMessage::ROLE_USER:
				transcript->append_text(vformat("[b][color=#%s]%s[/color][/b]\n%s\n\n", accent_hex, TTR("You"), _escape_bbcode(m.text)));
				break;
			case AIMessage::ROLE_ASSISTANT: {
				String head = m.provider_name.is_empty() ? TTR("Assistant") : m.provider_name;
				if (!m.model.is_empty()) {
					head += "  [color=#" + dim_hex + "]" + _escape_bbcode(m.model) + "[/color]";
				}
				String body;
				if (!m.text.strip_edges().is_empty()) {
					body += _markdown_to_bbcode(m.text) + "\n";
				}
				for (const AIToolCall &c : m.tool_calls) {
					body += vformat("[color=#%s]%s %s[/color]\n", dim_hex, String(U"›"), _escape_bbcode(AITools::describe_call(c)));
				}
				transcript->append_text(vformat("[b]%s[/b]\n%s\n", head, body));
			} break;
			case AIMessage::ROLE_TOOL: {
				String line = m.text.get_slice("\n", 0);
				if (line.length() > 160) {
					line = line.substr(0, 160) + "...";
				}
				transcript->append_text(vformat("[color=#%s]   %s[/color]\n", m.is_error ? error_hex : dim_hex, _escape_bbcode(line)));
			} break;
			case AIMessage::ROLE_NOTICE:
				transcript->append_text(vformat("[color=#%s][i]%s[/i][/color]\n\n", m.is_error ? error_hex : dim_hex, _escape_bbcode(m.text)));
				break;
		}
	}
}

void AIAssistantDock::_update_buttons() {
	const bool busy = assistant->is_busy();
	send_button->set_disabled(busy);
	stop_button->set_disabled(!busy);
	new_chat_button->set_disabled(busy);
	delete_chat_button->set_disabled(busy);
	chat_picker->set_disabled(busy);
	provider_picker->set_disabled(busy);
	undo_button->set_disabled(busy || !assistant->can_undo());
	approval_box->set_visible(assistant->is_waiting_approval());
	const AIChat &chat = assistant->get_chat();
	const bool last_is_error = !chat.messages.is_empty() && chat.messages[chat.messages.size() - 1].role == AIMessage::ROLE_NOTICE && chat.messages[chat.messages.size() - 1].is_error;
	retry_button->set_visible(!busy && last_is_error && chat.messages.size() > 1);
}

// ----------------------------------------------------------------------- Actions

void AIAssistantDock::_chat_selected(int p_index) {
	if (updating_ui) {
		return;
	}
	assistant->open_chat(chat_picker->get_item_metadata(p_index));
}

void AIAssistantDock::_new_chat() {
	assistant->new_chat();
}

void AIAssistantDock::_delete_chat() {
	assistant->delete_current_chat();
}

void AIAssistantDock::_provider_selected(int p_index) {
	if (updating_ui) {
		return;
	}
	assistant->select_provider(provider_picker->get_item_metadata(p_index));
}

void AIAssistantDock::_model_submitted(const String &p_text) {
	if (updating_ui) {
		return;
	}
	assistant->set_chat_model(model_edit->get_text());
}

void AIAssistantDock::_open_settings() {
	providers_dialog->open();
}

void AIAssistantDock::_send_pressed() {
	const String text = input->get_text().strip_edges();
	if (text.is_empty() || assistant->is_busy()) {
		return;
	}
	assistant->set_chat_model(model_edit->get_text());
	input->clear();
	assistant->send_message(text);
}

void AIAssistantDock::_input_gui_input(const Ref<InputEvent> &p_event) {
	const Ref<InputEventKey> k = p_event;
	if (k.is_valid() && k->is_pressed() && !k->is_echo() && (k->get_keycode() == Key::ENTER || k->get_keycode() == Key::KP_ENTER) && !k->is_shift_pressed()) {
		input->accept_event();
		_send_pressed();
	}
}

void AIAssistantDock::_undo_pressed() {
	const String result = assistant->undo_last_turn();
	status_label->set_text(result);
}

void AIAssistantDock::_ask_toggled(bool p_pressed) {
	assistant->set_ask_before_changes(p_pressed);
}

// ------------------------------------------------------------------------ Signals

void AIAssistantDock::_on_message_added(int p_index) {
	// The first message of a chat also changes the chat list (its title).
	if (assistant->get_chat().messages.size() == 1) {
		_refresh_chats();
		return;
	}
	_rebuild_transcript();
	_update_buttons();
}

void AIAssistantDock::_on_busy_changed(bool p_busy, const String &p_status) {
	status_label->set_text(p_status);
	_update_buttons();
}

void AIAssistantDock::_on_approval_requested(const String &p_preview) {
	approval_preview->clear();
	approval_preview->append_text("[code]" + _escape_bbcode(p_preview) + "[/code]");
	_update_buttons();
}
