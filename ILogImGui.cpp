#include "ILogImGui.hpp"
#ifdef ILOG_IMGUI
#	include "utils/imgui_stdlib.h"
#	include <imgui_internal.h>
#	include <algorithm>
#	include <cctype>
#	include <span>
#	include <string_view>
#	include <vector>

namespace
{
struct ConsoleCommandHistory
{
	std::vector<std::string> commands;
	std::size_t              position{0};
	std::string              draft;
};

ConsoleCommandHistory console_command_history;
constexpr std::size_t max_console_history = 100;

struct ConsoleCompletion
{
	std::string input;
	int cursor{0};
	int replaceEnd{0};
	std::vector<ILog::CommandSuggestion> suggestions;
	int selected{-1};
	bool cycling{false};
	bool visible{false};
	bool browsing{false};
	bool focusInput{false};
	bool insertPending{false};
	std::string pending;
};

ConsoleCompletion console_completion;

enum class PromptAction
{
	none, line_start, line_end, char_left, char_right, word_left, word_right,
	delete_left, delete_right, kill_start, kill_end, kill_left_word, kill_right_word, yank,
	older, newer, search, accept_search, cancel_search
};

struct PromptBinding
{
	ImGuiKeyChord chord;
	PromptAction action;
	ILog::ConsoleShortcut help;
	ImGuiKeyChord alias{0};
	ImGuiInputFlags flags{ImGuiInputFlags_Repeat};
};

constexpr PromptBinding searchOlder{
	ImGuiMod_Ctrl | ImGuiKey_R, PromptAction::search, {"Ctrl+R", "Search history backward or cycle older matches"},
	0, ImGuiInputFlags_None};

constexpr PromptBinding editBindings[]{
	{ImGuiMod_Ctrl | ImGuiKey_A, PromptAction::line_start, {"Ctrl+A", "Move to the start of the line"}},
	{ImGuiMod_Ctrl | ImGuiKey_E, PromptAction::line_end, {"Ctrl+E", "Move to the end of the line"}},
	{ImGuiMod_Ctrl | ImGuiKey_B, PromptAction::char_left, {"Ctrl+B", "Move left one character"}},
	{ImGuiMod_Ctrl | ImGuiKey_F, PromptAction::char_right, {"Ctrl+F", "Move right one character"}},
	{ImGuiMod_Alt | ImGuiKey_B, PromptAction::word_left, {"Alt+B / Alt+Left", "Move backward one word"}, ImGuiMod_Alt | ImGuiKey_LeftArrow},
	{ImGuiMod_Alt | ImGuiKey_F, PromptAction::word_right, {"Alt+F / Alt+Right", "Move forward one word"}, ImGuiMod_Alt | ImGuiKey_RightArrow},
	{ImGuiMod_Ctrl | ImGuiKey_H, PromptAction::delete_left, {"Ctrl+H", "Delete the character on the left"}},
	{ImGuiMod_Ctrl | ImGuiKey_D, PromptAction::delete_right, {"Ctrl+D", "Delete the character on the right"}},
	{ImGuiMod_Ctrl | ImGuiKey_U, PromptAction::kill_start, {"Ctrl+U", "Cut to the start of the line"}},
	{ImGuiMod_Ctrl | ImGuiKey_K, PromptAction::kill_end, {"Ctrl+K", "Cut to the end of the line"}},
	{ImGuiMod_Alt | ImGuiKey_Backspace, PromptAction::kill_left_word, {"Alt+Backspace / Ctrl+W", "Cut the previous word"}, ImGuiMod_Ctrl | ImGuiKey_W},
	{ImGuiMod_Alt | ImGuiKey_D, PromptAction::kill_right_word, {"Alt+D", "Cut the next word"}},
	{ImGuiMod_Ctrl | ImGuiKey_Y, PromptAction::yank, {"Ctrl+Y", "Insert the last Readline cut"}, 0, ImGuiInputFlags_None},
	{ImGuiMod_Ctrl | ImGuiKey_P, PromptAction::older, {"Ctrl+P", "Recall the previous command"}},
	{ImGuiMod_Ctrl | ImGuiKey_N, PromptAction::newer, {"Ctrl+N", "Recall the next command"}},
	searchOlder,
};

constexpr PromptBinding searchBindings[]{
	searchOlder,
	{ImGuiMod_Ctrl | ImGuiKey_G, PromptAction::cancel_search, {"Ctrl+G / Esc", "Cancel history search and restore the draft"},
	 ImGuiKey_Escape, ImGuiInputFlags_None},
	{ImGuiKey_RightArrow, PromptAction::accept_search, {"Right", "Load the history search match for editing"}, 0, ImGuiInputFlags_None},
};

struct PromptInput
{
	PromptAction action{PromptAction::none};
	ImGuiKey key{ImGuiKey_None};
};

struct HistorySearch
{
	bool active{false};
	std::string draft;
	std::string query;
	int cursor{0};
	int selectionStart{0};
	int selectionEnd{0};
	std::size_t match{std::string::npos};
};

HistorySearch history_search;
std::string killed_text;

bool is_space(char character)
{
	return std::isspace(static_cast<unsigned char>(character)) != 0;
}

std::string trim_start(const std::string& input)
{
	const auto first = input.find_first_not_of(" \t\r\n\f\v");
	return first == std::string::npos ? std::string{} : input.substr(first);
}

bool matches_command(const std::string& input, const std::string& name)
{
	return !name.empty() && input.compare(0, name.size(), name) == 0 &&
	       (input.size() == name.size() || is_space(input[name.size()]));
}

const ILog::CommandType* find_command(const std::string& input)
{
	const ILog::CommandType* match = nullptr;
	for (const auto& command : ILog::LoggerInternal::get().commands)
		if (matches_command(input, command.cmd) && (!match || command.cmd.size() > match->cmd.size()))
			match = &command;
	return match;
}

void remember_input(ImGuiInputTextCallbackData* data)
{
	auto& completion = console_completion;
	completion.input.assign(data->Buf, static_cast<std::size_t>(data->BufTextLen));
	completion.cursor = data->CursorPos;
	completion.replaceEnd = data->CursorPos;
	while (completion.replaceEnd < data->BufTextLen && !is_space(data->Buf[completion.replaceEnd]))
		++completion.replaceEnd;
}

void replace_completion(ImGuiInputTextCallbackData* data, const std::string& candidate, bool finish)
{
	// Replace through the end of the token under the cursor, preserving later arguments.
	int first = 0;
	while (first < data->CursorPos && is_space(data->Buf[first]))
		++first;
	std::string replacement = candidate;
	if (finish && (console_completion.replaceEnd == data->BufTextLen ||
	               !is_space(data->Buf[console_completion.replaceEnd])))
		replacement += ' ';
	data->DeleteChars(first, console_completion.replaceEnd - first);
	data->InsertChars(first, replacement.c_str());
	data->CursorPos = first + static_cast<int>(replacement.size());
	data->SelectionStart = data->SelectionEnd = data->CursorPos;
	remember_input(data);
}

void refresh_suggestions()
{
	auto& completion = console_completion;
	completion.suggestions = ILog::ImGuiConsole::getCommandSuggestions(
	    completion.browsing ? std::string{} : completion.input.substr(0, static_cast<std::size_t>(completion.cursor)));
	completion.selected = -1;
	completion.cycling = false;
}

void refresh_suggestions(ImGuiInputTextCallbackData* data)
{
	remember_input(data);
	refresh_suggestions();
}

void toggle_command_browser()
{
	auto& completion = console_completion;
	completion.browsing = !completion.browsing;
	refresh_suggestions();
	completion.visible = completion.browsing || !trim_start(completion.input).empty();
}

PromptInput prompt_input(ImGuiID input)
{
	if (ImGui::GetActiveID() != input || !ImGui::IsWindowFocused() ||
	    ImGui::GetIO().AppFocusLost || ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup))
		return {};

