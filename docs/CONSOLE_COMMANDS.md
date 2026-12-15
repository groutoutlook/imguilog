# imguilog console commands

This document describes this repository's `ILog::ImGuiConsole`. Application
commands belong to the application registering them; imguilog owns discovery,
completion, history, and dispatch.

## Keyboard and mouse

| Action | Behavior |
| --- | --- |
| Type a command prefix | Show matching commands and their usage hints below the command field. |
| Tab | Complete a unique match, or extend the common prefix of several matches. |
| Tab again | Cycle the original matches in alphabetical order. |
| Commands / Ctrl+Space | Browse commands and usage hints in the focused console while keeping the current draft. |
| Click a suggestion | Complete the current prefix and restore keyboard focus. In the full list, select a command to replace the draft. |
| Up / Down | Browse the last 100 submitted commands; Down restores the unsent draft. |
| Enter / Send | Execute the input. Completion itself never executes anything. |
| `help` | Print all registered commands and their hints in the log. |
| `help <command>` | Print usage for the command or subcommand path. |
| `clear` | Clear the message log. |

Matching is case sensitive and uses prefixes. Completion uses the text before
the cursor, replaces through the end of that token, and preserves later
arguments. Completing a whole candidate at the end adds a space for the next
argument. Escape retains Dear ImGui's normal input cancellation behavior.
The command field follows the log, and the suggestion list shows up to six
rows below it. Editing the draft or pressing Tab returns to prefix completion.
Ctrl+Space is registered as an ImGui input shortcut so it also works when the
console window or Send button has keyboard focus. It cannot activate Send.

## Readline editing

Applications can opt in when drawing the console inside their own ImGui window.

```cpp
console.display({.readline = true, .focusPrompt = focusRequested}, nullptr);
```

Pass `focusPrompt` on the frame you open or refocus the console. Enter returns
focus to the prompt after submitting. Applications can read
`ImGuiConsole::readlineShortcuts()` to show the same bindings in their help UI.

| Keys | Action |
| --- | --- |
| Alt+B / Alt+Left | Move backward one word. |
| Alt+F / Alt+Right | Move forward one word. |
| Alt+D | Cut the next word. |
| Alt+Backspace / Ctrl+W | Cut the previous word. |
| Ctrl+A / Ctrl+E | Move to the start or end of the line. |
| Ctrl+B / Ctrl+F | Move left or right one UTF-8 code point. |
| Ctrl+H / Ctrl+D | Delete left or right one UTF-8 code point. |
| Ctrl+U / Ctrl+K | Cut to the start or end of the line. |
| Ctrl+Y | Insert the most recent Readline cut. |
| Ctrl+P / Ctrl+N | Recall the previous or next command. |
| Ctrl+R | Search history backward. Press again for an older match. |

During search, type part of a command, then press Right to edit the match or
Enter to run it. Ctrl+G or Escape restores the draft. The editor keeps ImGui's
selection, clipboard, Ctrl+Z undo, and Ctrl+Shift+Z redo.

## Existing registrations

Three-field registrations continue to work:

```cpp
ILog::ImGuiConsole::addCommand({
    "reload",
    "reload - schedule a reload of current files",
    [this](const std::string& line) { execute_ui_command(line); }
});
```

`rel` + Tab becomes `reload `. Both `cmd` and `cmdHint` drive discovery; no
separate command-name list is needed. Hints are displayed as usage text, not
parsed as a grammar. Without extra metadata, an application command still has
name completion and usage hints, but no argument completion.

Dispatch requires the registered name to end at whitespace or the end of input:
`reload-other` cannot execute `reload`. Leading whitespace is ignored, blank
input is ignored, and unknown commands print a warning. When registrations
overlap, the longest matching name wins. Callbacks receive the full input with
leading whitespace removed.

## Application-provided subcommands and values

`CommandType::complete` is an optional fourth field. It receives the full command
prefix up to the cursor, without leading whitespace, and returns **full command
lines**, rather than just the next word. imguilog filters those lines by the
current prefix, checks that they belong to the registered command, removes
duplicates, and sorts them. The callback runs only after the command name and a
whitespace separator have been entered.

For example, a `sled` integration can register `view` using the same view names
as its dispatcher:

```cpp
ILog::ImGuiConsole::addCommand({
    "view",
    "view list | view <name> [show|hide|toggle]",
    [this](const std::string& line) { execute_ui_command(line); },
    [](const std::string&) {
        std::vector<std::string> candidates{"view list"};
        for (const char* name : {"controls", "console", "framebuffer", "runtime",
                                 "timeline", "projection", "obstruction", "fonts",
                                 "network", "shortcuts"})
        {
            candidates.emplace_back(std::string{"view "} + name);
            for (const char* action : {"show", "hide", "toggle"})
                candidates.emplace_back(std::string{"view "} + name + " " + action);
        }
        return candidates;
    }
});
```

This is an integration example, not a built-in `view` command. In the application,
prefer generating candidates from the same view enumeration/name function used
by execution so newly added views cannot disappear from completion. Other useful
providers include `playback` actions, `ui stats on|off|toggle`, and current scene
IDs. Numeric frame values, arbitrary JSON, and paths still need application
knowledge; imguilog does not invent values from a help string.

