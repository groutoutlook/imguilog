#pragma once
#include "ILog.hpp"
#ifdef ILOG_IMGUI
#if __has_include(<imgui.h>)
#include "imgui.h"

#define ILOG_IMGUI_CONSOLE_OPTIONS 1

namespace ILog
{
    struct CommandSuggestion
    {
        std::string command;
        std::string hint;
    };

    struct ConsoleOptions
    {
        bool readline{false};
        // Request focus for this display call. Invoke from the focused console window.
        bool focusPrompt{false};
    };

    struct ConsoleShortcut
    {
        const char* keys;
        const char* description;
    };

    // UntitledImGuiFramework Event Safety - Any time
    class MLS_PUBLIC_API ImGuiConsole
    {
    public:
        // UntitledImGuiFramework Event Safety - Any time
        void displayFull(bool& bOpen, bool* bInteractingWithTextbox = nullptr) const noexcept;
        // UntitledImGuiFramework Event Safety - Any time
        void display(bool* bInteractingWithTextbox = nullptr) const noexcept;
        void display(ConsoleOptions options, bool* bInteractingWithTextbox) const noexcept;

        // UntitledImGuiFramework Event Safety - Any time
        static void addToMessageLog(const std::string& msg, LogType type) noexcept;

        // UntitledImGuiFramework Event Safety - Any time
        static void addCommand(const CommandType& cmd) noexcept;

        static void executeCommand(const std::string& cmd) noexcept;

        // Input is the command line up to the cursor, not necessarily the whole buffer.
        // Does not execute commands or require an ImGui context.
        static std::vector<CommandSuggestion> getCommandSuggestions(const std::string& input);
        static std::vector<ConsoleShortcut> readlineShortcuts();

        // UntitledImGuiFramework Event Safety - Any time
        void setLogColour(ImVec4 colour, LogType type) noexcept;
    private:
        friend class LoggerInternal;

        static void showHelpMessage(const std::string&) noexcept;

        ImVec4 success = { 0.2f, 1.0f, 0.2f, 1.0f };
        ImVec4 warning = { 1.0f, 1.0f, 0.2f, 1.0f };
        ImVec4 error = { 1.0f, 0.0f, 0.0f, 1.0f };
        ImVec4 note = { 0.2f, 0.5f, 1.0f, 1.0f };
        ImVec4 message = { 1.0f, 1.0f, 1.0f, 1.0f };
    };
}
#else
#error Dear ImGui is not in the include path! Consider adding it so that "#include <imgui.h>" is a valid line
#endif
#endif