	const auto bindings = history_search.active ? std::span<const PromptBinding>{searchBindings} : std::span<const PromptBinding>{editBindings};
	for (const auto& binding : bindings)
		for (const auto chord : {binding.chord, binding.alias})
			if (chord && ImGui::IsKeyChordPressed(chord, binding.flags, input))
				return {binding.action, static_cast<ImGuiKey>(chord & ~ImGuiMod_Mask_)};
	return {};
}

void set_cursor(ImGuiInputTextCallbackData* data, int position)
{
	data->CursorPos = data->SelectionStart = data->SelectionEnd = position;
}

void replace_line(ImGuiInputTextCallbackData* data, const std::string& text)
{
	data->DeleteChars(0, data->BufTextLen);
	data->InsertChars(0, text.c_str());
	set_cursor(data, data->BufTextLen);
}

bool is_utf8_continuation(char value)
{
	return (static_cast<unsigned char>(value) & 0xc0) == 0x80;
}

void edit_prompt(ImGuiInputTextCallbackData* data, PromptAction action)
{
	const std::string_view text(data->Buf, static_cast<std::size_t>(data->BufTextLen));
	const int cursor = data->CursorPos;
	const int selectionStart = std::min(data->SelectionStart, data->SelectionEnd);
	const int selectionEnd = std::max(data->SelectionStart, data->SelectionEnd);
	const bool selected = selectionStart != selectionEnd;
	int previous = std::max(0, cursor - 1);
	while (previous > 0 && is_utf8_continuation(text[previous])) --previous;
	int next = std::min(cursor + 1, data->BufTextLen);
	while (next < data->BufTextLen && is_utf8_continuation(text[next])) ++next;
	const auto word_left = [&] {
		int position = cursor;
		while (position > 0 && is_space(text[position - 1])) --position;
		while (position > 0 && !is_space(text[position - 1])) --position;
		return position;
	};
	const auto word_right = [&] {
		int position = cursor;
		while (position < data->BufTextLen && is_space(text[position])) ++position;
		while (position < data->BufTextLen && !is_space(text[position])) ++position;
		return position;
	};
	const auto kill = [&](int first, int last) {
		if (selected)
		{
			first = selectionStart;
			last = selectionEnd;
		}
		if (first == last) return;
		killed_text.assign(text.substr(first, last - first));
		data->DeleteChars(first, last - first);
	};
	switch (action)
	{
		case PromptAction::line_start: set_cursor(data, 0); break;
		case PromptAction::line_end: set_cursor(data, data->BufTextLen); break;
		case PromptAction::char_left: set_cursor(data, selected ? selectionStart : previous); break;
		case PromptAction::char_right: set_cursor(data, selected ? selectionEnd : next); break;
		case PromptAction::word_left: set_cursor(data, word_left()); break;
		case PromptAction::word_right: set_cursor(data, word_right()); break;
		case PromptAction::delete_left:
			data->DeleteChars(selected ? selectionStart : previous, selected ? selectionEnd - selectionStart : cursor - previous);
			break;
		case PromptAction::delete_right:
			data->DeleteChars(selected ? selectionStart : cursor, selected ? selectionEnd - selectionStart : next - cursor);
			break;
		case PromptAction::kill_start: kill(0, cursor); break;
		case PromptAction::kill_end: kill(cursor, data->BufTextLen); break;
		case PromptAction::kill_left_word: kill(word_left(), cursor); break;
		case PromptAction::kill_right_word: kill(cursor, word_right()); break;
		case PromptAction::yank:
			if (!killed_text.empty())
			{
				const int position = selected ? selectionStart : cursor;
				if (selected) data->DeleteChars(selectionStart, selectionEnd - selectionStart);
				data->InsertChars(position, killed_text.c_str());
				set_cursor(data, position + static_cast<int>(killed_text.size()));
			}
			break;
		default: break;
	}
}