Callbacks run synchronously on the UI thread when input/cursor changes or the
user explicitly requests completion. Keep them fast and free of side effects;
do not execute commands, mutate the command registry, block on I/O, or return
placeholders such as `<frame>`. Capture application state with an appropriate
lifetime, just as for execution callbacks. The full command list uses registered
command names and usage hints. Rebuild consumers after changing this
header: the extra field is source compatible with old initializers, but changes
the C++ struct layout.

For custom front ends, query the same candidates without an ImGui context:

```cpp
auto suggestions = ILog::ImGuiConsole::getCommandSuggestions("view con");
for (const auto& suggestion : suggestions)
    consume(suggestion.command, suggestion.hint);
```

Registration, suggestion queries, execution, and display share the existing
process-wide logger/console state. Synchronize access externally if using
multiple threads. The existing console input and history are shared between
console instances.

## Relationship to the sibling `cli` library

The local `repo/cli` checkout has a broader command engine behind the same
interaction pattern. These are the corresponding parts in the checked source:

| Concern | imguilog | `cli` |
| --- | --- | --- |
| Registration | `CommandType` in `ILog.hpp` | `Menu::Insert` in `include/cli/menu.h` |
| Execution | `ImGuiConsole::executeCommand` | `CliSession::Feed` in `include/cli/clisession.h` |
| Discovery | `getCommandSuggestions`, with optional argument providers | `CliSession::GetCompletions`, recursively querying menus and commands |
| Help | One usage string per command | Structured `detail::HelpEntry` records containing names, parameters, descriptions, and menu status |
| History | Shared console input/history | Per-session navigation, with a configurable history storage implementation |
| Presentation | ImGui input, suggestions, and colored log | Terminal sessions, plus a plain `std::ostream` for command output |

For a shared GUI/terminal command interface, a useful architecture is one
application-owned command tree, with an ImGui front end and a terminal front end.
`CliSession::Feed` can execute a submitted GUI command synchronously;
`CliSession::GetCompletions` can query candidates without running a terminal
session or an Asio scheduler. The ImGui widget should continue owning widget
focus, Ctrl+Space routing, cursor-aware insertion, and rendering. The current
imguilog build continues to use its existing `CommandType` registry.

An optional adapter needs to address these differences before replacing that
registry:

- **Completion representation:** `cli::Menu::GetCompletionRecursiveHelper`
  returns candidate tokens from the selected menu. For example, querying
  `view con` in a suitable menu tree can return `console`; imguilog expects
  `view console`. The adapter must recover the correct replacement span and
  full prefix, including nested menus and quoting.
- **Argument values:** the base `cli::Command` completes command names. Sled's
  loaded sequences, scene IDs, layers, and frame values still need application
  providers or a custom command implementation. Typed arguments alone do not
  supply those values.
- **Help:** `CliSession::Help` formats text to an output stream. GUI usage hints
  should come from structured metadata, including a deliberate way to access
  the session's current-menu and built-in entries.
- **Session behavior:** choose one owner for history and the built-in
  `help`/`exit` commands. A CLI `exit` ends the session; Sled's existing `exit`
  closes the application. Entering a menu also changes the current command
  scope, which should be visible in the GUI if enabled.
- **Output and lifetime:** bridge the session's output stream into log entries,
  keep the session and its stream alive together, and run handlers that touch
  Sled state on the UI thread. Optional remote input needs dispatch onto that
  thread.

This comparison comes from source inspection of the sibling checkout. A
backend adapter and its compatibility tests remain future integration work.

## Focused validation

The optional test target creates an ImGui context without a rendering backend.
It checks discovery and filtering, dispatch boundaries, Tab cycling, history
and draft restoration, cursor-aware replacement, and string growth. It verifies
that Ctrl+Space toggles the full list with or without a draft, including from
Send. A 540×260 window with 300 log entries verifies that the list follows
the log and that mouse selection works there.
The Readline checks cover word movement and cuts, yank, UTF-8 and AltGr input,
native undo and clipboard shortcuts, focus after submission, and history search
with both accepted and cancelled results.

With ImGui and GLFW available to CMake, configure a separate build.

```powershell
cmake -S . -B out/build/console-tests -G Ninja `
    -DILOG_BUILD_EXAMPLES=OFF -DILOG_BUILD_TESTS=ON
cmake --build out/build/console-tests --target imguilog_console_tests
ctest --test-dir out/build/console-tests --output-on-failure
```

The console checks passed with MSVC 19.52, Ninja, and Dear ImGui 1.92.8 from
vcpkg, using the existing `out/build/console-tests` configuration. The test
executable is `bin/imguilog_console_tests.exe`.

On Windows, run this in a developer shell and supply your vcpkg toolchain or
package search path as needed. For a manual check, enter a draft and use
Ctrl+Space twice to switch between the full list and its contextual matches.
Then press Tab repeatedly on an ambiguous prefix and check that Up/Down still
restores your history and draft. An application should respect ImGui's
keyboard-capture state before dispatching its own global shortcuts.
