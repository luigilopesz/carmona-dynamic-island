// The assistant's hands: its rules of what is the owner's, what asks and what is free, and what it
// asks of Windows: the list of controls, what has the keyboard, keys, apps, folders and addresses.
#pragma once
#include <windows.h>
#include <functional>
#include <string>
#include <vector>

struct IUIAutomation2;

// What a control is. From Image on: in the list only if it can be invoked.
enum class Role { Other, Button, Split, Link, MenuItem, Tab, Check, Radio, Combo, Edit, Document, ListItem, TreeItem, DataItem, Slider,
                  Image, Text, Group, Custom };
struct Now {                        // a held element, asked again
    RECT box{};                     // empty: gone
    std::wstring name;
    bool off = false;
};
// What Windows says of a control: one of the list, the one at a point, the one that has the keyboard.
struct Thing {
    RECT box{};                     // desk pixels; empty: nothing is known
    std::wstring name, parent;      // parent: the name of the button it is part of
    bool password = false;
    Role role = Role::Other;
    std::wstring value;             // of an edit or a combo box, never a password's
    bool off = false, selected = false, on = false, open = false, focus = false;
    HWND window{};                  // of the one with the keyboard: the window it is in
    std::function<Now()> now;       // called on the assistant's thread only
};
struct About {                      // a window
    DWORD program = 0;
    std::wstring exe, title, kind;  // "claude.exe", its title, its class
};
struct Listed { std::wstring name, id, path; };   // an app of the Start menu's list; path: of the program it starts

namespace hands {
// ---- the rules. Names and words are compared as whole words, in any case, without accents
int risk(const std::wstring& name);             // by what it is called: 0 free, 1 asks, 2 the owner's alone
bool button(Role role);                         // one whose name says what a press of it does
bool saysStop(const std::wstring& words);
std::wstring asksToOpen(const std::wstring& words);   // "Open the Spotify" -> "spotify"; else empty
// the same words, else begins with them, else has them all: the shortest. very: the same words only
const Listed* find(const std::vector<Listed>& apps, const std::wstring& name, bool very);
bool installs(const std::wstring& app);         // by its name: an installer or an uninstaller
std::wstring folder(const std::wstring& name);  // "shell:Downloads"; no known folder: empty
std::wstring host(const std::wstring& address); // of a plain https address; anything else: empty
bool freeHost(const std::wstring& host, const std::wstring& said);   // opened without asking
bool searches(const std::wstring& name);        // a search field, and no address bar
bool passwords(const std::wstring& exe);        // a password manager's program
bool terminal(const std::wstring& kind, const std::wstring& focus);
bool runsOnEnter(const std::wstring& exe);      // Explorer, the Start menu, Windows' search: Enter runs commands there
std::vector<INPUT> keys(const std::wstring& name);      // "ctrl+a" for SendInput; not one of those listed: empty
std::vector<INPUT> letters(const std::wstring& text);   // a line break as Shift+Enter

// ---- Windows. The calls into other programs have UI Automation's time limits
About about(HWND window);
std::vector<Thing> controls(IUIAutomation2* automation, HWND front);    // of the window in front and what it has open
Thing at(IUIAutomation2* automation, POINT p);
Thing focused(IUIAutomation2* automation);
std::vector<Listed> apps();
HWND raise(const Listed& app);                  // its window to the front (no id: by the words in a title); none: null
void start(const std::wstring& what);           // a "shell:" place or an https address
bool held();                                    // Ctrl, Alt, Shift or Win
}
