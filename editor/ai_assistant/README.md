# AI assistant (built into the editor)

A chat panel (**AI**, bottom panel) where you talk to an AI model that can look at your project and change it
directly: create and edit scripts, scenes and resources, move or delete files and change project settings.

## Providers

Open **Providers...** to add and configure providers. Included out of the box:

| Type | API | Notes |
|---|---|---|
| ChatGPT (OpenAI) | Chat Completions | `https://api.openai.com/v1` |
| Claude (Anthropic) | Messages | `https://api.anthropic.com` |
| Gemini (Google) | `generateContent` | `https://generativelanguage.googleapis.com` |
| Custom (OpenAI-compatible) | Chat Completions | Any server that speaks the OpenAI API: Ollama (`http://localhost:11434/v1`), LM Studio, OpenRouter, Groq, Mistral, DeepSeek, Together... |

Add as many as you want (several of the same type, for different accounts or servers). For each one set the
**server URL** (optional for the three official ones), the **model**, and the **API key**. **Fetch models** lists
the models your account can use; **Test connection** checks URL, key and model. If the key field is empty the usual
environment variable is used (`OPENAI_API_KEY`, `ANTHROPIC_API_KEY`, `GEMINI_API_KEY`/`GOOGLE_API_KEY`).

The model can also be changed per chat from the box next to the provider selector. Models must support tool
(function) calling to be able to change the project.

## What the assistant can do

It works in a loop: it sends the conversation, runs the tools the model asks for, sends the results back and
repeats until the model answers (at most 25 steps per message; send another message to continue).

| Tool | What it does |
|---|---|
| `list_files`, `read_file`, `search_files` | Explore the project |
| `write_file`, `edit_file` | Create/replace a file, or replace an exact piece of text |
| `delete_file`, `move_file` | Delete or rename files |
| `validate_script` | Check a `.gd` file with Godot's own parser (the model fixes its errors) |
| `validate_project` | Check every `.gd` file of the project (except `addons/`) and list all the errors, so the model can fix them |
| `get_output` | Read the latest errors/warnings of the editor's Output panel (what went wrong when running the game) |
| `get_scene_tree` | Node tree of a `.tscn` scene (names, types, instanced scenes) |
| `get_project_info` | Name, Godot version, main scene, autoloads, open scenes, input actions |
| `set_project_setting` | Change a setting of `project.godot` |

After a change the editor rescans the filesystem and reloads open scenes and scripts. If you have the GitHub sync
connected, the changes are uploaded like any other edit.

## Safety

- Tools only see **inside the project** (`res://`): no `..`, no absolute paths, and the internal folders
  (`.git`, `.godot`, `.godotgit`, `.godot_ai`) are never accessible.
- `project.godot` and the GitHub link file are not written directly; use `set_project_setting`.
- A scene that is open in the editor with **unsaved changes** is never overwritten.
- Every change keeps a backup: **Undo last AI changes** restores everything the model changed since your last
  message (created files are removed, edited and deleted ones are restored, settings go back).
- Tick **Ask before changing files** to review each change and **Apply** or **Reject** it; the model is told
  when you reject something.
- **Stop** cancels the request in progress.

## Data and privacy

- Your messages, and the content of the project files the assistant reads, are sent to the provider you choose.
- API keys are stored only in the editor's configuration folder (`ai_providers.json`, readable by your user only),
  never in the project and never synchronized.
- Chats are saved per project in `res://.godot_ai/chats/` (with the backups used for undo). The folder is hidden from
  the editor, added to `.gitignore`, and never uploaded by the GitHub sync. Chats can be reopened, continued and
  deleted from the panel, and survive restarting the editor.

## Developer self-test

`GODOT_AI_SELFTEST="<provider id>|<prompt>"` sends one prompt as soon as the editor starts, prints the result and
quits (`GODOT_AI_SELFTEST_ASK=approve|reject` tests the approval flow, `GODOT_AI_SELFTEST_UNDO=1` undoes the
changes at the end, `GODOT_AI_SELFTEST_CONTINUE=1` continues the last chat, `GODOT_AI_SELFTEST_FETCH=<id>` tests
model listing and the connection).

## Files

| file | contents |
|---|---|
| `ai_types.*` | messages, tool calls and provider configuration |
| `ai_providers.*` | conversion to/from the OpenAI, Anthropic and Gemini wire formats |
| `ai_http.*` | asynchronous HTTP client |
| `ai_tools.*` | the tools, path sandbox, backups and undo |
| `ai_store.*` | persistence of providers, chats and settings |
| `ai_assistant.*` | the agent loop and chat management |
| `ai_assistant_dock.*` | the **AI** panel and the providers dialog |
| `ai_assistant_plugin.*` | built-in `EditorPlugin` |
