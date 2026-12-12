/**************************************************************************/
/*  ai_providers.cpp                                                      */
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

#include "ai_providers.h"

#include "core/io/json.h"
#include "core/os/time.h"

static int _call_counter = 0;

static String _make_call_id() {
	return vformat("call_%d_%d", (int)(Time::get_singleton()->get_unix_time_from_system()) % 100000, ++_call_counter);
}

static String _strip_v1(String p_url) {
	return p_url.ends_with("/v1") ? p_url.trim_suffix("/v1") : p_url;
}

static String _strip_models_prefix(const String &p_model) {
	return p_model.begins_with("models/") ? p_model.trim_prefix("models/") : p_model;
}

// ------------------------------------------------------------------- Requests

Vector<String> AIProviderAdapter::_common_headers(const AIProviderConfig &p_cfg) {
	Vector<String> h;
	h.push_back("Content-Type: application/json");
	h.push_back("Accept: application/json");
	const String key = p_cfg.get_api_key();
	switch (p_cfg.type) {
		case AIProviderConfig::TYPE_ANTHROPIC:
			if (!key.is_empty()) {
				h.push_back("x-api-key: " + key);
			}
			h.push_back("anthropic-version: 2023-06-01");
			break;
		case AIProviderConfig::TYPE_GEMINI:
			if (!key.is_empty()) {
				h.push_back("x-goog-api-key: " + key);
			}
			break;
		default:
			if (!key.is_empty()) {
				h.push_back("Authorization: Bearer " + key);
			}
			break;
	}
	return h;
}

AIProviderAdapter::Request AIProviderAdapter::build_chat_request(const AIProviderConfig &p_cfg, const String &p_system, const Vector<AIMessage> &p_messages, const Array &p_tools) {
	Request r;
	r.headers = _common_headers(p_cfg);
	const String base = p_cfg.get_base_url();
	switch (p_cfg.type) {
		case AIProviderConfig::TYPE_ANTHROPIC:
			r.url = _strip_v1(base) + "/v1/messages";
			r.body = _build_anthropic(p_cfg, p_system, p_messages, p_tools);
			break;
		case AIProviderConfig::TYPE_GEMINI:
			r.url = base + "/v1beta/models/" + _strip_models_prefix(p_cfg.model).uri_encode() + ":generateContent";
			r.body = _build_gemini(p_cfg, p_system, p_messages, p_tools);
			break;
		default:
			r.url = base + "/chat/completions";
			r.body = _build_openai(p_cfg, p_system, p_messages, p_tools);
			break;
	}
	return r;
}

AIProviderAdapter::Request AIProviderAdapter::build_models_request(const AIProviderConfig &p_cfg) {
	Request r;
	r.is_get = true;
	r.headers = _common_headers(p_cfg);
	const String base = p_cfg.get_base_url();
	switch (p_cfg.type) {
		case AIProviderConfig::TYPE_ANTHROPIC:
			r.url = _strip_v1(base) + "/v1/models?limit=100";
			break;
		case AIProviderConfig::TYPE_GEMINI:
			r.url = base + "/v1beta/models?pageSize=200";
			break;
		default:
			r.url = base + "/models";
			break;
	}
	return r;
}

// ---------------------------------------------------------------------- OpenAI

Dictionary AIProviderAdapter::_build_openai(const AIProviderConfig &p_cfg, const String &p_system, const Vector<AIMessage> &p_messages, const Array &p_tools) {
	Array msgs;
	Dictionary sys;
	sys["role"] = "system";
	sys["content"] = p_system;
	msgs.push_back(sys);

	for (const AIMessage &m : p_messages) {
		Dictionary d;
		switch (m.role) {
			case AIMessage::ROLE_USER:
				d["role"] = "user";
				d["content"] = m.text;
				break;
			case AIMessage::ROLE_ASSISTANT: {
				d["role"] = "assistant";
				d["content"] = m.text.is_empty() ? Variant() : Variant(m.text);
				if (!m.tool_calls.is_empty()) {
					Array calls;
					for (const AIToolCall &c : m.tool_calls) {
						Dictionary fn;
						fn["name"] = c.name;
						fn["arguments"] = JSON::stringify(c.args);
						Dictionary cd;
						cd["id"] = c.id;
						cd["type"] = "function";
						cd["function"] = fn;
						calls.push_back(cd);
					}
					d["tool_calls"] = calls;
				}
			} break;
			case AIMessage::ROLE_TOOL:
				d["role"] = "tool";
				d["tool_call_id"] = m.tool_call_id;
				d["content"] = m.text;
				break;
			default:
				continue;
		}
		msgs.push_back(d);
	}

	Dictionary body;
	body["model"] = p_cfg.model;
	body["messages"] = msgs;
	if (!p_tools.is_empty()) {
		Array tools;
		for (const Variant &tv : p_tools) {
			const Dictionary t = tv;
			Dictionary fn;
			fn["name"] = t["name"];
			fn["description"] = t["description"];
			fn["parameters"] = t["parameters"];
			Dictionary td;
			td["type"] = "function";
			td["function"] = fn;
			tools.push_back(td);
		}
		body["tools"] = tools;
		body["tool_choice"] = "auto";
	}
	return body;
}

