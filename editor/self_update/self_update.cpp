/**************************************************************************/
/*  self_update.cpp                                                       */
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

#include "self_update.h"

#include "core/config/engine.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/io/zip_io.h"
#include "core/object/callable_mp.h"
#include "core/os/os.h"
#include "core/version.h"
#include "editor/file_system/editor_paths.h"
#include "editor/settings/editor_settings.h"
#include "scene/main/http_request.h"
#include "scene/main/timer.h"

#ifndef GODOTGIT_BUILD_ID
#define GODOTGIT_BUILD_ID 0
#endif

SelfUpdater *SelfUpdater::singleton = nullptr;

static const char *DEFAULT_REPOSITORY = "IkerPlays/GodotGit";
static const char *SUMS_ASSET_NAME = "SHA256SUMS.txt";
static const char *TEMPLATES_ASSET_NAME = "GodotGit-3ds-templates.tpz";
static const double CHECK_DELAY_SECONDS = 5.0;
static const double CHECK_INTERVAL_SECONDS = 6.0 * 3600.0;

// ------------------------------------------------------------------ Environment

int SelfUpdater::get_build_id() {
	// Lets tests (and forks) pretend to be another build.
	const String forced = OS::get_singleton()->get_environment("GODOT_SELF_UPDATE_BUILD").strip_edges();
	if (!forced.is_empty()) {
		return forced.to_int();
	}
	return GODOTGIT_BUILD_ID;
}

String SelfUpdater::get_repository() {
	const String custom = OS::get_singleton()->get_environment("GODOT_SELF_UPDATE_REPO").strip_edges();
	return custom.is_empty() ? String(DEFAULT_REPOSITORY) : custom;
}

String SelfUpdater::get_api_url() {
	String url = OS::get_singleton()->get_environment("GODOT_SELF_UPDATE_API_URL").strip_edges();
	if (url.is_empty()) {
		url = "https://api.github.com";
	}
	while (url.ends_with("/")) {
		url = url.trim_suffix("/");
	}
	return url;
}

String SelfUpdater::get_platform_asset_name() {
#if defined(WINDOWS_ENABLED) || (defined(LINUXBSD_ENABLED) && !defined(ANDROID_ENABLED) && !defined(MACOS_ENABLED))
	const String arch = Engine::get_singleton()->get_architecture_name();
#endif
#if defined(WINDOWS_ENABLED)
	return "GodotGit-windows-" + arch + ".zip";
#elif defined(MACOS_ENABLED)
	return "GodotGit-macos-universal.zip";
#elif defined(ANDROID_ENABLED)
	return "GodotGit-android-editor.apk";
#elif defined(LINUXBSD_ENABLED)
	return "GodotGit-linux-" + arch + ".zip";
#else
	return String();
#endif
}

SelfUpdater::Mode SelfUpdater::get_mode() {
	if (!EditorSettings::get_singleton()) {
		return MODE_DISABLED;
	}
	return (Mode)CLAMP((int)EDITOR_GET("network/connection/check_for_updates"), 0, 2);
}

bool SelfUpdater::include_prereleases() {
	return EditorSettings::get_singleton() && (int)EDITOR_GET("network/connection/update_channel") == 1;
}

bool SelfUpdater::is_online_allowed() {
	return EditorSettings::get_singleton() && int(EDITOR_GET("network/connection/network_mode")) == EditorSettings::NETWORK_ONLINE;
}

int SelfUpdater::parse_build_from_tag(const String &p_tag) {
	if (!p_tag.begins_with("build-")) {
		return 0;
	}
	const String number = p_tag.trim_prefix("build-");
	return number.is_valid_int() ? number.to_int() : 0;
}

// Reads "<64 hex>  <name>" lines (the output of `sha256sum`).
String SelfUpdater::find_sha256(const String &p_sums, const String &p_file) {
	for (const String &raw : p_sums.split("\n")) {
		const String line = raw.strip_edges();
		const int space = line.find_char(' ');
		if (space != 64) {
			continue;
		}
		const String hash = line.substr(0, 64).to_lower();
		const String name = line.substr(65).strip_edges().trim_prefix("*");
		if (name == p_file) {
			return hash;
		}
	}
	return String();
}

String SelfUpdater::_download_dir() {
#ifdef ANDROID_ENABLED
	// The APK must be somewhere the app's FileProvider can share with the system installer.
	return OS::get_singleton()->get_user_data_dir().path_join("self_update");
#else
	return EditorPaths::get_singleton()->get_cache_dir().path_join("self_update");
#endif
}

