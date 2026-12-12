/**************************************************************************/
/*  ai_store.cpp                                                          */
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

#include "ai_store.h"

#include "core/crypto/crypto_core.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/math/random_number_generator.h"
#include "core/os/time.h"
#include "editor/file_system/editor_paths.h"

const char *AIStore::DATA_DIR_NAME = ".godot_ai";

namespace {
struct ChatInfoNewestFirst {
	bool operator()(const Dictionary &p_a, const Dictionary &p_b) const {
		return (double)p_a.get("updated", 0.0) > (double)p_b.get("updated", 0.0);
	}
};
} // namespace

// ------------------------------------------------------------------- AIChat

Dictionary AIChat::to_dict() const {
	Dictionary d;
	d["id"] = id;
	d["title"] = title;
	d["created"] = created;
	d["updated"] = updated;
	d["provider_id"] = provider_id;
	d["model"] = model;
	Array msgs;
	for (const AIMessage &m : messages) {
		msgs.push_back(m.to_dict());
	}
	d["messages"] = msgs;
	return d;
}

AIChat AIChat::from_dict(const Dictionary &p_dict) {
	AIChat c;
	c.id = p_dict.get("id", "");
	c.title = p_dict.get("title", "");
	c.created = p_dict.get("created", 0.0);
	c.updated = p_dict.get("updated", 0.0);
	c.provider_id = p_dict.get("provider_id", "");
	c.model = p_dict.get("model", "");
	for (const Variant &mv : Array(p_dict.get("messages", Array()))) {
		c.messages.push_back(AIMessage::from_dict(mv));
	}
	return c;
}

// ------------------------------------------------------------------- Paths

String AIStore::data_dir() {
	return String("res://") + DATA_DIR_NAME;
}

String AIStore::chats_dir() {
	return data_dir() + "/chats";
}

String AIStore::backups_dir() {
	return data_dir() + "/backups";
}

void AIStore::ensure_data_dir() {
	if (DirAccess::dir_exists_absolute(chats_dir())) {
		return;
	}
	DirAccess::make_dir_recursive_absolute(chats_dir());
	DirAccess::make_dir_recursive_absolute(backups_dir());
	// Keep the editor from importing this folder and plain git from listing it.
	const String marker = data_dir() + "/.gdignore";
	if (!FileAccess::exists(marker)) {
		Ref<FileAccess> f = FileAccess::open(marker, FileAccess::WRITE);
	}
	const String gitignore = "res://.gitignore";
	if (FileAccess::exists(gitignore)) {
		String text = FileAccess::get_file_as_string(gitignore);
		if (!text.contains(DATA_DIR_NAME)) {
			Ref<FileAccess> f = FileAccess::open(gitignore, FileAccess::WRITE);
			if (f.is_valid()) {
				if (!text.is_empty() && !text.ends_with("\n")) {
					text += "\n";
				}
				f->store_string(text + String(DATA_DIR_NAME) + "/\n");
			}
		}
	}
}

String AIStore::new_id(const String &p_prefix) {
	Ref<RandomNumberGenerator> rng;
	rng.instantiate();
	rng->randomize();
	return vformat("%s_%d_%s", p_prefix, (int64_t)Time::get_singleton()->get_unix_time_from_system(), String::num_int64(rng->randi() % 0xFFFFFF, 16));
}

// --------------------------------------------------------------- Providers

static String _providers_path() {
	return EditorPaths::get_singleton()->get_config_dir().path_join("ai_providers.json");
}

Vector<AIProviderConfig> AIStore::default_providers() {
	Vector<AIProviderConfig> list;
	const AIProviderConfig::Type types[] = { AIProviderConfig::TYPE_OPENAI, AIProviderConfig::TYPE_ANTHROPIC, AIProviderConfig::TYPE_GEMINI };
	const char *names[] = { "ChatGPT (OpenAI)", "Claude (Anthropic)", "Gemini (Google)" };
	for (int i = 0; i < 3; i++) {
		AIProviderConfig c;
		c.id = AIProviderConfig::type_to_string(types[i]);
		c.name = names[i];
		c.type = types[i];
		c.model = AIProviderConfig::default_model(types[i]);
		list.push_back(c);
	}
	return list;
}