bool update_history_search(ImGuiInputTextCallbackData* data, PromptAction action)
{
	auto& search = history_search;
	auto& history = console_command_history;
	switch (action)
	{
		case PromptAction::search:
			if (!search.active)
			{
				search.active = true;
				search.draft.assign(data->Buf, static_cast<std::size_t>(data->BufTextLen));
				search.cursor = data->CursorPos;
				search.selectionStart = data->SelectionStart;
				search.selectionEnd = data->SelectionEnd;
				replace_line(data, {});
			}
			break;
		case PromptAction::accept_search:
			if (search.match >= history.commands.size()) return true;
			replace_line(data, history.commands[search.match]);
			history.position = history.commands.size();
			history.draft.clear();
			search = {};
			return false;
		case PromptAction::cancel_search:
			replace_line(data, search.draft);
			data->CursorPos = search.cursor;
			data->SelectionStart = search.selectionStart;
			data->SelectionEnd = search.selectionEnd;
			search = {};
			return false;
		default:
			if (!search.active) return false;
			break;
	}
	const std::string_view query{data->Buf, static_cast<std::size_t>(data->BufTextLen)};
	if (query == search.query && action != PromptAction::search) return true;
	if (query != search.query)
	{
		search.query = query;
		search.match = std::string::npos;
	}
	const auto& commands = history.commands;
	for (std::size_t i = std::min(search.match, commands.size()); i > 0; --i)
		if (commands[i - 1].find(query) != std::string::npos)
		{
			search.match = i - 1;
			break;
		}
	return true;
}