// ----------------------------------------------------------------- File helpers

static void _remove_recursive(const String &p_path) {
	if (DirAccess::dir_exists_absolute(p_path)) {
		Ref<DirAccess> dir = DirAccess::open(p_path);
		if (dir.is_valid()) {
			for (const String &d : dir->get_directories()) {
				_remove_recursive(p_path.path_join(d));
			}
			for (const String &f : dir->get_files()) {
				DirAccess::remove_absolute(p_path.path_join(f));
			}
		}
		DirAccess::remove_absolute(p_path);
	} else if (FileAccess::exists(p_path)) {
		DirAccess::remove_absolute(p_path);
	}
}

Error SelfUpdater::extract_zip(const String &p_zip, const String &p_dest, Vector<String> &r_files, String &r_error) {
	Ref<FileAccess> io_fa;
	zlib_filefunc_def io = zipio_create_io(&io_fa);
	unzFile pkg = unzOpen2(p_zip.utf8().get_data(), &io);
	if (!pkg) {
		r_error = TTR("The downloaded update is not a valid zip file.");
		return ERR_FILE_CORRUPT;
	}

	Error result = OK;
	int ret = unzGoToFirstFile(pkg);
	while (ret == UNZ_OK) {
		unz_file_info info;
		char fname[16384];
		if (unzGetCurrentFileInfo(pkg, &info, fname, sizeof(fname), nullptr, 0, nullptr, 0) != UNZ_OK) {
			result = ERR_FILE_CORRUPT;
			break;
		}
		const String name = String::utf8(fname);
		ret = UNZ_OK;

		if (name.begins_with("__MACOSX") || name.is_empty()) {
			ret = unzGoToNextFile(pkg);
			continue;
		}
		// Never write outside the destination folder.
		if (name.begins_with("/") || name.contains("..") || name.contains(":") || name.contains("\\")) {
			r_error = vformat(TTR("The update contains an unsafe path (%s)."), name);
			result = ERR_INVALID_DATA;
			break;
		}
		const String target = p_dest.path_join(name);
		if (name.ends_with("/")) {
			DirAccess::make_dir_recursive_absolute(target);
			ret = unzGoToNextFile(pkg);
			continue;
		}
		DirAccess::make_dir_recursive_absolute(target.get_base_dir());

		Ref<FileAccess> out = FileAccess::open(target, FileAccess::WRITE);
		if (out.is_null()) {
			r_error = vformat(TTR("Could not write %s."), target);
			result = ERR_FILE_CANT_WRITE;
			break;
		}
		if (unzOpenCurrentFile(pkg) != UNZ_OK) {
			result = ERR_FILE_CORRUPT;
			break;
		}
		Vector<uint8_t> buffer;
		buffer.resize(1 << 20);
		int read = 0;
		while ((read = unzReadCurrentFile(pkg, buffer.ptrw(), buffer.size())) > 0) {
			out->store_buffer(buffer.ptr(), read);
		}
		unzCloseCurrentFile(pkg);
		out.unref();
		if (read < 0) {
			r_error = TTR("The downloaded update is damaged.");
			result = ERR_FILE_CORRUPT;
			break;
		}
		// Keep the executable bit (zips made on Unix store the mode in the high bits).
		if ((info.version >> 8) == 3) {
			const int mode = (info.external_fa >> 16) & 0xFFFF;
			if (mode & 0111) {
				FileAccess::set_unix_permissions(target, BitField<FileAccess::UnixPermissionFlags>(mode & 0777));
			}
		}
		r_files.push_back(name);
		ret = unzGoToNextFile(pkg);
	}
	unzClose(pkg);
	if (result == OK && r_files.is_empty()) {
		r_error = TTR("The downloaded update is empty.");
		result = ERR_FILE_CORRUPT;
	}
	return result;
}