bool AIProviderAdapter::_parse_openai(const AIProviderConfig &p_cfg, const Dictionary &p_data, AIMessage &r_message, String &r_error) {
	const Array choices = p_data.get("choices", Array());
	if (choices.is_empty()) {
		r_error = TTR("The provider returned no answer.");
		return false;
	}
	const Dictionary choice = choices[0];
	const Dictionary msg = choice.get("message", Dictionary());
	r_message.role = AIMessage::ROLE_ASSISTANT;
	const Variant content = msg.get("content", Variant());
	if (content.get_type() == Variant::STRING) {
		r_message.text = content;
	} else if (content.get_type() == Variant::ARRAY) {
		for (const Variant &part : Array(content)) {
			const Dictionary pd = part;
			if (pd.get("type", "") == "text") {
				r_message.text += String(pd.get("text", ""));
			}
		}
	}
	for (const Variant &cv : Array(msg.get("tool_calls", Array()))) {
		const Dictionary cd = cv;
		const Dictionary fn = cd.get("function", Dictionary());
		AIToolCall call;
		call.id = cd.get("id", "");
		if (call.id.is_empty()) {
			call.id = _make_call_id();
		}
		call.name = fn.get("name", "");
		const String args = String(fn.get("arguments", "")).strip_edges();
		if (!args.is_empty()) {
			const Variant parsed = JSON::parse_string(args);
			if (parsed.get_type() == Variant::DICTIONARY) {
				call.args = parsed;
			}
		}
		r_message.tool_calls.push_back(call);
	}
	if (r_message.text.is_empty() && r_message.tool_calls.is_empty()) {
		r_error = String(choice.get("finish_reason", "")) == "content_filter" ? TTR("The answer was blocked by the provider's content filter.") : TTR("The provider returned an empty answer.");
		return false;
	}
	return true;
}

// ------------------------------------------------------------------- Anthropic

Dictionary AIProviderAdapter::_build_anthropic(const AIProviderConfig &p_cfg, const String &p_system, const Vector<AIMessage> &p_messages, const Array &p_tools) {
	Array msgs;
	for (int i = 0; i < p_messages.size(); i++) {
		const AIMessage &m = p_messages[i];
		if (m.role == AIMessage::ROLE_USER) {
			Dictionary block;
			block["type"] = "text";
			block["text"] = m.text.is_empty() ? String(" ") : m.text;
			Array content;
			content.push_back(block);
			Dictionary d;
			d["role"] = "user";
			d["content"] = content;
			msgs.push_back(d);
		} else if (m.role == AIMessage::ROLE_ASSISTANT) {
			Array content;
			if (m.raw_type == AIProviderConfig::TYPE_ANTHROPIC && m.raw.has("content")) {
				content = m.raw["content"];
			} else {
				if (!m.text.strip_edges().is_empty()) {
					Dictionary tb;
					tb["type"] = "text";
					tb["text"] = m.text;
					content.push_back(tb);
				}
				for (const AIToolCall &c : m.tool_calls) {
					Dictionary ub;
					ub["type"] = "tool_use";
					ub["id"] = c.id;
					ub["name"] = c.name;
					ub["input"] = c.args;
					content.push_back(ub);
				}
			}
			if (content.is_empty()) {
				continue;
			}
			Dictionary d;
			d["role"] = "assistant";
			d["content"] = content;
			msgs.push_back(d);
		} else if (m.role == AIMessage::ROLE_TOOL) {
			// All the results of one assistant turn go in a single user message.
			Array content;
			while (i < p_messages.size() && p_messages[i].role == AIMessage::ROLE_TOOL) {
				Dictionary rb;
				rb["type"] = "tool_result";
				rb["tool_use_id"] = p_messages[i].tool_call_id;
				rb["content"] = p_messages[i].text;
				if (p_messages[i].is_error) {
					rb["is_error"] = true;
				}
				content.push_back(rb);
				i++;
			}
			i--;
			Dictionary d;
			d["role"] = "user";
			d["content"] = content;
			msgs.push_back(d);
		}
	}

	Dictionary body;
	body["model"] = p_cfg.model;
	body["max_tokens"] = p_cfg.max_tokens;
	body["system"] = p_system;
	body["messages"] = msgs;
	if (!p_tools.is_empty()) {
		Array tools;
		for (const Variant &tv : p_tools) {
			const Dictionary t = tv;
			Dictionary td;
			td["name"] = t["name"];
			td["description"] = t["description"];
			td["input_schema"] = t["parameters"];
			tools.push_back(td);
		}
		body["tools"] = tools;
	}
	return body;
}