void recall_command(ImGuiInputTextCallbackData* data, ImGuiKey key)
{
	auto& history = console_command_history;
	const auto size = history.commands.size();
	switch (key)
	{
		case ImGuiKey_UpArrow:
			if (size == 0) return;
			if (history.position == size)
				history.draft.assign(data->Buf, static_cast<std::size_t>(data->BufTextLen));
			if (history.position > 0) --history.position;
			break;
		case ImGuiKey_DownArrow:
			if (history.position == size) return;
			++history.position;
			break;
		default: return;
	}
	const auto& replacement = history.position == size ? history.draft : history.commands[history.position];
	replace_line(data, replacement);
	console_completion.browsing = false;
	refresh_suggestions(data);
	console_completion.visible = !replacement.empty();
}

int console_input_callback(ImGuiInputTextCallbackData* data)
{
	if (data->EventFlag == ImGuiInputTextFlags_CallbackCharFilter) return 1;
	const auto action = *static_cast<const PromptAction*>(data->UserData);
	if (update_history_search(data, action)) return 0;
	switch (action)
	{
		case PromptAction::older: recall_command(data, ImGuiKey_UpArrow); return 0;
		case PromptAction::newer: recall_command(data, ImGuiKey_DownArrow); return 0;
		case PromptAction::none: break;
		default: edit_prompt(data, action); break;
	}
	auto& completion = console_completion;
	if (completion.insertPending)
	{
		if (completion.browsing)
		{
			data->CursorPos = data->BufTextLen;
			completion.replaceEnd = data->BufTextLen;
		}
		replace_completion(data, completion.pending, true);
		completion.insertPending = false;
		completion.browsing = false;
		refresh_suggestions(data);
	}

	const bool edited = completion.input != data->Buf;
	if (edited || completion.cursor != data->CursorPos)
	{
		if (edited)
			completion.browsing = false;
		refresh_suggestions(data);
		completion.visible = completion.browsing || !trim_start(completion.input).empty();
	}

	if (data->EventFlag == ImGuiInputTextFlags_CallbackCompletion)
	{
		completion.browsing = false;
		if (!completion.cycling)
		{
			refresh_suggestions(data);
			if (completion.suggestions.size() == 1)
			{
				replace_completion(data, completion.suggestions.front().command, true);
				refresh_suggestions(data);
			}
			else if (!completion.suggestions.empty())
			{
				std::string common = completion.suggestions.front().command;
				for (const auto& suggestion : completion.suggestions)
				{
					std::size_t length = 0;
					while (length < common.size() && length < suggestion.command.size() &&
					       common[length] == suggestion.command[length])
						++length;
					common.resize(length);
				}
				// Never split a UTF-8 code point when completing a shared prefix.
				while (!common.empty() && common.size() < completion.suggestions.front().command.size() &&
				       (static_cast<unsigned char>(completion.suggestions.front().command[common.size()]) & 0xc0) == 0x80)
					common.pop_back();
				if (common.size() > trim_start(completion.input.substr(0, completion.cursor)).size())
					replace_completion(data, common, false);
				completion.cycling = true;
			}
		}
		else if (!completion.suggestions.empty())
		{
			completion.selected = (completion.selected + 1) % static_cast<int>(completion.suggestions.size());
			replace_completion(data, completion.suggestions[completion.selected].command, true);
		}
		completion.visible = true;
	}
	else if (data->EventFlag == ImGuiInputTextFlags_CallbackHistory)
		recall_command(data, data->EventKey);
	else if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_Space))
	{
		remember_input(data);
		toggle_command_browser();
	}
	return 0;
}

