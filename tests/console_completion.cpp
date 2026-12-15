#include "ILogImGui.hpp"
#include "imgui_internal.h"
#include <algorithm>
#include <cstdlib>
#include <iostream>

namespace
{
void check(bool condition, const std::string& message)
{
    if (!condition)
    {
        std::cerr << "FAIL: " << message << '\n';
        std::exit(1);
    }
}

class ConsoleHarness
{
public:
    ConsoleHarness()
    {
        ImGui::CreateContext();
        auto& io = ImGui::GetIO();
        io.IniFilename = nullptr;
        io.LogFilename = nullptr;
        io.DisplaySize = ImVec2(1200, 900);
        io.DeltaTime = 1.0f / 60.0f;
        io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
        auto& platform = ImGui::GetPlatformIO();
        platform.Platform_ClipboardUserData = &clipboard;
        platform.Platform_GetClipboardTextFn = [](ImGuiContext* context) {
            return static_cast<std::string*>(context->PlatformIO.Platform_ClipboardUserData)->c_str();
        };
        platform.Platform_SetClipboardTextFn = [](ImGuiContext* context, const char* text) {
            *static_cast<std::string*>(context->PlatformIO.Platform_ClipboardUserData) = text;
        };
        unsigned char* pixels;
        int width, height;
        io.Fonts->GetTexDataAsRGBA32(&pixels, &width, &height);
        frame(true);
        frame(true);
        frame();
    }

    ~ConsoleHarness() { ImGui::DestroyContext(); }

    void frame(bool focus = false)
    {
        ImGui::NewFrame();
        ImGui::SetNextWindowPos(ImVec2(0, 0));
        ImGui::SetNextWindowSize(ImVec2(540, 260));
        ImGui::Begin("Console completion test", nullptr, ImGuiWindowFlags_NoSavedSettings);
        inputId = ImGui::GetID("##Input");
        const auto commandsId = ImGui::GetID("Commands##consoleCommands");
        if (readline)
            console.display({.readline = true, .focusPrompt = focus}, &submitted);
        else
        {
            if (focus) ImGui::SetKeyboardFocusHere();
            console.display(&submitted);
        }
        if (ImGui::GetItemID() == commandsId)
            commandsRect = {ImGui::GetItemRectMin(), ImGui::GetItemRectMax()};
        ImGui::End();
        ImGui::Render();
    }

    void key(ImGuiKey key)
    {
        ImGui::GetIO().AddKeyEvent(key, true);
        frame();
        ImGui::GetIO().AddKeyEvent(key, false);
        frame();
    }

    void chord(ImGuiKeyChord modifiers, ImGuiKey key, const char* characters = nullptr)
    {
        auto& io = ImGui::GetIO();
        for (auto modifier : {ImGuiMod_Ctrl, ImGuiMod_Alt, ImGuiMod_Shift})
            if (modifiers & modifier) io.AddKeyEvent(modifier, true);
        frame();
        io.AddKeyEvent(key, true);
        if (characters) io.AddInputCharactersUTF8(characters);
        frame();
        io.AddKeyEvent(key, false);
        frame();
        for (auto modifier : {ImGuiMod_Ctrl, ImGuiMod_Alt, ImGuiMod_Shift})
            if (modifiers & modifier) io.AddKeyEvent(modifier, false);
        frame();
    }

    void control(ImGuiKey key) { chord(ImGuiMod_Ctrl, key); }
    void alt(ImGuiKey key, const char* characters = nullptr) { chord(ImGuiMod_Alt, key, characters); }

    void type(const char* text)
    {
        ImGui::GetIO().AddInputCharactersUTF8(text);
        frame();
    }

    void replace(const char* text)
    {
        control(ImGuiKey_A);
        key(ImGuiKey_Backspace);
        type(text);
    }

    std::string text() const
    {
        auto* state = ImGui::GetInputTextState(inputId);
        check(state != nullptr, "input state exists");
        return state->TextA.Data ? state->TextA.Data : "";
    }

    int cursor() const { return ImGui::GetInputTextState(inputId)->GetCursorPos(); }

    void enableReadline()
    {
        readline = true;
        focusWindowOnly();
        frame(true);
        frame();
    }