void AIStore::load_providers(Vector<AIProviderConfig> &r_providers, String &r_selected_id) {
	r_providers.clear();
	r_selected_id = String();
	const String path = _providers_path();
	if (FileAccess::exists(path)) {
		const Variant parsed = JSON::parse_string(FileAccess::get_file_as_string(path));
		if (parsed.get_type() == Variant::DICTIONARY) {
			const Dictionary d = parsed;
			for (const Variant &pv : Array(d.get("providers", Array()))) {
				AIProviderConfig c = AIProviderConfig::from_dict(pv);
				if (!c.id.is_empty()) {
					r_providers.push_back(c);
				}
			}
			r_selected_id = d.get("selected", "");
		}
	}
	if (r_providers.is_empty()) {
		r_providers = default_providers();
	}
	bool found = false;
	for (const AIProviderConfig &c : r_providers) {
		found = found || c.id == r_selected_id;
	}
	if (!found) {
		r_selected_id = r_providers[0].id;
	}
}

bool AIStore::save_providers(const Vector<AIProviderConfig> &p_providers, const String &p_selected_id) {
	Array list;
	for (const AIProviderConfig &c : p_providers) {
		list.push_back(c.to_dict());
	}
	Dictionary d;
	d["providers"] = list;
	d["selected"] = p_selected_id;

	const String path = _providers_path();
	DirAccess::make_dir_recursive_absolute(path.get_base_dir());
	Ref<FileAccess> f = FileAccess::open(path, FileAccess::WRITE);
	if (f.is_null()) {
		return false;
	}
	f->store_string(JSON::stringify(d, "\t"));
	f.unref();
	// The file holds API keys: readable by the owner only.
	FileAccess::set_unix_permissions(path, BitField<FileAccess::UnixPermissionFlags>((int)FileAccess::UNIX_READ_OWNER | (int)FileAccess::UNIX_WRITE_OWNER));
	return true;
}

// -------------------------------------------------------------------- Chats

Vector<Dictionary> AIStore::list_chats() {
	Vector<Dictionary> result;
	Ref<DirAccess> dir = DirAccess::open(chats_dir());
	if (dir.is_null()) {
		return result;
	}
	for (const String &file : dir->get_files()) {
		if (!file.ends_with(".json")) {
			continue;
		}
		const Variant parsed = JSON::parse_string(FileAccess::get_file_as_string(chats_dir().path_join(file)));
		if (parsed.get_type() != Variant::DICTIONARY) {
			continue;
		}
		const Dictionary d = parsed;
		Dictionary info;
		info["id"] = d.get("id", file.get_basename());
		info["title"] = d.get("title", "");
		info["updated"] = d.get("updated", 0.0);
		result.push_back(info);
	}
	// Most recent first.
	result.sort_custom<ChatInfoNewestFirst>();
	return result;
}

bool AIStore::load_chat(const String &p_id, AIChat &r_chat) {
	const String path = chats_dir().path_join(p_id + ".json");
	if (!FileAccess::exists(path)) {
		return false;
	}
	const Variant parsed = JSON::parse_string(FileAccess::get_file_as_string(path));
	if (parsed.get_type() != Variant::DICTIONARY) {
		return false;
	}
	r_chat = AIChat::from_dict(parsed);
	if (r_chat.id.is_empty()) {
		r_chat.id = p_id;
	}
	return true;
}

bool AIStore::save_chat(const AIChat &p_chat) {
	ensure_data_dir();
	Ref<FileAccess> f = FileAccess::open(chats_dir().path_join(p_chat.id + ".json"), FileAccess::WRITE);
	if (f.is_null()) {
		return false;
	}
	f->store_string(JSON::stringify(p_chat.to_dict(), "\t"));
	return true;
}

void AIStore::delete_chat(const String &p_id) {
	DirAccess::remove_absolute(chats_dir().path_join(p_id + ".json"));
	const String backups = backups_dir().path_join(p_id);
	Ref<DirAccess> dir = DirAccess::open(backups);
	if (dir.is_valid()) {
		for (const String &file : dir->get_files()) {
			DirAccess::remove_absolute(backups.path_join(file));
		}
		dir.unref();
		DirAccess::remove_absolute(backups);
	}
}

// ----------------------------------------------------------------- Settings

Dictionary AIStore::load_settings() {
	const String path = data_dir().path_join("settings.json");
	if (FileAccess::exists(path)) {
		const Variant parsed = JSON::parse_string(FileAccess::get_file_as_string(path));
		if (parsed.get_type() == Variant::DICTIONARY) {
			return parsed;
		}
	}
	return Dictionary();
}

void AIStore::save_settings(const Dictionary &p_settings) {
	ensure_data_dir();
	Ref<FileAccess> f = FileAccess::open(data_dir().path_join("settings.json"), FileAccess::WRITE);
	if (f.is_valid()) {
		f->store_string(JSON::stringify(p_settings, "\t"));
	}
}
