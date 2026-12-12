/**************************************************************************/
/*  ai_types.cpp                                                          */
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

#include "ai_types.h"

#include "core/os/os.h"

// ---------------------------------------------------------------- AIMessage

Dictionary AIMessage::to_dict() const {
	Dictionary d;
	static const char *roles[] = { "user", "assistant", "tool", "notice" };
	d["role"] = roles[role];
	d["text"] = text;
	d["time"] = time;
	if (!tool_calls.is_empty()) {
		Array calls;
		for (const AIToolCall &c : tool_calls) {
			Dictionary cd;
			cd["id"] = c.id;
			cd["name"] = c.name;
			cd["args"] = c.args;
			calls.push_back(cd);
		}
		d["tool_calls"] = calls;
	}
	if (role == ROLE_TOOL) {
		d["tool_call_id"] = tool_call_id;
		d["tool_name"] = tool_name;
		if (!changes.is_empty()) {
			d["changes"] = changes;
		}
	}
	if (is_error) {
		d["is_error"] = true;
	}
	if (!raw.is_empty()) {
		d["raw"] = raw;
		d["raw_type"] = raw_type;
	}
	if (!provider_name.is_empty()) {
		d["provider"] = provider_name;
	}
	if (!model.is_empty()) {
		d["model"] = model;
	}
	return d;
}

AIMessage AIMessage::from_dict(const Dictionary &p_dict) {
	AIMessage m;
	const String r = p_dict.get("role", "user");
	m.role = r == "assistant" ? ROLE_ASSISTANT : (r == "tool" ? ROLE_TOOL : (r == "notice" ? ROLE_NOTICE : ROLE_USER));
	m.text = p_dict.get("text", "");
	m.time = p_dict.get("time", 0.0);
	if (p_dict.has("tool_calls")) {
		for (const Variant &v : Array(p_dict["tool_calls"])) {
			const Dictionary cd = v;
			AIToolCall c;
			c.id = cd.get("id", "");
			c.name = cd.get("name", "");
			c.args = cd.get("args", Dictionary());
			m.tool_calls.push_back(c);
		}
	}
	m.tool_call_id = p_dict.get("tool_call_id", "");
	m.tool_name = p_dict.get("tool_name", "");
	m.changes = p_dict.get("changes", Array());
	m.is_error = p_dict.get("is_error", false);
	m.raw = p_dict.get("raw", Dictionary());
	m.raw_type = p_dict.get("raw_type", -1);
	m.provider_name = p_dict.get("provider", "");
	m.model = p_dict.get("model", "");
	return m;
}

// ------------------------------------------------------------ AIProviderConfig

String AIProviderConfig::type_to_string(Type p_type) {
	static const char *names[] = { "openai", "anthropic", "gemini", "custom" };
	return names[p_type];
}

AIProviderConfig::Type AIProviderConfig::type_from_string(const String &p_name) {
	for (int i = 0; i < TYPE_MAX; i++) {
		if (type_to_string((Type)i) == p_name) {
			return (Type)i;
		}
	}
	return TYPE_CUSTOM;
}

String AIProviderConfig::type_label(Type p_type) {
	switch (p_type) {
		case TYPE_OPENAI:
			return "OpenAI (ChatGPT)";
		case TYPE_ANTHROPIC:
			return "Anthropic (Claude)";
		case TYPE_GEMINI:
			return "Google (Gemini)";
		default:
			return "Custom (OpenAI-compatible)";
	}
}

String AIProviderConfig::default_base_url(Type p_type) {
	switch (p_type) {
		case TYPE_OPENAI:
			return "https://api.openai.com/v1";
		case TYPE_ANTHROPIC:
			return "https://api.anthropic.com";
		case TYPE_GEMINI:
			return "https://generativelanguage.googleapis.com";
		default:
			return String();
	}
}

// Only starting points: the model field is editable and "Fetch models" lists what the account really has.
String AIProviderConfig::default_model(Type p_type) {
	switch (p_type) {
		case TYPE_OPENAI:
			return "gpt-4o";
		case TYPE_ANTHROPIC:
			return "claude-sonnet-5-5";
		case TYPE_GEMINI:
			return "gemini-2.5-pro";
		default:
			return String();
	}
}

String AIProviderConfig::get_base_url() const {
	String url = base_url.strip_edges();
	if (url.is_empty()) {
		url = default_base_url(type);
	}
	while (url.ends_with("/")) {
		url = url.trim_suffix("/");
	}
	return url;
}

String AIProviderConfig::get_api_key() const {
	if (!api_key.strip_edges().is_empty()) {
		return api_key.strip_edges();
	}
	switch (type) {
		case TYPE_OPENAI:
			return OS::get_singleton()->get_environment("OPENAI_API_KEY").strip_edges();
		case TYPE_ANTHROPIC:
			return OS::get_singleton()->get_environment("ANTHROPIC_API_KEY").strip_edges();
		case TYPE_GEMINI: {
			String key = OS::get_singleton()->get_environment("GEMINI_API_KEY").strip_edges();
			return key.is_empty() ? OS::get_singleton()->get_environment("GOOGLE_API_KEY").strip_edges() : key;
		}
		default:
			return String();
	}
}

Dictionary AIProviderConfig::to_dict() const {
	Dictionary d;
	d["id"] = id;
	d["name"] = name;
	d["type"] = type_to_string(type);
	d["base_url"] = base_url;
	d["model"] = model;
	d["api_key"] = api_key;
	d["max_tokens"] = max_tokens;
	return d;
}

AIProviderConfig AIProviderConfig::from_dict(const Dictionary &p_dict) {
	AIProviderConfig c;
	c.id = p_dict.get("id", "");
	c.name = p_dict.get("name", "");
	c.type = type_from_string(p_dict.get("type", "custom"));
	c.base_url = p_dict.get("base_url", "");
	c.model = p_dict.get("model", "");
	c.api_key = p_dict.get("api_key", "");
	c.max_tokens = p_dict.get("max_tokens", 8192);
	return c;
}