// Replaces `p_dest` with `p_new`, keeping the old file as "<dest>.old". Works on a running executable: the
// operating system keeps the old one alive until the process ends.
[[maybe_unused]] static Error _swap_file(const String &p_new, const String &p_dest, bool p_executable, Vector<String> &r_old_files, String &r_error) {
	const String staged = p_dest + ".new";
	const String old = p_dest + ".old";
	DirAccess::make_dir_recursive_absolute(p_dest.get_base_dir());
	if (FileAccess::exists(staged)) {
		DirAccess::remove_absolute(staged);
	}
	if (DirAccess::copy_absolute(p_new, staged) != OK) {
		r_error = vformat(TTR("Could not write %s (no permission? try running the editor as the user that installed it)."), staged);
		return ERR_FILE_CANT_WRITE;
	}
	if (p_executable) {
		FileAccess::set_unix_permissions(staged, BitField<FileAccess::UnixPermissionFlags>(0755));
	}
	const bool existed = FileAccess::exists(p_dest);
	if (existed) {
		if (FileAccess::exists(old)) {
			DirAccess::remove_absolute(old);
		}
		if (DirAccess::rename_absolute(p_dest, old) != OK) {
			DirAccess::remove_absolute(staged);
			r_error = vformat(TTR("Could not replace %s."), p_dest);
			return ERR_FILE_CANT_WRITE;
		}
	}
	if (DirAccess::rename_absolute(staged, p_dest) != OK) {
		if (existed) {
			DirAccess::rename_absolute(old, p_dest); // Put the previous version back.
		}
		r_error = vformat(TTR("Could not install %s."), p_dest);
		return ERR_FILE_CANT_WRITE;
	}
	if (existed) {
		r_old_files.push_back(old);
	}
	return OK;
}

static String _pending_cleanup_path(const String &p_dir) {
	return p_dir.path_join("pending_cleanup.json");
}

void SelfUpdater::_cleanup_old_files() {
	const String path = _pending_cleanup_path(_download_dir());
	if (!FileAccess::exists(path)) {
		return;
	}
	const Variant parsed = JSON::parse_string(FileAccess::get_file_as_string(path));
	Array remaining;
	if (parsed.get_type() == Variant::ARRAY) {
		for (const Variant &v : Array(parsed)) {
			const String old = v;
			_remove_recursive(old);
			if (FileAccess::exists(old) || DirAccess::dir_exists_absolute(old)) {
				remaining.push_back(old); // Still in use (an old editor is still running): try again later.
			}
		}
	}
	if (remaining.is_empty()) {
		DirAccess::remove_absolute(path);
	} else {
		Ref<FileAccess> f = FileAccess::open(path, FileAccess::WRITE);
		if (f.is_valid()) {
			f->store_string(JSON::stringify(remaining));
		}
	}
}

// ---------------------------------------------------------------------- Install

Error SelfUpdater::_install_desktop(const String &p_zip, String &r_error) {
	const String exe = exe_path;
	const String work = _download_dir();
	const String extract_dir = work.path_join("extracted");
	_remove_recursive(extract_dir);
	DirAccess::make_dir_recursive_absolute(extract_dir);

	Vector<String> files;
	Error err = extract_zip(p_zip, extract_dir, files, r_error);
	if (err != OK) {
		_remove_recursive(extract_dir);
		return err;
	}

	Vector<String> old_files;

#ifdef MACOS_ENABLED
	// The update is an app bundle: swap the whole bundle.
	const int marker = exe.find(".app/Contents/MacOS/");
	if (marker == -1) {
		r_error = TTR("This editor is not running from an app bundle, so it cannot update itself.");
		_remove_recursive(extract_dir);
		return ERR_UNAVAILABLE;
	}
	const String bundle = exe.substr(0, marker + 4);
	String new_bundle;
	for (const String &f : files) {
		if (f.get_slice("/", 0).ends_with(".app")) {
			new_bundle = extract_dir.path_join(f.get_slice("/", 0));
			break;
		}
	}
	if (new_bundle.is_empty()) {
		r_error = TTR("The update does not contain an app bundle.");
		_remove_recursive(extract_dir);
		return ERR_FILE_CORRUPT;
	}
	const String old_bundle = bundle + ".old";
	_remove_recursive(old_bundle);
	if (DirAccess::rename_absolute(bundle, old_bundle) != OK) {
		r_error = vformat(TTR("Could not replace %s."), bundle);
		_remove_recursive(extract_dir);
		return ERR_FILE_CANT_WRITE;
	}
	if (DirAccess::rename_absolute(new_bundle, bundle) != OK) {
		DirAccess::rename_absolute(old_bundle, bundle);
		r_error = vformat(TTR("Could not install %s."), bundle);
		_remove_recursive(extract_dir);
		return ERR_FILE_CANT_WRITE;
	}
	old_files.push_back(old_bundle);
#else
	// The main program replaces the running executable (whatever it is called); the other files (DLLs...) go next to it.
	String main_file;
	for (const String &f : files) {
		if (f.contains("/")) {
			continue;
		}
#ifdef WINDOWS_ENABLED
		if (f.to_lower().ends_with(".exe")) {
			main_file = f;
			break;
		}
#else
		if (f.begins_with("godot")) {
			main_file = f;
			break;
		}
#endif
	}
	if (main_file.is_empty()) {
		r_error = TTR("The update does not contain the editor program.");
		_remove_recursive(extract_dir);
		return ERR_FILE_CORRUPT;
	}
	const String base = exe.get_base_dir();
	// Support files first, the program last: if anything fails midway the editor still starts.
	for (const String &f : files) {
		if (f == main_file || f.ends_with("/")) {
			continue;
		}
		err = _swap_file(extract_dir.path_join(f), base.path_join(f), false, old_files, r_error);
		if (err != OK) {
			_remove_recursive(extract_dir);
			return err;
		}
	}
	err = _swap_file(extract_dir.path_join(main_file), exe, true, old_files, r_error);
	if (err != OK) {
		_remove_recursive(extract_dir);
		return err;
	}
#endif

	// Remember what to delete at the next start (the old program may still be running now).
	Array pending;
	const String list_path = _pending_cleanup_path(work);
	if (FileAccess::exists(list_path)) {
		const Variant existing = JSON::parse_string(FileAccess::get_file_as_string(list_path));
		if (existing.get_type() == Variant::ARRAY) {
			pending = existing;
		}
	}
	for (const String &o : old_files) {
		pending.push_back(o);
	}
	Ref<FileAccess> f = FileAccess::open(list_path, FileAccess::WRITE);
	if (f.is_valid()) {
		f->store_string(JSON::stringify(pending));
	}

	_remove_recursive(extract_dir);
	DirAccess::remove_absolute(p_zip);
	installed_exe = exe;
	return OK;
}

