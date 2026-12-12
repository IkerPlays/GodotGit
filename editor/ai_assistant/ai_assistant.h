/**************************************************************************/
/*  ai_assistant.h                                                        */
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

#include "editor/ai_assistant/ai_http.h"
#include "editor/ai_assistant/ai_store.h"
#include "editor/ai_assistant/ai_types.h"
#include "scene/main/node.h"

#include <functional>

// The AI assistant: keeps the providers and chats, talks to the selected provider and runs the agent loop
// (send the conversation, run the tools the model asks for, send the results back, repeat until it answers).
class AIAssistant : public Node {
	GDCLASS(AIAssistant, Node);

public:
	static const int MAX_STEPS = 25;

private:
	static AIAssistant *singleton;

	AIHttp *http = nullptr;

	Vector<AIProviderConfig> providers;
	String selected_provider_id;
	AIChat chat;
	bool ask_before_changes = false;

	bool busy = false;
	int steps = 0;
	int tool_message_index = -1; // The assistant message whose tool calls are being executed.
	int tool_position = 0;
	bool waiting_approval = false;
	Vector<String> changed_paths;

	AIProviderConfig _effective_provider() const;
	String _build_system_prompt() const;
	void _set_busy(bool p_busy, const String &p_status);
	void _finish_run(const String &p_summary);
	void _add_message(const AIMessage &p_message);
	void _save_chat();

	void _request_step();
	void _on_response(const Dictionary &p_response, const AIProviderConfig &p_cfg);
	void _continue_tools();
	void _execute_call(const AIToolCall &p_call, bool p_rejected);
	void _fail(const String &p_error);

protected:
	static void _bind_methods();

public:
	static AIAssistant *get_singleton() { return singleton; }

	void start();

	// Providers.
	const Vector<AIProviderConfig> &get_providers() const { return providers; }
	String get_selected_provider_id() const { return selected_provider_id; }
	AIProviderConfig get_selected_provider() const;
	void set_providers(const Vector<AIProviderConfig> &p_providers, const String &p_selected_id);
	void select_provider(const String &p_id);
	void set_chat_model(const String &p_model);
	String get_effective_model() const { return _effective_provider().model; }
	void test_provider(const AIProviderConfig &p_cfg, const std::function<void(const String &)> &p_cb);
	void fetch_models(const AIProviderConfig &p_cfg, const std::function<void(const Vector<String> &, const String &)> &p_cb);

	// Chats.
	const AIChat &get_chat() const { return chat; }
	Vector<Dictionary> list_chats() const { return AIStore::list_chats(); }
	void new_chat();
	void open_chat(const String &p_id);
	void delete_current_chat();

	// Running.
	bool is_busy() const { return busy; }
	bool is_waiting_approval() const { return waiting_approval; }
	void send_message(const String &p_text);
	void retry();
	void stop();
	void resolve_pending(bool p_approve);

	bool get_ask_before_changes() const { return ask_before_changes; }
	void set_ask_before_changes(bool p_ask);

	// Undo the file changes the model made since the last user message.
	bool can_undo() const;
	String undo_last_turn();

	AIAssistant();
	~AIAssistant();
};