void remember_command(const std::string& command)
{
	auto& history = console_command_history;
	if (!trim_start(command).empty() && (history.commands.empty() || history.commands.back() != command))
	{
		history.commands.emplace_back(command);
		if (history.commands.size() > max_console_history)
			history.commands.erase(history.commands.begin());
	}
	history.position = history.commands.size();
	history.draft.clear();
}

void display_suggestions(bool inputActive)
{
	auto& completion = console_completion;
	const auto& suggestions = completion.suggestions;
	const auto rows = std::clamp(suggestions.size(), std::size_t{1}, std::size_t{6});
	const float height = ImGui::GetTextLineHeightWithSpacing() * rows;
	const bool open = ImGui::BeginChild("##CommandSuggestions", ImVec2(0, height), ImGuiChildFlags_None,
	    ImGuiWindowFlags_NoNavInputs | ImGuiWindowFlags_NoNavFocus);
	// Clicking a row can deactivate the input before the popup receives focus.
	const bool clickedPopup = ImGui::IsMouseClicked(ImGuiMouseButton_Left) &&
	    ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem);
	completion.visible = inputActive || clickedPopup || ImGui::IsWindowFocused();
	if (!completion.visible)
		completion.browsing = false;
	if (open && completion.visible)
	{
		if (suggestions.empty())
		{
			const auto prefix = trim_start(completion.input.substr(0, completion.cursor));
			const auto* usage = find_command(prefix);
			if (completion.browsing)
				ImGui::TextDisabled("No registered commands");
			else
				ImGui::TextDisabled("%s", usage && !usage->cmdHint.empty() ? usage->cmdHint.c_str() : "No matching commands");
		}
		for (std::size_t index = 0; index < suggestions.size(); ++index)
		{
			const auto& suggestion = suggestions[index];
			ImGui::PushID(static_cast<int>(index));
			const bool selected = completion.selected == static_cast<int>(index);
			const float commandWidth = ImGui::GetContentRegionAvail().x * 0.35f;
			if (ImGui::Selectable(suggestion.command.c_str(), selected, 0, ImVec2(commandWidth, 0)))
			{
				completion.pending = suggestion.command;
				completion.insertPending = true;
				completion.focusInput = true;
			}
			if (selected)
				ImGui::SetScrollHereY();
			if (ImGui::IsItemHovered() && ImGui::BeginTooltip())
			{
				ImGui::PushTextWrapPos(ImGui::GetFontSize() * 40);
				ImGui::TextUnformatted(suggestion.command.c_str());
				ImGui::TextUnformatted(suggestion.hint.c_str());
				ImGui::PopTextWrapPos();
				ImGui::EndTooltip();
			}
			ImGui::SameLine();
			ImGui::TextDisabled("%s", suggestion.hint.c_str());
			ImGui::PopID();
		}
	}
	ImGui::EndChild();
}
}

void ILog::ImGuiConsole::setLogColour(const ImVec4 colour, const LogType type) noexcept
{
	switch (type)
	{
	case ILOG_LOG_TYPE_WARNING:
		warning = colour;
		return;
	case ILOG_LOG_TYPE_ERROR:
		error = colour;
		return;
	case ILOG_LOG_TYPE_NOTE:
		note = colour;
		return;
	case ILOG_LOG_TYPE_SUCCESS:
		success = colour;
		return;
	case ILOG_LOG_TYPE_MESSAGE:
		message = colour;
		return;
	}
}
void ILog::ImGuiConsole::executeCommand(const std::string& cmd) noexcept
{
	const auto input = trim_start(cmd);
	if (input.empty())
		return;
	if (const auto* match = find_command(input))
	{
		const auto execute = match->func;
		if (execute)
			execute(input);
	}
	else
		addToMessageLog("Unknown command: " + input + ". Click Commands or type help to browse.", ILOG_LOG_TYPE_WARNING);
}

