/**************************************************************************/
/*  ai_http.cpp                                                           */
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

#include "ai_http.h"

#include "core/io/json.h"
#include "core/object/callable_mp.h"

int AIHttp::request(HTTPClient::Method p_method, const String &p_url, const Vector<String> &p_headers, const String &p_body, const Callback &p_callback, double p_timeout) {
	HTTPRequest *http = memnew(HTTPRequest);
	http->set_accept_gzip(true);
	http->set_timeout(p_timeout);
	add_child(http);

	const int id = next_id++;
	Pending entry;
	entry.http = http;
	entry.callback = p_callback;
	pending[id] = entry;

	http->connect("request_completed", callable_mp(this, &AIHttp::_completed).bind(id));
	const Error err = http->request(p_url, p_headers, p_method, p_body);
	if (err != OK) {
		callable_mp(this, &AIHttp::_fail_deferred).bind(id, vformat(TTR("Could not start the request (error %d)."), (int)err)).call_deferred();
	}
	return id;
}

void AIHttp::cancel(int p_id) {
	if (!pending.has(p_id)) {
		return;
	}
	HTTPRequest *http = pending[p_id].http;
	pending.erase(p_id);
	if (http) {
		http->cancel_request();
		http->queue_free();
	}
}

void AIHttp::cancel_all() {
	Vector<int> ids;
	for (const KeyValue<int, Pending> &kv : pending) {
		ids.push_back(kv.key);
	}
	for (int id : ids) {
		cancel(id);
	}
}

void AIHttp::_fail_deferred(int p_id, const String &p_message) {
	if (!pending.has(p_id)) {
		return;
	}
	Pending entry = pending[p_id];
	pending.erase(p_id);
	if (entry.http) {
		entry.http->queue_free();
	}
	Dictionary d;
	d["ok"] = false;
	d["code"] = 0;
	d["data"] = Variant();
	d["error"] = p_message;
	if (entry.callback) {
		entry.callback(d);
	}
}

void AIHttp::_completed(int p_result, int p_code, const PackedStringArray &p_headers, const PackedByteArray &p_body, int p_id) {
	if (!pending.has(p_id)) {
		return;
	}
	Pending entry = pending[p_id];
	pending.erase(p_id);
	if (entry.http) {
		entry.http->queue_free();
	}

	Dictionary d;
	d["code"] = p_code;
	d["data"] = Variant();
	if (p_result != HTTPRequest::RESULT_SUCCESS) {
		d["ok"] = false;
		d["code"] = 0;
		String why = vformat(TTR("Network error (code %d). Is the server reachable?"), p_result);
		if (p_result == HTTPRequest::RESULT_TIMEOUT) {
			why = TTR("The request timed out.");
		} else if (p_result == HTTPRequest::RESULT_CANT_CONNECT || p_result == HTTPRequest::RESULT_CANT_RESOLVE) {
			why = TTR("Could not connect to the server. Check the URL and your connection.");
		}
		d["error"] = why;
	} else {
		d["ok"] = p_code >= 200 && p_code < 300;
		d["error"] = String();
		if (p_body.size() > 0) {
			d["data"] = JSON::parse_string(String::utf8((const char *)p_body.ptr(), p_body.size()));
		}
	}
	if (entry.callback) {
		entry.callback(d);
	}
}
