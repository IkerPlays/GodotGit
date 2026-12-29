/**************************************************************************/
/*  ai_assistant.cpp                                                      */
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

#include "ai_assistant.h"

#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "core/io/json.h"
#include "core/object/callable_mp.h"
#include "core/os/time.h"
#include "editor/ai_assistant/ai_providers.h"
#include "editor/ai_assistant/ai_tools.h"

AIAssistant *AIAssistant::singleton = nullptr;

AIAssistant::AIAssistant() {
	singleton = this;
	http = memnew(AIHttp);
	add_child(http);
}

AIAssistant::~AIAssistant() {
	if (singleton == this) {
		singleton = nullptr;
	}
}

void AIAssistant::_bind_methods() {
	ADD_SIGNAL(MethodInfo("providers_changed"));
	ADD_SIGNAL(MethodInfo("chat_changed"));
	ADD_SIGNAL(MethodInfo("message_added", PropertyInfo(Variant::INT, "index")));
	ADD_SIGNAL(MethodInfo("busy_changed", PropertyInfo(Variant::BOOL, "busy"), PropertyInfo(Variant::STRING, "status")));
	ADD_SIGNAL(MethodInfo("approval_requested", PropertyInfo(Variant::STRING, "preview")));
	ADD_SIGNAL(MethodInfo("run_finished", PropertyInfo(Variant::STRING, "summary")));
}

void AIAssistant::start() {
	AIStore::load_providers(providers, selected_provider_id);
	const Dictionary settings = AIStore::load_settings();
	ask_before_changes = settings.get("ask_before_changes", false);

	// Reopen the most recent chat of this project, or start a new one.
	const Vector<Dictionary> chats = AIStore::list_chats();
	if (!chats.is_empty() && AIStore::load_chat(chats[0].get("id", ""), chat)) {
		if (!chat.provider_id.is_empty()) {
			for (const AIProviderConfig &p : providers) {
				if (p.id == chat.provider_id) {
					selected_provider_id = p.id;
				}
			}
		}
	} else {
		new_chat();
	}
	emit_signal("providers_changed");
	emit_signal("chat_changed");
}

// ------------------------------------------------------------------- Providers

AIProviderConfig AIAssistant::get_selected_provider() const {
	for (const AIProviderConfig &p : providers) {
		if (p.id == selected_provider_id) {
			return p;
		}
	}
	return providers.is_empty() ? AIProviderConfig() : providers[0];
}

AIProviderConfig AIAssistant::_effective_provider() const {
	AIProviderConfig cfg = get_selected_provider();
	if (!chat.model.strip_edges().is_empty() && chat.provider_id == cfg.id) {
		cfg.model = chat.model.strip_edges();
	}
	return cfg;
}

void AIAssistant::set_providers(const Vector<AIProviderConfig> &p_providers, const String &p_selected_id) {
	providers = p_providers;
	selected_provider_id = p_selected_id;
	AIStore::save_providers(providers, selected_provider_id);
	emit_signal("providers_changed");
}

void AIAssistant::select_provider(const String &p_id) {
	if (p_id == selected_provider_id || busy) {
		return;
	}
	selected_provider_id = p_id;
	chat.provider_id = p_id;
	chat.model = String();
	AIStore::save_providers(providers, selected_provider_id);
	if (!chat.messages.is_empty()) {
		_save_chat();
	}
	emit_signal("providers_changed");
}

void AIAssistant::set_chat_model(const String &p_model) {
	const String model = p_model.strip_edges();
	if (model == _effective_provider().model) {
		return;
	}
	chat.model = model;
	chat.provider_id = selected_provider_id;
	if (!chat.messages.is_empty()) {
		_save_chat();
	}
}

void AIAssistant::test_provider(const AIProviderConfig &p_cfg, const std::function<void(const String &)> &p_cb) {
	Vector<AIMessage> msgs;
	AIMessage m;
	m.role = AIMessage::ROLE_USER;
	m.text = "Reply with the single word OK.";
	msgs.push_back(m);
	const AIProviderAdapter::Request req = AIProviderAdapter::build_chat_request(p_cfg, "You are a connection test.", msgs, Array());
	http->request(HTTPClient::METHOD_POST, req.url, req.headers, JSON::stringify(req.body), [p_cfg, p_cb](const Dictionary &p_res) {
		if (!(bool)p_res["ok"] && (int)p_res["code"] == 0) {
			p_cb(p_res["error"]);
			return;
		}
		AIMessage reply;
		String error;
		if (AIProviderAdapter::parse_chat_response(p_cfg, p_res["code"], p_res["data"], reply, error)) {
			p_cb(String());
		} else {
			p_cb(error);
		}
	});
}