    ImGuiWindow* suggestions() const
    {
        for (auto* window : ImGui::GetCurrentContext()->Windows)
            if (window->Active && std::string(window->Name).find("##CommandSuggestions") != std::string::npos)
                return window;
        return nullptr;
    }

    void focusWindowOnly()
    {
        ImGui::ClearActiveID();
        ImGui::FocusWindow(ImGui::FindWindowByName("Console completion test"));
        frame();
    }

    bool inputActive() const
    {
        return ImGui::GetCurrentContext()->ActiveId == inputId;
    }

    void focusButton(const char* name)
    {
        auto* window = ImGui::FindWindowByName("Console completion test");
        ImGui::ClearActiveID();
        ImGui::FocusWindow(window);
        ImGui::SetNavID(window->GetID(name), ImGuiNavLayer_Main,
                       window->NavRootFocusScopeId, ImRect());
        frame();
    }

    float logScroll() const
    {
        return ImGui::FindWindowByName("Console completion test")->Scroll.y;
    }

    void clickFirstSuggestion()
    {
        auto* window = suggestions();
        check(window != nullptr, "suggestion list visible before click");
        click({window->DC.CursorStartPos.x + 20, window->DC.CursorStartPos.y + 5});
    }

    void clickCommands()
    {
        focusWindowOnly();
        frame();
        check(commandsRect.GetWidth() > 0, "Commands is visible before click");
        click(commandsRect.GetCenter());
    }

    bool submitted{false};

private:
    void click(ImVec2 point)
    {
        ImGui::GetIO().AddMousePosEvent(point.x, point.y);
        frame();
        ImGui::GetIO().AddMouseButtonEvent(0, true);
        frame();
        ImGui::GetIO().AddMouseButtonEvent(0, false);
        frame();
        frame();
        frame();
    }

    ILog::ImGuiConsole console;
    bool readline{false};
    std::string clipboard;
    ImGuiID inputId{0};
    ImRect commandsRect{};
};
}