void SelfUpdater::_install(const String &p_file) {
	_set_state(STATE_INSTALLING, TTR("Installing the update..."));
#ifdef ANDROID_ENABLED
	// Android always asks the user to confirm an installation: hand the APK to the system installer.
	if (OS::get_singleton()->shell_open(p_file) != OK) {
		_fail(TTR("Could not open the Android installer."));
		return;
	}
	_set_state(STATE_INSTALLED, TTR("Update downloaded. Confirm the installation in the Android dialog."));
#else
	String error;
	if (_install_desktop(p_file, error) != OK) {
		_fail(error);
		return;
	}
	// The editor itself is in place; now the export templates (best effort), then tell the user.
	_templates_begin();
	return;
#endif
	emit_signal("installed", release.build);
}

// ----------------------------------------------------------------- Export templates

String SelfUpdater::_templates_dir() {
	return EditorPaths::get_singleton()->get_export_templates_dir().path_join(GODOT_VERSION_FULL_CONFIG);
}

static Error _move_tree(const String &p_src, const String &p_dst) {
	DirAccess::make_dir_recursive_absolute(p_dst);
	Ref<DirAccess> dir = DirAccess::open(p_src);
	if (dir.is_null()) {
		return ERR_CANT_OPEN;
	}
	Vector<String> files;
	Vector<String> dirs;
	dir->list_dir_begin();
	String name = dir->get_next();
	while (!name.is_empty()) {
		if (name != "." && name != "..") {
			(dir->current_is_dir() ? dirs : files).push_back(name);
		}
		name = dir->get_next();
	}
	dir->list_dir_end();
	for (const String &f : files) {
		const String target = p_dst.path_join(f);
		if (FileAccess::exists(target)) {
			DirAccess::remove_absolute(target);
		}
		if (DirAccess::rename_absolute(p_src.path_join(f), target) != OK) {
			const Error err = DirAccess::copy_absolute(p_src.path_join(f), target);
			if (err != OK) {
				return err;
			}
		}
	}
	for (const String &d : dirs) {
		const Error err = _move_tree(p_src.path_join(d), p_dst.path_join(d));
		if (err != OK) {
			return err;
		}
	}
	return OK;
}

void SelfUpdater::_templates_begin() {
	templates_note = String();
	templates_step = TPL_NONE;
	if (!(bool)EDITOR_GET("network/connection/download_templates") || !EditorPaths::get_singleton()) {
		_templates_finish();
		return;
	}
	_templates_next();
}