void AIAssistant::fetch_models(const AIProviderConfig &p_cfg, const std::function<void(const Vector<String> &, const String &)> &p_cb) {
	const AIProviderAdapter::Request req = AIProviderAdapter::build_models_request(p_cfg);
	http->request(HTTPClient::METHOD_GET, req.url, req.headers, String(), [p_cfg, p_cb](const Dictionary &p_res) {
		Vector<String> models;
		if (!(bool)p_res["ok"] && (int)p_res["code"] == 0) {
			p_cb(models, p_res["error"]);
			return;
		}
		String error;
		if (AIProviderAdapter::parse_models_response(p_cfg, p_res["code"], p_res["data"], models, error)) {
			p_cb(models, String());
		} else {
			p_cb(models, error);
		}
	});
}

// ----------------------------------------------------------------------- Chats

void AIAssistant::_save_chat() {
	chat.updated = Time::get_singleton()->get_unix_time_from_system();
	AIStore::save_chat(chat);
}

void AIAssistant::new_chat() {
	if (busy) {
		return;
	}
	chat = AIChat();
	chat.id = AIStore::new_id("chat");
	chat.created = chat.updated = Time::get_singleton()->get_unix_time_from_system();
	chat.provider_id = selected_provider_id;
	emit_signal("chat_changed");
}

void AIAssistant::open_chat(const String &p_id) {
	if (busy || p_id == chat.id) {
		return;
	}
	AIChat loaded;
	if (!AIStore::load_chat(p_id, loaded)) {
		return;
	}
	chat = loaded;
	for (const AIProviderConfig &p : providers) {
		if (p.id == chat.provider_id) {
			selected_provider_id = p.id;
			emit_signal("providers_changed");
		}
	}
	emit_signal("chat_changed");
}

void AIAssistant::delete_current_chat() {
	if (busy) {
		return;
	}
	AIStore::delete_chat(chat.id);
	const Vector<Dictionary> chats = AIStore::list_chats();
	if (!chats.is_empty() && AIStore::load_chat(chats[0].get("id", ""), chat)) {
		emit_signal("chat_changed");
	} else {
		new_chat();
	}
}

void AIAssistant::set_ask_before_changes(bool p_ask) {
	ask_before_changes = p_ask;
	Dictionary settings = AIStore::load_settings();
	settings["ask_before_changes"] = p_ask;
	AIStore::save_settings(settings);
}

// ------------------------------------------------------------------- Agent loop

String AIAssistant::_build_system_prompt() const {
	ProjectSettings *ps = ProjectSettings::get_singleton();
	String s;
	s += "You are an AI assistant built into the Godot game engine editor. You help the user build their game by chatting and by changing the project directly through the tools you are given.\n\n";
	s += vformat("Project: %s\nGodot version: %s\n\n", String(ps->get_setting("application/config/name", "(unnamed)")), String(Engine::get_singleton()->get_version_info()["string"]));
	s += "How to work:\n";
	s += "- Explore before you change: use list_files, search_files and read_file. Never guess file contents.\n";
	s += "- Make the changes yourself with the tools instead of only describing them. Prefer edit_file for small changes and write_file for new files.\n";
	s += "- After writing or editing a GDScript file, run validate_script and fix any errors.\n";
	s += "- When the user says the project has errors, run validate_project to find every script error, then fix them one by one and validate again.\n";
	s += "- When the user says the game crashed or misbehaves at runtime, call get_output to read the errors from the Output panel, then fix their cause.\n";
	s += "- To understand a scene use get_scene_tree (node names and types) instead of reading the whole .tscn file.\n";
	s += "- Write idiomatic GDScript for the Godot version above (typed variables, signals, @export, @onready). Scenes (.tscn) and resources (.tres) are Godot's text formats; keep them valid and keep existing ids and UIDs.\n";
	s += "- Do not touch files that are unrelated to the request, and do not invent assets that don't exist.\n";
	s += "- Paths are inside the project (res://). Project settings are changed with set_project_setting.\n";
	s += "- The user can undo your file changes, but make small, focused changes anyway.\n";
	s += "- When you finish, give a short summary of what you did and anything the user should do next (for example, run the scene). Reply in the user's language.\n";
	return s;
}

void AIAssistant::_set_busy(bool p_busy, const String &p_status) {
	busy = p_busy;
	emit_signal("busy_changed", busy, p_status);
}

void AIAssistant::_add_message(const AIMessage &p_message) {
	chat.messages.push_back(p_message);
	_save_chat();
	emit_signal("message_added", chat.messages.size() - 1);
}

