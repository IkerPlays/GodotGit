/**************************************************************************/
/*  ai_providers.h                                                        */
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

// Converts the provider-neutral conversation into each provider's wire format and back.
class AIProviderAdapter {
public:
	struct Request {
		String url;
		Vector<String> headers;
		Dictionary body; // JSON body (empty for GET).
		bool is_get = false;
	};

	// `p_tools` is an Array of {name, description, parameters (JSON schema Dictionary)}.
	static Request build_chat_request(const AIProviderConfig &p_cfg, const String &p_system, const Vector<AIMessage> &p_messages, const Array &p_tools);

	// Returns false and sets r_error when the answer is an error or can't be understood.
	static bool parse_chat_response(const AIProviderConfig &p_cfg, int p_http_code, const Variant &p_data, AIMessage &r_message, String &r_error);

	static Request build_models_request(const AIProviderConfig &p_cfg);
	static bool parse_models_response(const AIProviderConfig &p_cfg, int p_http_code, const Variant &p_data, Vector<String> &r_models, String &r_error);

private:
	static Vector<String> _common_headers(const AIProviderConfig &p_cfg);
	static String _extract_error(const Variant &p_data, int p_http_code);

	static Dictionary _build_openai(const AIProviderConfig &p_cfg, const String &p_system, const Vector<AIMessage> &p_messages, const Array &p_tools);
	static Dictionary _build_anthropic(const AIProviderConfig &p_cfg, const String &p_system, const Vector<AIMessage> &p_messages, const Array &p_tools);
	static Dictionary _build_gemini(const AIProviderConfig &p_cfg, const String &p_system, const Vector<AIMessage> &p_messages, const Array &p_tools);

	static bool _parse_openai(const AIProviderConfig &p_cfg, const Dictionary &p_data, AIMessage &r_message, String &r_error);
	static bool _parse_anthropic(const AIProviderConfig &p_cfg, const Dictionary &p_data, AIMessage &r_message, String &r_error);
	static bool _parse_gemini(const AIProviderConfig &p_cfg, const Dictionary &p_data, AIMessage &r_message, String &r_error);
};
