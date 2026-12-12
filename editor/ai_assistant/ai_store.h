/**************************************************************************/
/*  ai_store.h                                                            */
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

struct AIChat {
	String id;
	String title;
	double created = 0.0;
	double updated = 0.0;
	String provider_id;
	String model; // Optional override of the provider's model for this chat.
	Vector<AIMessage> messages;

	Dictionary to_dict() const;
	static AIChat from_dict(const Dictionary &p_dict);
};

// Persistence of the AI assistant.
//  - Providers (with their API keys) live in the editor's config folder, shared by all projects (mode 600).
//  - Chats, backups of files changed by the AI and per-project settings live in the project, under the
//    hidden, never-synchronized folder res://.godot_ai/.
class AIStore {
public:
	static const char *DATA_DIR_NAME;

	static String data_dir();
	static String chats_dir();
	static String backups_dir();
	static void ensure_data_dir();

	static Vector<AIProviderConfig> default_providers();
	static void load_providers(Vector<AIProviderConfig> &r_providers, String &r_selected_id);
	static bool save_providers(const Vector<AIProviderConfig> &p_providers, const String &p_selected_id);

	// [{id, title, updated}] most recently updated first.
	static Vector<Dictionary> list_chats();
	static bool load_chat(const String &p_id, AIChat &r_chat);
	static bool save_chat(const AIChat &p_chat);
	static void delete_chat(const String &p_id);

	static Dictionary load_settings();
	static void save_settings(const Dictionary &p_settings);

	static String new_id(const String &p_prefix);
};
