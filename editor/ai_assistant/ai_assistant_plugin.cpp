/**************************************************************************/
/*  ai_assistant_plugin.cpp                                               */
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

#include "ai_assistant_plugin.h"

#include "core/object/callable_mp.h"
#include "core/os/os.h"
#include "editor/ai_assistant/ai_assistant.h"
#include "editor/ai_assistant/ai_assistant_dock.h"
#include "editor/ai_assistant/ai_types.h"
#include "editor/editor_node.h"
#include "editor/gui/editor_bottom_panel.h"
#include "scene/main/scene_tree.h"

AIAssistantEditorPlugin::AIAssistantEditorPlugin() {
	assistant = memnew(AIAssistant);
	add_child(assistant);

	dock = memnew(AIAssistantDock);
	dock->set_assistant(assistant);
	dock->build();
}

void AIAssistantEditorPlugin::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			EditorNode::get_bottom_panel()->add_item(TTR("AI"), dock);
			// Let the editor finish starting up first.
			callable_mp(this, &AIAssistantEditorPlugin::_start).call_deferred();
		} break;

		case NOTIFICATION_EXIT_TREE: {
			assistant->stop();
			EditorNode::get_bottom_panel()->remove_item(dock);
			// remove_item() only detaches the control; we own it.
			memdelete(dock);
			dock = nullptr;
		} break;
	}
}

void AIAssistantEditorPlugin::_start() {
	assistant->start();

	// Developer self-test: GODOT_AI_SELFTEST="<provider id>|<prompt>" sends one prompt as soon as the editor is
	// ready, prints the outcome and quits. GODOT_AI_SELFTEST_ASK=approve|reject exercises the approval flow.
	const String fetch = OS::get_singleton()->get_environment("GODOT_AI_SELFTEST_FETCH");
	if (!fetch.is_empty()) {
		// Exercise "Fetch models" and "Test connection" for one provider.
		for (const AIProviderConfig &cfg : assistant->get_providers()) {
			if (cfg.id != fetch) {
				continue;
			}
			assistant->fetch_models(cfg, [](const Vector<String> &p_models, const String &p_error) {
				print_line("[AI selftest] models: " + (p_error.is_empty() ? String(",").join(p_models) : "ERROR " + p_error));
			});
			assistant->test_provider(cfg, [this](const String &p_error) {
				print_line("[AI selftest] test: " + (p_error.is_empty() ? String("ok") : "ERROR " + p_error));
				get_tree()->quit();
			});
		}
		return;
	}
	const String selftest = OS::get_singleton()->get_environment("GODOT_AI_SELFTEST");
	if (selftest.is_empty()) {
		return;
	}
	selftest_active = true;
	const String provider = selftest.get_slice("|", 0);
	const String prompt = selftest.get_slice("|", 1);
	assistant->select_provider(provider);
	if (OS::get_singleton()->get_environment("GODOT_AI_SELFTEST_CONTINUE").is_empty()) {
		assistant->new_chat();
	}
	assistant->connect("run_finished", callable_mp(this, &AIAssistantEditorPlugin::_selftest_run_finished));
	const String ask = OS::get_singleton()->get_environment("GODOT_AI_SELFTEST_ASK");
	if (!ask.is_empty()) {
		assistant->set_ask_before_changes(true);
		assistant->connect("approval_requested", callable_mp(this, &AIAssistantEditorPlugin::_selftest_approval));
	}
	assistant->send_message(prompt);
}

void AIAssistantEditorPlugin::_selftest_approval(const String &p_preview) {
	const bool approve = OS::get_singleton()->get_environment("GODOT_AI_SELFTEST_ASK") == "approve";
	print_line("[AI selftest] approval requested -> " + String(approve ? "approve" : "reject"));
	assistant->resolve_pending(approve);
}

void AIAssistantEditorPlugin::_selftest_run_finished(const String &p_summary) {
	const AIChat &chat = assistant->get_chat();
	print_line(vformat("[AI selftest] finished: %s (messages: %d)", p_summary, chat.messages.size()));
	for (const AIMessage &m : chat.messages) {
		static const char *roles[] = { "user", "assistant", "tool", "notice" };
		print_line(vformat("[AI selftest] %s: %s", roles[m.role], m.text.get_slice("\n", 0)));
	}
	if (!OS::get_singleton()->get_environment("GODOT_AI_SELFTEST_UNDO").is_empty()) {
		print_line("[AI selftest] undo: " + assistant->undo_last_turn());
	}
	// Tell the test harness what the last run was, then let it end the process.
	if (selftest_active && OS::get_singleton()->get_environment("GODOT_AI_SELFTEST_KEEP").is_empty()) {
		get_tree()->quit();
	}
}