void AIAssistant::_finish_run(const String &p_summary) {
	tool_message_index = -1;
	tool_position = 0;
	waiting_approval = false;
	_set_busy(false, p_summary);
	AITools::refresh_editor(changed_paths);
	changed_paths.clear();
	emit_signal("run_finished", p_summary);
}

void AIAssistant::_fail(const String &p_error) {
	AIMessage n;
	n.role = AIMessage::ROLE_NOTICE;
	n.is_error = true;
	n.text = p_error;
	n.time = Time::get_singleton()->get_unix_time_from_system();
	_add_message(n);
	_finish_run(p_error);
}

void AIAssistant::send_message(const String &p_text) {
	const String text = p_text.strip_edges();
	if (busy || text.is_empty()) {
		return;
	}
	const AIProviderConfig cfg = _effective_provider();
	if (cfg.model.strip_edges().is_empty()) {
		AIMessage n;
		n.role = AIMessage::ROLE_NOTICE;
		n.is_error = true;
		n.text = vformat(TTR("Choose a model for %s first (provider settings)."), cfg.name);
		n.time = Time::get_singleton()->get_unix_time_from_system();
		_add_message(n);
		return;
	}
	if (cfg.needs_api_key() && cfg.get_api_key().is_empty()) {
		AIMessage n;
		n.role = AIMessage::ROLE_NOTICE;
		n.is_error = true;
		n.text = vformat(TTR("%s has no API key. Add it in the provider settings."), cfg.name);
		n.time = Time::get_singleton()->get_unix_time_from_system();
		_add_message(n);
		return;
	}

	AIMessage m;
	m.role = AIMessage::ROLE_USER;
	m.text = text;
	m.time = Time::get_singleton()->get_unix_time_from_system();
	if (chat.messages.is_empty()) {
		chat.title = text.get_slice("\n", 0).strip_edges().left(60);
		chat.provider_id = cfg.id;
	}
	_add_message(m);
	steps = 0;
	changed_paths.clear();
	_request_step();
}

// Sends the conversation again (after an error).
void AIAssistant::retry() {
	if (busy || chat.messages.is_empty()) {
		return;
	}
	// Drop the trailing error notices; the last real message must be a user or tool message.
	while (!chat.messages.is_empty() && chat.messages[chat.messages.size() - 1].role == AIMessage::ROLE_NOTICE) {
		chat.messages.resize(chat.messages.size() - 1);
	}
	if (chat.messages.is_empty() || chat.messages[chat.messages.size() - 1].role == AIMessage::ROLE_ASSISTANT) {
		return;
	}
	_save_chat();
	emit_signal("chat_changed");
	steps = 0;
	_request_step();
}

void AIAssistant::_request_step() {
	const AIProviderConfig cfg = _effective_provider();
	_set_busy(true, vformat(TTR("%s is thinking..."), cfg.name));

	const AIProviderAdapter::Request req = AIProviderAdapter::build_chat_request(cfg, _build_system_prompt(), chat.messages, AITools::get_tool_definitions());
	http->request(HTTPClient::METHOD_POST, req.url, req.headers, JSON::stringify(req.body), [this, cfg](const Dictionary &p_res) {
		_on_response(p_res, cfg);
	});
}

void AIAssistant::_on_response(const Dictionary &p_response, const AIProviderConfig &p_cfg) {
	if (!busy) {
		return; // Stopped meanwhile.
	}
	if (!(bool)p_response["ok"] && (int)p_response["code"] == 0) {
		_fail(p_response["error"]);
		return;
	}
	AIMessage reply;
	String error;
	if (!AIProviderAdapter::parse_chat_response(p_cfg, p_response["code"], p_response["data"], reply, error)) {
		_fail(error);
		return;
	}
	reply.provider_name = p_cfg.name;
	reply.model = p_cfg.model;
	reply.time = Time::get_singleton()->get_unix_time_from_system();
	_add_message(reply);

	if (reply.tool_calls.is_empty()) {
		_finish_run(TTR("Done"));
		return;
	}
	tool_message_index = chat.messages.size() - 1;
	tool_position = 0;
	_continue_tools();
}

