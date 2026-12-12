/**************************************************************************/
/*  ai_types.h                                                            */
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

#include "core/string/ustring.h"
#include "core/templates/vector.h"
#include "core/variant/array.h"
#include "core/variant/dictionary.h"

// One function call requested by the model.
struct AIToolCall {
	String id;
	String name;
	Dictionary args;
};

// One entry of a conversation. Messages are stored and persisted in this provider-neutral form and
// converted to each provider's wire format when a request is built.
struct AIMessage {
	enum Role {
		ROLE_USER,
		ROLE_ASSISTANT,
		ROLE_TOOL, // Result of a tool call.
		ROLE_NOTICE, // UI only (errors, notes). Never sent to a provider.
	};

	Role role = ROLE_USER;
	String text;
	Vector<AIToolCall> tool_calls; // ROLE_ASSISTANT.
	String tool_call_id; // ROLE_TOOL.
	String tool_name; // ROLE_TOOL.
	bool is_error = false;
	Array changes; // ROLE_TOOL: files modified by the call, for undo: [{path, existed, backup}].
	Dictionary raw; // ROLE_ASSISTANT: the provider's own content, replayed as is to the same provider type.
	int raw_type = -1;
	String provider_name;
	String model;
	double time = 0.0;

	Dictionary to_dict() const;
	static AIMessage from_dict(const Dictionary &p_dict);
};

struct AIProviderConfig {
	enum Type {
		TYPE_OPENAI, // OpenAI (ChatGPT) Chat Completions API.
		TYPE_ANTHROPIC, // Anthropic (Claude) Messages API.
		TYPE_GEMINI, // Google Gemini generateContent API.
		TYPE_CUSTOM, // Any OpenAI-compatible server (Ollama, LM Studio, OpenRouter, Groq, Mistral, DeepSeek...).
		TYPE_MAX,
	};

	String id;
	String name;
	Type type = TYPE_OPENAI;
	String base_url; // Empty = the provider's default.
	String model;
	String api_key;
	int max_tokens = 8192; // Only sent where the API requires it (Anthropic).

	static String type_to_string(Type p_type);
	static Type type_from_string(const String &p_name);
	static String type_label(Type p_type);
	static String default_base_url(Type p_type);
	static String default_model(Type p_type);

	String get_base_url() const;
	// The configured key, or the provider's usual environment variable when empty.
	String get_api_key() const;
	bool needs_api_key() const { return type != TYPE_CUSTOM; }

	Dictionary to_dict() const;
	static AIProviderConfig from_dict(const Dictionary &p_dict);
};
