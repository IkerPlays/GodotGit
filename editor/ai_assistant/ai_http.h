/**************************************************************************/
/*  ai_http.h                                                             */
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

#include "core/templates/hash_map.h"
#include "core/variant/dictionary.h"
#include "scene/main/http_request.h"
#include "scene/main/node.h"

#include <functional>

// Minimal asynchronous HTTP client for the AI providers. The callback always runs from the main loop and
// receives {ok, code, data (parsed JSON or null), error}.
class AIHttp : public Node {
	GDCLASS(AIHttp, Node);

public:
	using Callback = std::function<void(const Dictionary &)>;

private:
	struct Pending {
		HTTPRequest *http = nullptr;
		Callback callback;
	};

	int next_id = 1;
	HashMap<int, Pending> pending;

	void _completed(int p_result, int p_code, const PackedStringArray &p_headers, const PackedByteArray &p_body, int p_id);
	void _fail_deferred(int p_id, const String &p_message);

protected:
	static void _bind_methods() {}

public:
	// Returns a request id that can be passed to cancel().
	int request(HTTPClient::Method p_method, const String &p_url, const Vector<String> &p_headers, const String &p_body, const Callback &p_callback, double p_timeout = 180.0);
	void cancel(int p_id);
	void cancel_all();
};