void SelfUpdater::_templates_next() {
	while (templates_step < TPL_DONE) {
		templates_step = TemplatesStep(templates_step + 1);
		const String work = _download_dir();
		DirAccess::make_dir_recursive_absolute(work);
		if (templates_step == TPL_OFFICIAL) {
			// Official templates exist for stable builds only; android_source.zip is in every complete set.
			const bool missing = !FileAccess::exists(_templates_dir().path_join("android_source.zip"));
			if (!missing || String(GODOT_VERSION_STATUS) != "stable") {
				continue;
			}
			const String url = vformat("https://github.com/godotengine/godot-builds/releases/download/%s-stable/Godot_v%s-stable_export_templates.tpz", GODOT_VERSION_NUMBER, GODOT_VERSION_NUMBER);
			if (_templates_download(url, work.path_join("official_templates.tpz"), TTR("official export templates"))) {
				return;
			}
		} else if (templates_step == TPL_RELEASE) {
			if (release.templates_url.is_empty() || find_sha256(sums_text, TEMPLATES_ASSET_NAME).is_empty()) {
				continue;
			}
			if (_templates_download(release.templates_url, work.path_join(TEMPLATES_ASSET_NAME), TTR("Nintendo 3DS templates"))) {
				return;
			}
		}
	}
	_templates_finish();
}

bool SelfUpdater::_templates_download(const String &p_url, const String &p_file, const String &p_label) {
	templates_file = p_file;
	templates_label = p_label;
	if (FileAccess::exists(p_file)) {
		DirAccess::remove_absolute(p_file);
	}
	progress = 0.0;
	_configure_http(http_download);
	http_download->set_download_file(p_file);
	Vector<String> headers;
	headers.push_back("User-Agent: GodotGit-Updater");
	headers.push_back("Accept: application/octet-stream");
	if (http_download->request(p_url, headers) != OK) {
		templates_note += vformat(TTR(" Could not download the %s."), p_label);
		return false;
	}
	_set_state(STATE_DOWNLOADING, vformat(TTR("Downloading the %s..."), p_label));
	progress_timer->start();
	return true;
}

void SelfUpdater::_templates_downloaded(int p_result, int p_code) {
	bool ok = p_result == HTTPRequest::RESULT_SUCCESS && p_code == 200 && FileAccess::exists(templates_file);
	if (ok && templates_step == TPL_RELEASE) {
		ok = FileAccess::get_sha256(templates_file).to_lower() == find_sha256(sums_text, TEMPLATES_ASSET_NAME);
	}
	if (!ok) {
		DirAccess::remove_absolute(templates_file);
		templates_note += vformat(TTR(" The %s could not be downloaded or failed the integrity check."), templates_label);
		_templates_next();
		return;
	}
	_set_state(STATE_INSTALLING, vformat(TTR("Installing the %s..."), templates_label));
	extract_source = templates_file;
	extract_done.clear();
	extract_running.set();
	extract_thread.start(_extract_templates_thread, this);
	progress_timer->start();
}

void SelfUpdater::_extract_templates_thread(void *p_self) {
	SelfUpdater *self = static_cast<SelfUpdater *>(p_self);
	const String tmp = self->extract_source.get_base_dir().path_join("templates_extract");
	_remove_recursive(tmp);
	Vector<String> files;
	self->extract_error = String();
	Error err = extract_zip(self->extract_source, tmp, files, self->extract_error);
	if (err == OK) {
		err = _move_tree(tmp.path_join("templates"), _templates_dir());
		if (err != OK) {
			self->extract_error = TTR("Could not write the export templates folder.");
		}
	}
	_remove_recursive(tmp);
	self->extract_ok = err == OK;
	self->extract_done.set();
}

void SelfUpdater::_templates_extract_finished() {
	extract_thread.wait_to_finish();
	extract_running.clear();
	DirAccess::remove_absolute(templates_file);
	if (!extract_ok) {
		templates_note += vformat(TTR(" The %s could not be installed: %s"), templates_label, extract_error);
	}
	_templates_next();
}

void SelfUpdater::_templates_finish() {
	progress_timer->stop();
	templates_step = TPL_NONE;
	progress = 1.0;
	_set_state(STATE_INSTALLED, vformat(TTR("Updated to GodotGit build %d. Restart the editor to use it."), release.build) + templates_note);
	emit_signal("installed", release.build);
}

// ----------------------------------------------------------------- State machine