void AIAssistant::_continue_tools() {
	if (tool_message_index < 0) {
		return;
	}
	while (tool_position < chat.messages[tool_message_index].tool_calls.size()) {
		const AIToolCall call = chat.messages[tool_message_index].tool_calls[tool_position];
		if (AITools::is_mutating(call.name) && ask_before_changes) {
			waiting_approval = true;
			_set_busy(true, TTR("Waiting for your approval..."));
			emit_signal("approval_requested", AITools::preview_call(call));
			return;
		}
		_execute_call(call, false);
		tool_position++;
	}
	tool_message_index = -1;

	if (++steps >= MAX_STEPS) {
		AIMessage n;
		n.role = AIMessage::ROLE_NOTICE;
		n.text = vformat(TTR("Stopped after %d steps. Send a message to let it continue."), MAX_STEPS);
		n.time = Time::get_singleton()->get_unix_time_from_system();
		_add_message(n);
		// The model's last tool results are in the chat; a follow-up message continues from there.
		_finish_run(TTR("Step limit reached"));
		return;
	}
	_request_step();
}

void AIAssistant::_execute_call(const AIToolCall &p_call, bool p_rejected) {
	_set_busy(true, AITools::describe_call(p_call) + "...");
	AITools::Result r;
	if (p_rejected) {
		r.is_error = true;
		r.text = "The user rejected this change. Do not retry it; ask the user what they would like instead.";
	} else {
		r = AITools::execute(p_call, chat.id);
	}
	AIMessage m;
	m.role = AIMessage::ROLE_TOOL;
	m.tool_call_id = p_call.id;
	m.tool_name = p_call.name;
	m.text = r.text;
	m.is_error = r.is_error;
	m.changes = r.changes;
	m.time = Time::get_singleton()->get_unix_time_from_system();
	for (const Variant &cv : r.changes) {
		const Dictionary c = cv;
		if (String(c.get("kind", "file")) == "file") {
			changed_paths.push_back(c.get("path", ""));
		}
	}
	_add_message(m);
}

void AIAssistant::resolve_pending(bool p_approve) {
	if (!waiting_approval || tool_message_index < 0) {
		return;
	}
	waiting_approval = false;
	const AIToolCall call = chat.messages[tool_message_index].tool_calls[tool_position];
	_execute_call(call, !p_approve);
	tool_position++;
	_continue_tools();
}

void AIAssistant::stop() {
	if (!busy) {
		return;
	}
	http->cancel_all();
	// Every tool call of the last assistant message needs a result, or the next request would be invalid.
	if (tool_message_index >= 0) {
		const Vector<AIToolCall> calls = chat.messages[tool_message_index].tool_calls;
		for (int i = tool_position; i < calls.size(); i++) {
			AIMessage m;
			m.role = AIMessage::ROLE_TOOL;
			m.tool_call_id = calls[i].id;
			m.tool_name = calls[i].name;
			m.text = "Cancelled by the user.";
			m.is_error = true;
			m.time = Time::get_singleton()->get_unix_time_from_system();
			_add_message(m);
		}
	}
	AIMessage n;
	n.role = AIMessage::ROLE_NOTICE;
	n.text = TTR("Stopped.");
	n.time = Time::get_singleton()->get_unix_time_from_system();
	_add_message(n);
	_finish_run(TTR("Stopped"));
}

// ------------------------------------------------------------------------ Undo

bool AIAssistant::can_undo() const {
	for (int i = chat.messages.size() - 1; i >= 0; i--) {
		const AIMessage &m = chat.messages[i];
		if (m.role == AIMessage::ROLE_USER) {
			return false;
		}
		if (m.role == AIMessage::ROLE_TOOL && !m.changes.is_empty()) {
			return true;
		}
	}
	return false;
}

String AIAssistant::undo_last_turn() {
	if (busy) {
		return String();
	}
	Array all;
	Vector<int> touched;
	for (int i = chat.messages.size() - 1; i >= 0; i--) {
		const AIMessage &m = chat.messages[i];
		if (m.role == AIMessage::ROLE_USER) {
			break;
		}
		if (m.role == AIMessage::ROLE_TOOL && !m.changes.is_empty()) {
			// Newest first overall; undo_changes walks each list backwards, so prepend the newer ones.
			Array merged = m.changes.duplicate();
			merged.append_array(all);
			all = merged;
			touched.push_back(i);
		}
	}
	if (all.is_empty()) {
		return TTR("Nothing to undo.");
	}
	Vector<String> paths;
	const String result = AITools::undo_changes(all, paths);
	for (int i : touched) {
		chat.messages.write[i].changes = Array();
		chat.messages.write[i].text += " [undone]";
	}
	AIMessage n;
	n.role = AIMessage::ROLE_NOTICE;
	n.text = result;
	n.time = Time::get_singleton()->get_unix_time_from_system();
	_add_message(n);
	AITools::refresh_editor(paths);
	emit_signal("chat_changed");
	return result;
}