std::vector<ILog::CommandSuggestion> ILog::ImGuiConsole::getCommandSuggestions(const std::string& input)
{
	const auto prefix = trim_start(input);
	std::vector<CommandSuggestion> suggestions;
	for (const auto& command : LoggerInternal::get().commands)
	{
		if (command.cmd.empty())
			continue;
		if (command.cmd.compare(0, prefix.size(), prefix) == 0)
			suggestions.push_back({command.cmd, command.cmdHint});
		if (command.complete && prefix.size() > command.cmd.size() && matches_command(prefix, command.cmd))
		{
			for (const auto& candidate : command.complete(prefix))
				if (matches_command(candidate, command.cmd) && candidate.compare(0, prefix.size(), prefix) == 0)
					suggestions.push_back({candidate, command.cmdHint});
		}
	}
	std::sort(suggestions.begin(), suggestions.end(), [](const auto& left, const auto& right) {
		return left.command < right.command;
	});
	suggestions.erase(std::unique(suggestions.begin(), suggestions.end(), [](const auto& left, const auto& right) {
		return left.command == right.command;
	}), suggestions.end());
	return suggestions;
}

std::vector<ILog::ConsoleShortcut> ILog::ImGuiConsole::readlineShortcuts()
{
	std::vector<ConsoleShortcut> shortcuts;
	shortcuts.reserve(std::size(editBindings) + std::size(searchBindings) - 1);
	for (const auto& binding : editBindings)
		shortcuts.push_back(binding.help);
	for (const auto& binding : std::span{searchBindings}.subspan(1))
		shortcuts.push_back(binding.help);
	return shortcuts;
}

void ILog::ImGuiConsole::display(bool* bInteractingWithTextbox) const noexcept
{
	display(ConsoleOptions{}, bInteractingWithTextbox);
}