SelfUpdater::SelfUpdater() {
	singleton = this;
	exe_path = OS::get_singleton()->get_executable_path();

	http_api = memnew(HTTPRequest);
	http_api->set_timeout(20.0);
	add_child(http_api);
	http_api->connect("request_completed", callable_mp(this, &SelfUpdater::_api_completed));

	http_list = memnew(HTTPRequest);
	http_list->set_timeout(20.0);
	add_child(http_list);
	http_list->connect("request_completed", callable_mp(this, &SelfUpdater::_list_completed));

	http_sums = memnew(HTTPRequest);
	http_sums->set_timeout(30.0);
	add_child(http_sums);
	http_sums->connect("request_completed", callable_mp(this, &SelfUpdater::_sums_completed));

	http_download = memnew(HTTPRequest);
	http_download->set_use_threads(true); // Big files: do not block the editor.
	http_download->set_timeout(0);
	add_child(http_download);
	http_download->connect("request_completed", callable_mp(this, &SelfUpdater::_download_completed));

	start_timer = memnew(Timer);
	start_timer->set_one_shot(true);
	start_timer->connect("timeout", callable_mp(this, &SelfUpdater::_scheduled_check));
	add_child(start_timer);

	periodic_timer = memnew(Timer);
	periodic_timer->set_one_shot(false);
	periodic_timer->set_wait_time(CHECK_INTERVAL_SECONDS);
	periodic_timer->connect("timeout", callable_mp(this, &SelfUpdater::_scheduled_check));
	add_child(periodic_timer);

	progress_timer = memnew(Timer);
	progress_timer->set_one_shot(false);
	progress_timer->set_wait_time(0.5);
	progress_timer->connect("timeout", callable_mp(this, &SelfUpdater::_update_progress));
	add_child(progress_timer);
}

SelfUpdater::~SelfUpdater() {
	if (extract_thread.is_started()) {
		extract_thread.wait_to_finish();
	}
	if (singleton == this) {
		singleton = nullptr;
	}
}

void SelfUpdater::_bind_methods() {
	ADD_SIGNAL(MethodInfo("state_changed", PropertyInfo(Variant::INT, "state"), PropertyInfo(Variant::STRING, "message")));
	ADD_SIGNAL(MethodInfo("releases_listed"));
	ADD_SIGNAL(MethodInfo("installed", PropertyInfo(Variant::INT, "build")));
}

void SelfUpdater::_configure_http(HTTPRequest *p_http) {
	if (EditorSettings::get_singleton()) {
		const String host = EDITOR_GET("network/http_proxy/host");
		const int port = EDITOR_GET("network/http_proxy/port");
		p_http->set_http_proxy(host, port);
		p_http->set_https_proxy(host, port);
	}
}

void SelfUpdater::_set_state(State p_state, const String &p_message) {
	state = p_state;
	message = p_message;
	if (p_state == STATE_ERROR || p_state == STATE_INSTALLED || p_state == STATE_AVAILABLE) {
		print_line("[GodotGit updater] " + message);
	} else {
		print_verbose("[GodotGit updater] " + message);
	}
	emit_signal("state_changed", (int)state, message);
}

void SelfUpdater::_fail(const String &p_error) {
	progress_timer->stop();
	_set_state(STATE_ERROR, p_error);
}

void SelfUpdater::start() {
	// Leftovers of a previous update are deleted once per process: never the ones this very process just made.
	static bool cleaned = false;
	if (!cleaned) {
		cleaned = true;
		_cleanup_old_files();
	}
	if (get_build_id() == 0) {
		_set_state(STATE_DEV_BUILD, TTR("Development build: automatic updates are off."));
		return;
	}
	if (!is_online_allowed() || get_mode() == MODE_DISABLED) {
		return;
	}
	start_timer->start(CHECK_DELAY_SECONDS);
	periodic_timer->start();
}

void SelfUpdater::_scheduled_check() {
	if (!is_online_allowed() || get_mode() == MODE_DISABLED || state == STATE_INSTALLED) {
		return;
	}
	check_now(get_mode() == MODE_AUTO);
}

void SelfUpdater::check_now(bool p_install) {
	if (is_busy() || state == STATE_INSTALLED) {
		return;
	}
	if (get_build_id() == 0) {
		_set_state(STATE_DEV_BUILD, TTR("Development build: automatic updates are off."));
		return;
	}
	if (get_platform_asset_name().is_empty()) {
		_fail(TTR("Automatic updates are not available on this platform."));
		return;
	}
	install_when_found = p_install;
	_configure_http(http_api);
	_set_state(STATE_CHECKING, TTR("Checking for updates..."));

	Vector<String> headers;
	headers.push_back("Accept: application/vnd.github+json");
	headers.push_back("User-Agent: GodotGit-Updater");
	headers.push_back("X-GitHub-Api-Version: 2022-11-28");
	const Error err = http_api->request(get_api_url() + "/repos/" + get_repository() + (include_prereleases() ? "/releases?per_page=10" : "/releases/latest"), headers);
	if (err != OK) {
		_fail(vformat(TTR("Could not check for updates (error %d)."), (int)err));
	}
}