bool AIProviderAdapter::_parse_anthropic(const AIProviderConfig &p_cfg, const Dictionary &p_data, AIMessage &r_message, String &r_error) {
	const Array content = p_data.get("content", Array());
	r_message.role = AIMessage::ROLE_ASSISTANT;
	for (const Variant &bv : content) {
		const Dictionary b = bv;
		const String type = b.get("type", "");
		if (type == "text") {
			r_message.text += String(b.get("text", ""));
		} else if (type == "tool_use") {
			AIToolCall call;
			call.id = b.get("id", "");
			call.name = b.get("name", "");
			call.args = b.get("input", Dictionary());
			r_message.tool_calls.push_back(call);
		}
	}
	// Replay the exact blocks later (keeps any provider-specific block valid).
	r_message.raw["content"] = content;
	r_message.raw_type = AIProviderConfig::TYPE_ANTHROPIC;
	if (r_message.text.is_empty() && r_message.tool_calls.is_empty()) {
		r_error = String(p_data.get("stop_reason", "")) == "refusal" ? TTR("The model declined to answer.") : TTR("The provider returned an empty answer.");
		return false;
	}
	return true;
}

// ---------------------------------------------------------------------- Gemini

Dictionary AIProviderAdapter::_build_gemini(const AIProviderConfig &p_cfg, const String &p_system, const Vector<AIMessage> &p_messages, const Array &p_tools) {
	Array contents;
	for (int i = 0; i < p_messages.size(); i++) {
		const AIMessage &m = p_messages[i];
		if (m.role == AIMessage::ROLE_USER) {
			Dictionary part;
			part["text"] = m.text;
			Array parts;
			parts.push_back(part);
			Dictionary d;
			d["role"] = "user";
			d["parts"] = parts;
			contents.push_back(d);
		} else if (m.role == AIMessage::ROLE_ASSISTANT) {
			Dictionary d;
			d["role"] = "model";
			if (m.raw_type == AIProviderConfig::TYPE_GEMINI && m.raw.has("parts")) {
				d["parts"] = m.raw["parts"]; // Keeps thought signatures intact.
			} else {
				Array parts;
				if (!m.text.is_empty()) {
					Dictionary tp;
					tp["text"] = m.text;
					parts.push_back(tp);
				}
				for (const AIToolCall &c : m.tool_calls) {
					Dictionary fc;
					fc["name"] = c.name;
					fc["args"] = c.args;
					Dictionary fp;
					fp["functionCall"] = fc;
					parts.push_back(fp);
				}
				if (parts.is_empty()) {
					continue;
				}
				d["parts"] = parts;
			}
			contents.push_back(d);
		} else if (m.role == AIMessage::ROLE_TOOL) {
			Array parts;
			while (i < p_messages.size() && p_messages[i].role == AIMessage::ROLE_TOOL) {
				Dictionary resp;
				resp[p_messages[i].is_error ? "error" : "result"] = p_messages[i].text;
				Dictionary fr;
				fr["name"] = p_messages[i].tool_name;
				fr["response"] = resp;
				Dictionary fp;
				fp["functionResponse"] = fr;
				parts.push_back(fp);
				i++;
			}
			i--;
			Dictionary d;
			d["role"] = "user";
			d["parts"] = parts;
			contents.push_back(d);
		}
	}

	Dictionary body;
	Dictionary sys_part;
	sys_part["text"] = p_system;
	Array sys_parts;
	sys_parts.push_back(sys_part);
	Dictionary sys;
	sys["parts"] = sys_parts;
	body["systemInstruction"] = sys;
	body["contents"] = contents;
	if (!p_tools.is_empty()) {
		Array decls;
		for (const Variant &tv : p_tools) {
			const Dictionary t = tv;
			Dictionary fd;
			fd["name"] = t["name"];
			fd["description"] = t["description"];
			fd["parameters"] = t["parameters"];
			decls.push_back(fd);
		}
		Dictionary tool;
		tool["functionDeclarations"] = decls;
		Array tools;
		tools.push_back(tool);
		body["tools"] = tools;
	}
	return body;
}

