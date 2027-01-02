/**************************************************************************/
/*  self_update.h                                                         */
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

#include "core/os/thread.h"
#include "core/templates/safe_refcount.h"
#include "core/templates/vector.h"
#include "scene/main/node.h"

class HTTPRequest;
class Timer;

// Keeps this editor up to date with the releases of the GodotGit repository on GitHub.
//
// A release is a tag "build-<N>" with one asset per platform plus a SHA256SUMS.txt. The editor is built with its
// own build number; when the latest release has a higher one, the asset for this platform is downloaded, verified
// against the published checksum and installed:
//   - Windows, Linux, macOS: the running executable is replaced (the old one is kept as *.old until the next start).
//   - Android: the APK is handed to the system installer (Android always asks the user to confirm).
class SelfUpdater : public Node {
	GDCLASS(SelfUpdater, Node);

public:
	enum State {
		STATE_IDLE,
		STATE_DEV_BUILD, // Development builds never update themselves.
		STATE_CHECKING,
		STATE_UP_TO_DATE,
		STATE_AVAILABLE,
		STATE_DOWNLOADING,
		STATE_INSTALLING,
		STATE_INSTALLED,
		STATE_ERROR,
	};

	enum Mode {
		MODE_DISABLED,
		MODE_NOTIFY, // Check and tell; the user starts the update.
		MODE_AUTO, // Check, download and install by itself.
	};

	struct Release {
		int build = 0;
		String tag;
		String name;
		String notes;
		String page_url;
		String asset_name;
		String asset_url;
		int64_t asset_size = 0;
		String sums_url;
		// The export templates published with the release (Nintendo 3DS + its CIA tools).
		String templates_url;
		int64_t templates_size = 0;
	};

private:
	static SelfUpdater *singleton;

	HTTPRequest *http_api = nullptr;
	HTTPRequest *http_list = nullptr;
	Vector<Release> listed;
	HTTPRequest *http_sums = nullptr;
	HTTPRequest *http_download = nullptr;
	Timer *start_timer = nullptr;
	Timer *periodic_timer = nullptr;
	Timer *progress_timer = nullptr;

	State state = STATE_IDLE;
	String message;
	double progress = 0.0;
	Release release;
	bool install_when_found = false;
	String expected_sha256;
	String download_path;
	// Where this program lives, read once at start: after the file is renamed, the operating system may report
	// the renamed path (/proc/self/exe on Linux), which must never be used to find or relaunch the program.
	String exe_path;
	String installed_exe;

	// After a new editor is installed, the export templates are downloaded too (see network/connection/download_templates):
	// first the official ones for this Godot version if they are missing, then the ones published with the release.
	enum TemplatesStep {
		TPL_NONE,
		TPL_OFFICIAL,
		TPL_RELEASE,
		TPL_DONE,
	};
	TemplatesStep templates_step = TPL_NONE;
	String templates_file;
	String templates_label;
	String templates_note;
	String sums_text;
	Thread extract_thread;
	SafeFlag extract_running;
	SafeFlag extract_done;
	bool extract_ok = false;
	String extract_error;
	String extract_source;

	void _templates_begin();
	void _templates_next();
	void _templates_finish();
	bool _templates_download(const String &p_url, const String &p_file, const String &p_label);
	void _templates_downloaded(int p_result, int p_code);
	void _templates_extract_finished();
	static void _extract_templates_thread(void *p_self);
	static String _templates_dir();

	void _set_state(State p_state, const String &p_message);
	void _configure_http(HTTPRequest *p_http);

	Release _parse_release(const Dictionary &p_release) const;
	void _list_completed(int p_result, int p_code, const PackedStringArray &p_headers, const PackedByteArray &p_body);
	void _api_completed(int p_result, int p_code, const PackedStringArray &p_headers, const PackedByteArray &p_body);
	void _sums_completed(int p_result, int p_code, const PackedStringArray &p_headers, const PackedByteArray &p_body);
	void _download_completed(int p_result, int p_code, const PackedStringArray &p_headers, const PackedByteArray &p_body);
	void _update_progress();
	void _scheduled_check();

	void _install(const String &p_file);
	Error _install_desktop(const String &p_zip, String &r_error);
	void _fail(const String &p_error);

	static String _download_dir();
	static void _cleanup_old_files();

protected:
	static void _bind_methods();

public:
	static SelfUpdater *get_singleton() { return singleton; }

	// The release number this binary was built as (0 = development build).
	static int get_build_id();
	static String get_repository();
	static String get_api_url();
	static String get_platform_asset_name();
	static Mode get_mode();
	// "Stable" (default) only follows normal releases; "Include pre-releases" also follows pre-releases.
	static bool include_prereleases();
	static bool is_online_allowed();
	static int parse_build_from_tag(const String &p_tag);
	// Looks up the hash of `p_file` in the text of a SHA256SUMS file.
	static String find_sha256(const String &p_sums, const String &p_file);
	static Error extract_zip(const String &p_zip, const String &p_dest, Vector<String> &r_files, String &r_error);

	// Starts the periodic checks: once shortly after start and then every few hours.
	void start();

	// Checks now; installs by itself when `p_install` is true and a newer release exists.
	void check_now(bool p_install);
	// Downloads and installs the release found by the last check.
	void install_available(bool p_allow_older = false);
	// Lists the latest published releases (newest first) to let the user go back to an older build.
	void list_releases();
	const Vector<Release> &get_listed_releases() const { return listed; }
	// Installs one of the listed releases, even an older one.
	void install_release(int p_build);

	State get_state() const { return state; }
	String get_message() const { return message; }
	double get_progress() const { return progress; }
	const Release &get_release() const { return release; }
	// The program to launch to run the version that was just installed (empty if nothing was installed).
	String get_installed_executable() const { return installed_exe; }
	bool is_busy() const { return state == STATE_CHECKING || state == STATE_DOWNLOADING || state == STATE_INSTALLING; }

	SelfUpdater();
	~SelfUpdater();
};