void ILog::ImGuiConsole::display(ConsoleOptions options, bool* bInteractingWithTextbox) const noexcept
{
	auto& logger = LoggerInternal::get();
	for (const auto& a : logger.messageLog)
	{
		ImVec4 colour;
		switch (a.second)
		{
		case ILOG_LOG_TYPE_WARNING:
			colour = warning;
			break;
		case ILOG_LOG_TYPE_ERROR:
			colour = error;
			break;
		case ILOG_LOG_TYPE_NOTE:
			colour = note;
			break;
		case ILOG_LOG_TYPE_SUCCESS:
			colour = success;
			break;
		case ILOG_LOG_TYPE_MESSAGE:
			colour = message;
			break;
		}
		ImGui::TextColored(colour, "%s", a.first.c_str());
	}

	static std::string command;
	const auto inputId = ImGui::GetID("##Input");
	auto input = options.readline ? prompt_input(inputId) : PromptInput{};
	if ((options.focusPrompt || !options.readline) && history_search.active)
	{
		if (ImGui::GetActiveID() == inputId) input.action = PromptAction::cancel_search;
		else
		{
			command = history_search.draft;
			history_search = {};
		}
	}
	if (console_completion.focusInput || (options.focusPrompt && ImGui::GetActiveID() != inputId))
		ImGui::SetKeyboardFocusHere();
	const bool wasBrowsing = console_completion.browsing;
	if (!history_search.active)
		ImGui::SetNextItemShortcut(ImGuiMod_Ctrl | ImGuiKey_Space);
	ImGuiInputTextFlags inputFlags = ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_CallbackHistory |
	                                ImGuiInputTextFlags_CallbackCompletion | ImGuiInputTextFlags_CallbackAlways;
	if (input.key != ImGuiKey_None && ImGui::GetIO().KeyMods == ImGuiMod_Alt)
		inputFlags |= ImGuiInputTextFlags_CallbackCharFilter;
	// InputText claims some keys again when it runs. Mask the accepted press while it handles native edits.
	auto* keyData = input.key == ImGuiKey_None ? nullptr : ImGui::GetKeyData(input.key);
	if (keyData) keyData->Down = false;
	const bool entered = ImGui::InputTextWithHint(
	        "##Input",
	        history_search.active ? "Search command history" : "Command or help <command>",
	        &command, inputFlags, console_input_callback, &input.action);
	if (keyData)
	{
		keyData->Down = true;
		ImGui::SetKeyOwner(input.key, inputId, ImGuiInputFlags_LockThisFrame);
	}
	const bool inputActive = ImGui::IsItemActive();
	if (inputActive)
		console_completion.focusInput = false;
	if (entered)
		ImGui::SetKeyboardFocusHere(-1);
	if (history_search.active && !inputActive && !entered)
	{
		command = history_search.draft;
		history_search = {};
	}
	if (history_search.active)
	{
		const auto& commands = console_command_history.commands;
		const bool found = history_search.match < commands.size();
		if (!entered || !found)
		{
			ImGui::TextWrapped("%s", found ? commands[history_search.match].c_str() : "No matching commands in history");
			ImGui::TextWrapped("Ctrl+R older match  |  Right edit  |  Enter run  |  Ctrl+G or Esc cancel");
			ImGui::SetScrollHereY(1.0f);
			return;
		}
		command = commands[history_search.match];
		history_search = {};
	}
	ImGui::SameLine();
	const bool sent = ImGui::Button("Send##consoleCommand");
	ImGui::SameLine();
	const bool browse = ImGui::Button("Commands##consoleCommands");
	ImGui::SetItemTooltip("Browse commands (Ctrl+Space). Tab completes and Enter runs the command.");
	if (entered || sent)
	{
		remember_command(command);
		executeCommand(command);
		command.clear();
		console_completion = {};
		console_completion.focusInput = sent;
		if (bInteractingWithTextbox != nullptr)
			*bInteractingWithTextbox = true;
	}
	else
	{
		if (browse)
		{
			toggle_command_browser();
			console_completion.focusInput = true;
		}
		if (console_completion.visible)
			display_suggestions(inputActive || console_completion.focusInput);
	}
	if (options.focusPrompt || (!wasBrowsing && console_completion.browsing) || ImGui::GetScrollY() >= ImGui::GetScrollMaxY())
		ImGui::SetScrollHereY(1.0f);
}

void ILog::ImGuiConsole::addToMessageLog(const std::string& msg, LogType type) noexcept
{
	LoggerInternal::get().messageLog.emplace_back(msg, type);
}

void ILog::ImGuiConsole::addCommand(const CommandType& cmd) noexcept
{
	LoggerInternal::get().commands.emplace_back(cmd);
}

void ILog::ImGuiConsole::showHelpMessage(const std::string& input) noexcept
{
	const auto path = trim_start(input.substr(sizeof("help") - 1));
	if (!path.empty())
	{
		if (const auto* command = find_command(path))
			addToMessageLog(command->help ? command->help(path) : command->cmdHint, ILOG_LOG_TYPE_MESSAGE);
		else
			addToMessageLog("No help for " + path + ". Type help to list commands.", ILOG_LOG_TYPE_WARNING);
		return;
	}
	addToMessageLog("Click Commands to browse. Type help followed by a command for usage.", ILOG_LOG_TYPE_NOTE);
	for (const auto& a : LoggerInternal::get().commands)
		addToMessageLog(std::string(a.cmd) + " - " + a.cmdHint, ILOG_LOG_TYPE_MESSAGE);
}

void ILog::ImGuiConsole::displayFull(bool& bOpen, bool* bInteractingWithTextbox) const noexcept
{
	const auto common_flag = ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoFocusOnAppearing;
	ImGui::Begin("Developer Console", &bOpen, common_flag);
	display(bInteractingWithTextbox);
	ImGui::End();
}
#endif