bool AIProviderAdapter::_parse_gemini(const AIProviderConfig &p_cfg, const Dictionary &p_data, AIMessage &r_message, String &r_error) {
	const Array candidates = p_data.get("candidates", Array());
	if (candidates.is_empty()) {
		const Dictionary feedback = p_data.get("promptFeedback", Dictionary());
		const String block = feedback.get("blockReason", "");
		r_error = block.is_empty() ? TTR("The provider returned no answer.") : vformat(TTR("The request was blocked by Gemini (%s)."), block);
		return false;
	}
	const Dictionary candidate = candidates[0];
	const Dictionary content = candidate.get("content", Dictionary());
	const Array parts = content.get("parts", Array());
	r_message.role = AIMessage::ROLE_ASSISTANT;
	for (const Variant &pv : parts) {
		const Dictionary p = pv;
		if (p.has("functionCall")) {
			const Dictionary fc = p["functionCall"];
			AIToolCall call;
			call.id = _make_call_id();
			call.name = fc.get("name", "");
			call.args = fc.get("args", Dictionary());
			r_message.tool_calls.push_back(call);
		} else if (p.has("text") && !(bool)p.get("thought", false)) {
			r_message.text += String(p["text"]);
		}
	}
	if (!parts.is_empty()) {
		r_message.raw["parts"] = parts;
		r_message.raw_type = AIProviderConfig::TYPE_GEMINI;
	}
	if (r_message.text.is_empty() && r_message.tool_calls.is_empty()) {
		const String reason = candidate.get("finishReason", "");
		r_error = reason.is_empty() ? TTR("The provider returned an empty answer.") : vformat(TTR("Gemini stopped without an answer (%s)."), reason);
		return false;
	}
	return true;
}

// -------------------------------------------------------------------- Responses

String AIProviderAdapter::_extract_error(const Variant &p_data, int p_http_code) {
	if (p_data.get_type() == Variant::DICTIONARY) {
		const Dictionary d = p_data;
		const Variant err = d.get("error", Variant());
		if (err.get_type() == Variant::DICTIONARY) {
			const String msg = Dictionary(err).get("message", "");
			if (!msg.is_empty()) {
				return msg;
			}
		} else if (err.get_type() == Variant::STRING) {
			return err;
		}
		const String msg = d.get("message", "");
		if (!msg.is_empty()) {
			return msg;
		}
	}
	if (p_http_code == 401 || p_http_code == 403) {
		return TTR("The API key was rejected (check it in the provider settings).");
	}
	return p_http_code == 0 ? TTR("Could not reach the server.") : vformat("HTTP %d", p_http_code);
}

bool AIProviderAdapter::parse_chat_response(const AIProviderConfig &p_cfg, int p_http_code, const Variant &p_data, AIMessage &r_message, String &r_error) {
	if (p_http_code < 200 || p_http_code >= 300) {
		r_error = _extract_error(p_data, p_http_code);
		if (p_http_code == 401 || p_http_code == 403) {
			r_error = vformat(TTR("%s (HTTP %d)"), r_error, p_http_code);
		}
		return false;
	}
	if (p_data.get_type() != Variant::DICTIONARY) {
		r_error = TTR("The provider answer is not valid JSON.");
		return false;
	}
	switch (p_cfg.type) {
		case AIProviderConfig::TYPE_ANTHROPIC:
			return _parse_anthropic(p_cfg, p_data, r_message, r_error);
		case AIProviderConfig::TYPE_GEMINI:
			return _parse_gemini(p_cfg, p_data, r_message, r_error);
		default:
			return _parse_openai(p_cfg, p_data, r_message, r_error);
	}
}

bool AIProviderAdapter::parse_models_response(const AIProviderConfig &p_cfg, int p_http_code, const Variant &p_data, Vector<String> &r_models, String &r_error) {
	if (p_http_code < 200 || p_http_code >= 300) {
		r_error = _extract_error(p_data, p_http_code);
		return false;
	}
	if (p_data.get_type() != Variant::DICTIONARY) {
		r_error = TTR("The provider answer is not valid JSON.");
		return false;
	}
	const Dictionary d = p_data;
	if (p_cfg.type == AIProviderConfig::TYPE_GEMINI) {
		for (const Variant &mv : Array(d.get("models", Array()))) {
			const Dictionary m = mv;
			const Array methods = m.get("supportedGenerationMethods", Array());
			if (!methods.is_empty() && !methods.has("generateContent")) {
				continue;
			}
			r_models.push_back(_strip_models_prefix(m.get("name", "")));
		}
	} else {
		for (const Variant &mv : Array(d.get("data", Array()))) {
			r_models.push_back(Dictionary(mv).get("id", ""));
		}
	}
	r_models.sort();
	return true;
}