int main()
{
    using ILog::ImGuiConsole;
    int executions = 0;
    int providerCalls = 0;
    std::string executed;
    std::string helpPath;
    const auto execute = [&](const std::string& line) { ++executions; executed = line; };
    // Existing three-field aggregate registration must remain source compatible.
    ImGuiConsole::addCommand({"playback", "playback play|pause", execute});
    ImGuiConsole::addCommand({"protocol", "protocol status", execute});
    ImGuiConsole::addCommand({
        "view", "view <name> [show|hide|toggle]", execute,
        [&](const std::string& prefix) {
            ++providerCalls;
            check(prefix.rfind("view ", 0) == 0, "provider receives full prefix");
            return std::vector<std::string>{"view controls", "view console", "view controls",
                                             "view fonts", "viewing", "playback play"};
        },
        [&](const std::string& path) {
            helpPath = path;
            return "view console [show|hide|toggle]";
        }});
    const std::string longCandidate = "long " + std::string(400, 'x');
    ImGuiConsole::addCommand({"long", "long <value>", execute,
        [&](const std::string&) { return std::vector<std::string>{longCandidate}; }});

    auto candidates = ImGuiConsole::getCommandSuggestions("");
    check(candidates.size() == 6, "empty prefix discovers built-ins and app commands");
    check(providerCalls == 0, "argument providers are not called for root discovery");
    check(std::is_sorted(candidates.begin(), candidates.end(), [](const auto& a, const auto& b) {
        return a.command < b.command;
    }), "suggestions sorted");
    candidates = ImGuiConsole::getCommandSuggestions("  p");
    check(candidates.size() == 2 && candidates[0].command == "playback" && candidates[1].command == "protocol",
          "leading whitespace and ambiguous root prefix");
    candidates = ImGuiConsole::getCommandSuggestions("view con");
    check(candidates.size() == 2 && candidates[0].command == "view console" && candidates[1].command == "view controls",
          "provider results filtered, sorted, and deduplicated");
    check(candidates[0].hint == "view <name> [show|hide|toggle]", "usage hint retained");
    check(ImGuiConsole::getCommandSuggestions("view ").size() == 3, "foreign and partial command names rejected");
    check(ImGuiConsole::getCommandSuggestions("missing").empty(), "unknown prefix has no matches");
    check(ImGuiConsole::getCommandSuggestions("PLAY").empty(), "matching is case sensitive like dispatch");

    ImGuiConsole::executeCommand("   playback pause");
    check(executions == 1 && executed == "playback pause", "dispatch trims leading whitespace and preserves arguments");
    ImGuiConsole::executeCommand("playback-extra");
    check(executions == 1, "partial command names never execute");
    check(ILog::LoggerInternal::get().messageLog.back().second == ILOG_LOG_TYPE_WARNING, "unknown command is reported");
    ImGuiConsole::executeCommand(" \t ");
    check(executions == 1, "blank command is ignored");
    ImGuiConsole::executeCommand("help view console");
    check(helpPath == "view console" && executions == 1, "help receives the subcommand path without executing it");
    check(ILog::LoggerInternal::get().messageLog.back().first == "view console [show|hide|toggle]", "help prints usage");
    ImGuiConsole::executeCommand("help playback");
    check(ILog::LoggerInternal::get().messageLog.back().first == "playback play|pause", "help falls back to the command hint");
    ILog::LoggerInternal::get().messageLog.clear();

    ConsoleHarness ui;
    ui.focusWindowOnly();
    ui.control(ImGuiKey_Space);
    check(ui.inputActive(), "Ctrl+Space focuses input when only the console window is focused");
    check(ui.text().empty(), "Ctrl+Space leaves input unchanged");
    check(ui.suggestions() != nullptr, "Ctrl+Space opens command discovery on empty input");
    const float allCommandsHeight = ui.suggestions()->Size.y;
    const float listPositionWithoutLog = ui.suggestions()->Pos.y;
    ui.control(ImGuiKey_Space);
    check(ui.suggestions() == nullptr, "Ctrl+Space closes command discovery on empty input");

    ui.type("playback pause");
    ui.focusButton("Send##consoleCommand");
    ui.control(ImGuiKey_Space);
    check(executions == 1, "Ctrl+Space never activates a navigation-focused Send button");
    check(ui.inputActive() && ui.text() == "playback pause", "Ctrl+Space restores input focus without changing its draft");
    check(ui.suggestions() != nullptr && ui.suggestions()->Size.y == allCommandsHeight,
          "Ctrl+Space lists all commands even with a fully typed command and arguments");
    ui.control(ImGuiKey_Space);
    check(ui.text() == "playback pause" && ui.suggestions() != nullptr && ui.suggestions()->Size.y < allCommandsHeight,
          "toggling browse off restores the draft and its contextual hint");
    ui.clickCommands();
    check(ui.inputActive() && ui.text() == "playback pause" && executions == 1,
          "Commands restores input focus and preserves the draft without submitting it");
    check(ui.suggestions() != nullptr && ui.suggestions()->Size.y == allCommandsHeight,
          "Commands opens the same browser as Ctrl+Space");
    ui.replace("");

    ui.control(ImGuiKey_Space);
    ui.type("pla");
    check(ui.suggestions() != nullptr && ui.suggestions()->Size.y < allCommandsHeight,
          "typing returns to filtered suggestions automatically");
    ui.key(ImGuiKey_Tab);
    check(ui.text() == "playback ", "Tab completes unique command and appends a space");
    check(executions == 1, "completion never executes");
    ui.type("pause");
    ui.key(ImGuiKey_Enter);
    check(executions == 2 && executed == "playback pause" && ui.submitted, "Enter executes completed input");
    ui.frame();
    check(ui.text().empty(), "submission clears the input");

    ui.type("draft");
    ui.key(ImGuiKey_UpArrow);
    check(ui.text() == "playback pause", "Up recalls history");
    ui.key(ImGuiKey_DownArrow);
    check(ui.text() == "draft", "Down restores unsent draft");

    ui.replace("p");
    ui.key(ImGuiKey_Tab);
    check(ui.text() == "p", "ambiguous completion does not choose arbitrarily");
    ui.key(ImGuiKey_Tab);
    check(ui.text() == "playback ", "second Tab selects first candidate");
    ui.key(ImGuiKey_Tab);
    check(ui.text() == "protocol ", "repeated Tab cycles original matches");
    ui.key(ImGuiKey_Tab);
    check(ui.text() == "playback ", "completion cycling wraps");

    ui.replace("view c");
    ui.key(ImGuiKey_Tab);
    check(ui.text() == "view con", "Tab extends shared subcommand prefix");
    ui.key(ImGuiKey_Tab);
    check(ui.text() == "view console ", "Tab cycles subcommands");
    ui.key(ImGuiKey_Tab);
    check(ui.text() == "view controls ", "Tab retains sibling subcommands after insertion");

    ui.replace("vieXYZ controls show");
    ui.key(ImGuiKey_Home);
    ui.key(ImGuiKey_RightArrow);
    ui.key(ImGuiKey_RightArrow);
    ui.key(ImGuiKey_RightArrow);
    ui.key(ImGuiKey_Tab);
    check(ui.text() == "view controls show", "completion at cursor replaces token suffix and preserves later arguments");

    ui.replace("long ");
    ui.key(ImGuiKey_Tab);
    check(ui.text() == longCandidate + " ", "completion grows std::string beyond original capacity");

    ui.replace("view f");
    ui.clickFirstSuggestion();
    check(ui.text() == "view fonts ", "mouse selection fills input and restores focus (actual: " + ui.text() + ")");
    check(ImGui::GetCurrentContext()->ActiveId != 0, "input remains focused after mouse completion");
    check(executions == 2, "mouse selection does not execute");

    for (int index = 0; index < 300; ++index)
        ImGuiConsole::addToMessageLog("A log entry before command discovery", ILOG_LOG_TYPE_MESSAGE);
    ui.replace("view ");
    ui.frame();
    check(ui.suggestions() != nullptr && ui.suggestions()->InnerClipRect.GetHeight() > ImGui::GetTextLineHeight(),
          "typing shows suggestions in a small console with a populated log");
    check(ui.logScroll() > 0 && ui.suggestions()->Pos.y + ui.logScroll() > listPositionWithoutLog + 300 * ImGui::GetTextLineHeight(),
          "the suggestion list follows the log in the console's scrollable content");
    ui.control(ImGuiKey_Space);
    ui.frame();
    check(ui.suggestions() != nullptr && ui.suggestions()->Size.y == allCommandsHeight &&
          ui.suggestions()->InnerClipRect.GetHeight() > ImGui::GetTextLineHeight(),
          "Ctrl+Space shows all commands after the populated log");
    ui.clickFirstSuggestion();
    check(ui.inputActive() && ui.text() == "clear " && executions == 2,
          "selecting a browsed command replaces the draft without executing");

    // Multi-byte shared prefixes must not leave invalid UTF-8 in the input.
    ImGuiConsole::addCommand({"accent", "accent <word>", execute, [](const std::string&) {
        return std::vector<std::string>{"accent \xc3\xa9" "clair", "accent \xc3\xaa" "cole"};
    }});
    ui.replace("accent ");
    ui.key(ImGuiKey_Tab);
    check(ui.text() == "accent ", "shared prefix cannot split a UTF-8 code point");
    ui.key(ImGuiKey_Tab);
    check(ui.text() == "accent \xc3\xa9" "clair ", "cycling inserts the complete UTF-8 candidate");

    ImGuiConsole::addCommand({"view console", "specific command", [&](const std::string&) { executions += 10; }});
    ImGuiConsole::executeCommand("view console show");
    check(executions == 12, "longest registered command wins on a token boundary");

    ui.replace("");
    ui.enableReadline();
    check(ui.inputActive(), "explicit focus request activates the Readline prompt");
    ui.control(ImGuiKey_Space);
    check(ui.suggestions() != nullptr, "Ctrl+Space opens command discovery in Readline mode");
    ui.type("pla");
    ui.key(ImGuiKey_Tab);
    check(ui.text() == "playback ", "Tab completes in Readline mode");
    ui.type("play");
    ui.key(ImGuiKey_Enter);
    check(executions == 13 && executed == "playback play" && ui.inputActive() && ui.text().empty(),
          "Readline submission runs the command and refocuses the cleared prompt");

    ui.type("one two three");
    ui.alt(ImGuiKey_B, "b");
    check(ui.cursor() == 8 && ui.text() == "one two three", "Alt+B moves a word without inserting its letter");
    ui.alt(ImGuiKey_LeftArrow);
    check(ui.cursor() == 4, "Alt+Left moves backward by one word");
    ui.alt(ImGuiKey_F, "f");
    check(ui.cursor() == 7 && ui.text() == "one two three", "Alt+F moves to the end of the word");
    ui.alt(ImGuiKey_RightArrow);
    check(ui.cursor() == 13, "Alt+Right moves forward by one word");
    ui.alt(ImGuiKey_Backspace);
    check(ui.text() == "one two ", "Alt+Backspace cuts the previous word");
    ui.control(ImGuiKey_Y);
    check(ui.text() == "one two three", "Ctrl+Y yanks the previous cut");
    ui.control(ImGuiKey_A);
    ui.alt(ImGuiKey_D, "d");
    check(ui.text() == " two three", "Alt+D at the start of the line cuts the next word");
    ui.control(ImGuiKey_Z);
    check(ui.text() == "one two three", "native Ctrl+Z undoes the Readline cut");
    ui.chord(ImGuiMod_Ctrl | ImGuiMod_Shift, ImGuiKey_Z);
    check(ui.text() == " two three", "native Ctrl+Shift+Z redoes the Readline cut");
    ui.control(ImGuiKey_E);
    ui.control(ImGuiKey_U);
    ui.chord(ImGuiMod_Ctrl | ImGuiMod_Alt, ImGuiKey_B, "\xc3\xa9");
    ui.type("\xe6\xbc\xa2");
    check(ui.text() == "\xc3\xa9\xe6\xbc\xa2", "AltGr and ordinary UTF-8 input work in Readline mode");
    ui.control(ImGuiKey_B);
    check(ui.cursor() == 2, "Ctrl+B moves across a complete UTF-8 character");
    ui.control(ImGuiKey_H);
    check(ui.text() == "\xe6\xbc\xa2", "Ctrl+H deletes a complete UTF-8 character on the left");
    ui.control(ImGuiKey_D);
    check(ui.text().empty(), "Ctrl+D deletes a complete UTF-8 character on the right");

    ui.type("clip");
    ui.chord(ImGuiMod_Shift, ImGuiKey_Home);
    ui.control(ImGuiKey_C);
    ui.control(ImGuiKey_X);
    check(ui.text().empty(), "native cut works on a selected range in Readline mode");
    ui.control(ImGuiKey_V);
    check(ui.text() == "clip", "native paste works in Readline mode");
    ui.control(ImGuiKey_P);
    check(ui.text() == "playback play", "Ctrl+P recalls the latest command");
    ui.control(ImGuiKey_N);
    check(ui.text() == "clip", "Ctrl+N restores the draft");

    ui.control(ImGuiKey_B);
    ui.control(ImGuiKey_R);
    ui.type("no match here");
    ui.key(ImGuiKey_Enter);
    check(executions == 13 && ui.inputActive(), "Enter on an unmatched search leaves the search focused");
    ui.control(ImGuiKey_G);
    check(ui.text() == "clip" && ui.cursor() == 3, "Ctrl+G restores the draft and cursor after a failed search");
    ui.control(ImGuiKey_R);
    ui.type("playback");
    ui.control(ImGuiKey_R);
    ui.key(ImGuiKey_RightArrow);
    check(ui.text() == "playback pause" && executions == 13, "Ctrl+R steps to an older match and Right loads it for editing");
    ui.control(ImGuiKey_R);
    ui.type("playback");
    ui.key(ImGuiKey_Enter);
    check(executions == 14 && executed == "playback play" && ui.inputActive(), "Enter runs the latest matching history command");

    ui.type("unsent draft");
    ui.control(ImGuiKey_R);
    ui.type("playback");
    ui.key(ImGuiKey_Escape);
    check(ui.inputActive() && ui.text() == "unsent draft", "Escape cancels search and keeps the prompt focused");
    ui.control(ImGuiKey_R);
    ui.type("playback");
    ui.focusWindowOnly();
    ui.alt(ImGuiKey_D);
    check(!ui.inputActive(), "an Alt edit does not activate an unfocused prompt");
    ui.frame(true);
    ui.frame();
    check(ui.inputActive() && ui.text() == "unsent draft", "focus loss cancels search and keeps the unsent draft");
    std::cout << "Console completion and Readline keyboard/mouse checks passed.\n";
}