SelfUpdater::Release SelfUpdater::_parse_release(const Dictionary &p_release) const {
	Release found;
	found.tag = p_release.get("tag_name", "");
	found.build = parse_build_from_tag(found.tag);
	found.name = p_release.get("name", "");
	found.notes = p_release.get("body", "");
	found.page_url = p_release.get("html_url", "");
	const String wanted = get_platform_asset_name();
	for (const Variant &av : Array(p_release.get("assets", Array()))) {
		const Dictionary a = av;
		const String name = a.get("name", "");
		if (name == wanted) {
			found.asset_name = name;
			found.asset_url = a.get("browser_download_url", "");
			found.asset_size = a.get("size", 0);
		} else if (name == SUMS_ASSET_NAME) {
			found.sums_url = a.get("browser_download_url", "");
		} else if (name == TEMPLATES_ASSET_NAME) {
			found.templates_url = a.get("browser_download_url", "");
			found.templates_size = a.get("size", 0);
		}
	}
	return found;
}

void SelfUpdater::list_releases() {
	if (!is_online_allowed() || http_list->get_http_client_status() != HTTPClient::STATUS_DISCONNECTED) {
		return;
	}
	_configure_http(http_list);
	Vector<String> headers;
	headers.push_back("Accept: application/vnd.github+json");
	headers.push_back("User-Agent: GodotGit-Updater");
	headers.push_back("X-GitHub-Api-Version: 2022-11-28");
	http_list->request(get_api_url() + "/repos/" + get_repository() + "/releases?per_page=10", headers);
}

void SelfUpdater::_list_completed(int p_result, int p_code, const PackedStringArray &p_headers, const PackedByteArray &p_body) {
	listed.clear();
	if (p_result == HTTPRequest::RESULT_SUCCESS && p_code == 200) {
		const Variant parsed = JSON::parse_string(String::utf8((const char *)p_body.ptr(), p_body.size()));
		if (parsed.get_type() == Variant::ARRAY) {
			for (const Variant &item : Array(parsed)) {
				const Dictionary d = item;
				if ((bool)d.get("draft", false)) {
					continue;
				}
				const Release r = _parse_release(d);
				if (r.build > 0 && !r.asset_url.is_empty()) {
					listed.push_back(r);
				}
			}
		}
	}
	emit_signal("releases_listed");
}

void SelfUpdater::install_release(int p_build) {
	for (const Release &r : listed) {
		if (r.build == p_build) {
			release = r;
			install_available(true);
			return;
		}
	}
}

void SelfUpdater::_api_completed(int p_result, int p_code, const PackedStringArray &p_headers, const PackedByteArray &p_body) {
	if (p_result != HTTPRequest::RESULT_SUCCESS) {
		_fail(vformat(TTR("Failed to check for updates (network error %d)."), p_result));
		return;
	}
	if (p_code == 404) {
		_set_state(STATE_UP_TO_DATE, TTR("No releases have been published yet."));
		return;
	}
	if (p_code != 200) {
		_fail(vformat(TTR("Failed to check for updates (GitHub answered HTTP %d)."), p_code));
		return;
	}
	const Variant parsed = JSON::parse_string(String::utf8((const char *)p_body.ptr(), p_body.size()));
	Dictionary rel;
	if (parsed.get_type() == Variant::ARRAY) {
		// Pre-release channel: the newest published (non-draft) release, pre-releases included.
		for (const Variant &item : Array(parsed)) {
			const Dictionary candidate = item;
			if (!(bool)candidate.get("draft", false) && parse_build_from_tag(candidate.get("tag_name", "")) > 0) {
				rel = candidate;
				break;
			}
		}
	} else if (parsed.get_type() == Variant::DICTIONARY) {
		rel = parsed;
	}
	if (rel.is_empty()) {
		_fail(TTR("Failed to read the release information."));
		return;
	}

	Release found = _parse_release(rel);
	if (found.build <= 0) {
		_fail(vformat(TTR("The latest release has an unknown tag (%s)."), found.tag));
		return;
	}
	const int current = get_build_id();
	if (found.build <= current) {
		release = found;
		_set_state(STATE_UP_TO_DATE, vformat(TTR("GodotGit is up to date (build %d)."), current));
		return;
	}
	if (found.asset_url.is_empty()) {
		_fail(vformat(TTR("Build %d has no file for this platform (%s)."), found.build, get_platform_asset_name()));
		return;
	}
	release = found;
	_set_state(STATE_AVAILABLE, vformat(TTR("Update available: GodotGit build %d (you have build %d)."), found.build, current));
	if (install_when_found) {
		install_available();
	}
}

void SelfUpdater::install_available(bool p_allow_older) {
	if (is_busy() || (!p_allow_older && release.build <= get_build_id()) || release.asset_url.is_empty()) {
		return;
	}
	if (release.sums_url.is_empty()) {
		_fail(TTR("The release has no checksum file; refusing to install an unverified update."));
		return;
	}
	progress = 0.0;
	templates_step = TPL_NONE;
	_configure_http(http_sums);
	_configure_http(http_download);
	_set_state(STATE_DOWNLOADING, vformat(TTR("Downloading GodotGit build %d..."), release.build));

	Vector<String> headers;
	headers.push_back("User-Agent: GodotGit-Updater");
	if (http_sums->request(release.sums_url, headers) != OK) {
		_fail(TTR("Could not download the checksums."));
	}
}

void SelfUpdater::_sums_completed(int p_result, int p_code, const PackedStringArray &p_headers, const PackedByteArray &p_body) {
	if (p_result != HTTPRequest::RESULT_SUCCESS || p_code != 200) {
		_fail(vformat(TTR("Could not download the checksums (%d)."), p_code));
		return;
	}
	sums_text = String::utf8((const char *)p_body.ptr(), p_body.size());
	expected_sha256 = find_sha256(sums_text, release.asset_name);
	if (expected_sha256.is_empty()) {
		_fail(vformat(TTR("The release checksums do not list %s; refusing to install."), release.asset_name));
		return;
	}

	const String dir = _download_dir();
	DirAccess::make_dir_recursive_absolute(dir);
	download_path = dir.path_join(release.asset_name);
	if (FileAccess::exists(download_path)) {
		DirAccess::remove_absolute(download_path);
	}
	http_download->set_download_file(download_path);
	Vector<String> headers;
	headers.push_back("User-Agent: GodotGit-Updater");
	headers.push_back("Accept: application/octet-stream");
	if (http_download->request(release.asset_url, headers) != OK) {
		_fail(TTR("Could not start the download."));
		return;
	}
	progress_timer->start();
}

void SelfUpdater::_update_progress() {
	if (extract_running.is_set()) {
		if (extract_done.is_set()) {
			progress_timer->stop();
			_templates_extract_finished();
		}
		return;
	}
	if (templates_step == TPL_OFFICIAL || templates_step == TPL_RELEASE) {
		const int64_t body = http_download->get_body_size();
		if (body > 0) {
			progress = CLAMP((double)http_download->get_downloaded_bytes() / (double)body, 0.0, 1.0);
		}
		_set_state(STATE_DOWNLOADING, vformat(TTR("Downloading the %s... %d%%"), templates_label, (int)(progress * 100)));
		return;
	}
	const int64_t total = http_download->get_body_size() > 0 ? http_download->get_body_size() : release.asset_size;
	if (total > 0) {
		progress = CLAMP((double)http_download->get_downloaded_bytes() / (double)total, 0.0, 1.0);
	}
	_set_state(STATE_DOWNLOADING, vformat(TTR("Downloading GodotGit build %d... %d%%"), release.build, (int)(progress * 100)));
}

void SelfUpdater::_download_completed(int p_result, int p_code, const PackedStringArray &p_headers, const PackedByteArray &p_body) {
	progress_timer->stop();
	if (templates_step == TPL_OFFICIAL || templates_step == TPL_RELEASE) {
		_templates_downloaded(p_result, p_code);
		return;
	}
	if (p_result != HTTPRequest::RESULT_SUCCESS || p_code != 200 || !FileAccess::exists(download_path)) {
		DirAccess::remove_absolute(download_path);
		_fail(vformat(TTR("The download failed (%d)."), p_code));
		return;
	}
	if (release.asset_size > 0) {
		Ref<FileAccess> f = FileAccess::open(download_path, FileAccess::READ);
		if (f.is_null() || (int64_t)f->get_length() != release.asset_size) {
			DirAccess::remove_absolute(download_path);
			_fail(TTR("The downloaded file is incomplete."));
			return;
		}
	}
	// Integrity: the file must match the checksum published with the release.
	if (FileAccess::get_sha256(download_path).to_lower() != expected_sha256) {
		DirAccess::remove_absolute(download_path);
		_fail(TTR("The downloaded update failed the integrity check and was discarded."));
		return;
	}
	progress = 1.0;
	_install(download_path);
}
