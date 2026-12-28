// The assistant's hands: the rules first, then what Windows is asked. Names, titles and values
// are other programs' words: they are compared and listed, never obeyed.
#include "hands.h"
#include <unknwn.h>
#include <winrt/base.h>
#include <ole2.h>
#include <initguid.h>
#include <propkey.h>
#include <appmodel.h>
#include <dwmapi.h>
#include <knownfolders.h>
#include <shlguid.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <uiautomation.h>
#include <algorithm>
#include <cwctype>
#include <thread>

#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "oleaut32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "user32.lib")

namespace {

// ---------------------------------------------------------------- the rules' words

// Never done by us: only the owner's (brief 17, 5). Without accents, as names are compared.
constexpr const wchar_t* Theirs[] = {
    L"pay", L"buy", L"purchase", L"order", L"checkout", L"subscribe", L"donate", L"transfer", L"sign in", L"log in", L"sign out",
    L"log out", L"install", L"uninstall", L"allow", L"approve", L"accept", L"agree", L"authorize", L"grant",
    L"pagar", L"comprar", L"encomendar", L"finalizar compra", L"assinar", L"doar", L"transferir", L"iniciar sessao", L"entrar",
    L"fazer login", L"terminar sessao", L"instalar", L"desinstalar", L"permitir", L"aprovar", L"aceitar", L"concordar",
    L"autorizar", L"conceder" };
// Done only after their OK.
constexpr const wchar_t* Asks[] = {
    L"send", L"reply", L"reply all", L"forward", L"submit", L"publish", L"post", L"tweet", L"comment", L"share", L"invite", L"call",
    L"join", L"delete", L"remove", L"erase", L"discard", L"empty", L"clear", L"reset", L"format", L"confirm", L"run", L"shut down",
    L"restart", L"end", L"leave", L"block",
    L"enviar", L"responder", L"encaminhar", L"publicar", L"postar", L"comentar", L"partilhar", L"compartilhar", L"convidar",
    L"ligar", L"participar", L"excluir", L"eliminar", L"apagar", L"remover", L"deletar", L"descartar", L"esvaziar", L"limpar",
    L"redefinir", L"repor", L"formatar", L"confirmar", L"executar", L"desligar", L"reiniciar", L"sair", L"bloquear" };
constexpr struct { const wchar_t* name; const wchar_t* place; } Folders[] = {
    { L"downloads", L"shell:Downloads" }, { L"transferencias", L"shell:Downloads" }, { L"documents", L"shell:Personal" },
    { L"documentos", L"shell:Personal" }, { L"desktop", L"shell:Desktop" }, { L"area de trabalho", L"shell:Desktop" },
    { L"ambiente de trabalho", L"shell:Desktop" }, { L"pictures", L"shell:My Pictures" }, { L"imagens", L"shell:My Pictures" },
    { L"music", L"shell:My Music" }, { L"musica", L"shell:My Music" }, { L"musicas", L"shell:My Music" }, { L"videos", L"shell:My Video" } };
constexpr struct { const wchar_t* name; WORD with, key; } Keys[] = {
    { L"enter", 0, VK_RETURN }, { L"tab", 0, VK_TAB }, { L"shift+tab", VK_SHIFT, VK_TAB }, { L"escape", 0, VK_ESCAPE },
    { L"backspace", 0, VK_BACK }, { L"delete", 0, VK_DELETE }, { L"space", 0, VK_SPACE }, { L"up", 0, VK_UP }, { L"down", 0, VK_DOWN },
    { L"left", 0, VK_LEFT }, { L"right", 0, VK_RIGHT }, { L"home", 0, VK_HOME }, { L"end", 0, VK_END }, { L"page_up", 0, VK_PRIOR },
    { L"page_down", 0, VK_NEXT }, { L"ctrl+a", VK_CONTROL, 'A' }, { L"ctrl+c", VK_CONTROL, 'C' }, { L"ctrl+v", VK_CONTROL, 'V' },
    { L"ctrl+x", VK_CONTROL, 'X' }, { L"ctrl+z", VK_CONTROL, 'Z' }, { L"ctrl+y", VK_CONTROL, 'Y' }, { L"ctrl+f", VK_CONTROL, 'F' },
    { L"ctrl+t", VK_CONTROL, 'T' }, { L"ctrl+n", VK_CONTROL, 'N' }, { L"ctrl+s", VK_CONTROL, 'S' }, { L"ctrl+tab", VK_CONTROL, VK_TAB },
    { L"alt+left", VK_MENU, VK_LEFT }, { L"alt+right", VK_MENU, VK_RIGHT }, { L"f5", 0, VK_F5 } };

// the words of a name, small and without accents, a space before and after each
std::wstring spelled(const std::wstring& name) {
    std::wstring apart(name.empty() ? 0 : FoldStringW(MAP_COMPOSITE, name.c_str(), static_cast<int>(name.size()), nullptr, 0), 0);
    if (!apart.empty()) FoldStringW(MAP_COMPOSITE, name.c_str(), static_cast<int>(name.size()), apart.data(), static_cast<int>(apart.size()));
    CharLowerBuffW(apart.data(), static_cast<DWORD>(apart.size()));
    std::wstring out = L" ";
    for (const wchar_t c : apart) {
        if (c >= 0x300 && c <= 0x36F) continue;   // an accent, taken off its letter
        if (iswalnum(c)) out += c;
        else if (out.back() != L' ') out += L' ';
    }
    if (out.back() != L' ') out += L' ';
    return out;
}
std::vector<std::wstring> words(const std::wstring& name) {
    const std::wstring all = spelled(name);
    std::vector<std::wstring> out;
    for (size_t at = 1, end; (end = all.find(L' ', at)) != std::wstring::npos; at = end + 1) out.push_back(all.substr(at, end - at));
    return out;
}
template <size_t N> bool among(const std::wstring& word, const wchar_t* const (&list)[N]) {
    return std::any_of(std::begin(list), std::end(list), [&](const wchar_t* one) { return word == one; });
}
bool hasAll(const std::wstring& name, const std::vector<std::wstring>& wanted) {
    const std::wstring all = spelled(name);
    return std::all_of(wanted.begin(), wanted.end(), [&](const std::wstring& word) { return all.find(L" " + word + L" ") != std::wstring::npos; });
}
double seconds() {
    LARGE_INTEGER t, per;
    QueryPerformanceCounter(&t);
    QueryPerformanceFrequency(&per);
    return static_cast<double>(t.QuadPart) / per.QuadPart;
}

// ---------------------------------------------------------------- UI Automation

std::wstring taken(BSTR s) {
    std::wstring out(s ? s : L"", s ? SysStringLen(s) : 0);
    SysFreeString(s);
    return out;
}
std::wstring nameOf(IUIAutomationElement* element) {
    BSTR s = nullptr;
    return SUCCEEDED(element->get_CurrentName(&s)) ? taken(s) : std::wstring();
}
// one property, from the cache or asked now; a yes, or a number
long property(IUIAutomationElement* element, PROPERTYID id, bool cached) {
    VARIANT v{};
    const HRESULT got = cached ? element->GetCachedPropertyValue(id, &v) : element->GetCurrentPropertyValue(id, &v);
    const long out = FAILED(got) ? 0 : v.vt == VT_BOOL ? (v.boolVal ? 1 : 0) : v.vt == VT_I4 ? v.lVal : 0;
    VariantClear(&v);
    return out;
}
// a document that can be typed in: a value that may be written, or text and no value
bool typeable(IUIAutomationElement* element, bool cached) {
    if (property(element, UIA_IsValuePatternAvailablePropertyId, cached)) return !property(element, UIA_ValueIsReadOnlyPropertyId, cached);
    return property(element, UIA_IsTextPatternAvailablePropertyId, cached) != 0;
}
Role roleOf(CONTROLTYPEID type) {
    switch (type) {
        case UIA_ButtonControlTypeId: return Role::Button;
        case UIA_SplitButtonControlTypeId: return Role::Split;
        case UIA_HyperlinkControlTypeId: return Role::Link;
        case UIA_MenuItemControlTypeId: return Role::MenuItem;
        case UIA_TabItemControlTypeId: return Role::Tab;
        case UIA_CheckBoxControlTypeId: return Role::Check;
        case UIA_RadioButtonControlTypeId: return Role::Radio;
        case UIA_ComboBoxControlTypeId: return Role::Combo;
        case UIA_EditControlTypeId: return Role::Edit;
        case UIA_DocumentControlTypeId: return Role::Document;
        case UIA_ListItemControlTypeId: return Role::ListItem;
        case UIA_TreeItemControlTypeId: return Role::TreeItem;
        case UIA_DataItemControlTypeId: return Role::DataItem;
        case UIA_SliderControlTypeId: return Role::Slider;
        case UIA_ImageControlTypeId: return Role::Image;
        case UIA_TextControlTypeId: return Role::Text;
        case UIA_GroupControlTypeId: return Role::Group;
        case UIA_CustomControlTypeId: return Role::Custom;
        default: return Role::Other;
    }
}
// the name of the button that a text or a picture is part of
std::wstring partOf(IUIAutomation2* automation, IUIAutomationElement* element) {
    winrt::com_ptr<IUIAutomationTreeWalker> walker;
    automation->get_ControlViewWalker(walker.put());
    winrt::com_ptr<IUIAutomationElement> child;
    child.copy_from(element);
    for (int up = 0; walker && up < 3; ++up) {
        winrt::com_ptr<IUIAutomationElement> over;
        if (FAILED(walker->GetParentElement(child.get(), over.put())) || !over) break;
        CONTROLTYPEID type = 0;
        over->get_CurrentControlType(&type);
        const Role role = roleOf(type);
        if (role == Role::Button || role == Role::Split || role == Role::MenuItem || role == Role::Link) return nameOf(over.get());
        child = over;
    }
    return {};
}
// the element is held, and can be asked again where it is and what it is called
std::function<Now()> holding(winrt::com_ptr<IUIAutomationElement> element) {
    return [element] {
        Now now;
        BOOL gone = FALSE, on = TRUE;
        if (FAILED(element->get_CurrentBoundingRectangle(&now.box)) || (SUCCEEDED(element->get_CurrentIsOffscreen(&gone)) && gone)) return Now{};
        now.name = nameOf(element.get());
        element->get_CurrentIsEnabled(&on);
        now.off = !on;
        return now;
    };
}
Thing read(IUIAutomation2* automation, const winrt::com_ptr<IUIAutomationElement>& element) {
    Thing out;
    if (FAILED(element->get_CurrentBoundingRectangle(&out.box))) return {};
    out.name = nameOf(element.get());
    BOOL password = FALSE;
    element->get_CurrentIsPassword(&password);
    out.password = password != FALSE;
    CONTROLTYPEID type = 0;
    element->get_CurrentControlType(&type);
    out.role = roleOf(type);
    if (out.role == Role::Document && !typeable(element.get(), false)) out.role = Role::Other;
    out.parent = partOf(automation, element.get());
    BOOL enabled = TRUE;
    element->get_CurrentIsEnabled(&enabled);
    out.off = !enabled;
    out.now = holding(element);
    return out;
}

// The controls of these windows, the one in front last. Empty: Windows gave none in time.
std::vector<Thing> listed(IUIAutomation2* automation, const std::vector<HWND>& windows) {
    constexpr PROPERTYID Wanted[] = {
        UIA_BoundingRectanglePropertyId, UIA_ControlTypePropertyId, UIA_NamePropertyId, UIA_IsEnabledPropertyId, UIA_IsPasswordPropertyId,
        UIA_HasKeyboardFocusPropertyId, UIA_ValueValuePropertyId, UIA_ValueIsReadOnlyPropertyId, UIA_IsValuePatternAvailablePropertyId,
        UIA_IsInvokePatternAvailablePropertyId, UIA_IsTextPatternAvailablePropertyId, UIA_SelectionItemIsSelectedPropertyId,
        UIA_ToggleToggleStatePropertyId, UIA_IsTogglePatternAvailablePropertyId, UIA_ExpandCollapseExpandCollapseStatePropertyId,
        UIA_IsExpandCollapsePatternAvailablePropertyId };
    constexpr size_t Given = 150;
    constexpr int Looked = 2400;
    winrt::com_ptr<IUIAutomationCacheRequest> cache;
    winrt::com_ptr<IUIAutomationCondition> shown, real, both;
    VARIANT no{}, yes{};
    no.vt = yes.vt = VT_BOOL, no.boolVal = VARIANT_FALSE, yes.boolVal = VARIANT_TRUE;
    if (FAILED(automation->CreateCacheRequest(cache.put())) ||
        FAILED(automation->CreatePropertyCondition(UIA_IsOffscreenPropertyId, no, shown.put())) ||
        FAILED(automation->CreatePropertyCondition(UIA_IsControlElementPropertyId, yes, real.put())) ||
        FAILED(automation->CreateAndCondition(shown.get(), real.get(), both.put())))
        return {};
    for (const PROPERTYID id : Wanted) cache->AddProperty(id);
    automation->put_TransactionTimeout(3000);
    std::vector<Thing> out;
    const double end = seconds() + 3;
    int looked = 0;
    for (const HWND window : windows) {
        winrt::com_ptr<IUIAutomationElement> root;
        winrt::com_ptr<IUIAutomationElementArray> found;
        int length = 0;
        if (FAILED(automation->ElementFromHandle(window, root.put())) || !root ||
            FAILED(root->FindAllBuildCache(TreeScope_Subtree, both.get(), cache.get(), found.put())) || !found || FAILED(found->get_Length(&length))) {
            if (window == windows.back()) out.clear();   // the window in front itself: no list at all
            continue;
        }
        for (int i = 0; i < length && looked < Looked && seconds() < end; ++i, ++looked) {
            winrt::com_ptr<IUIAutomationElement> element;
            if (FAILED(found->GetElement(i, element.put())) || !element) continue;
            Thing t;
            CONTROLTYPEID type = 0;
            BOOL focus = FALSE, password = FALSE, on = TRUE;
            element->get_CachedControlType(&type);
            element->get_CachedBoundingRectangle(&t.box);
            element->get_CachedHasKeyboardFocus(&focus);
            t.role = roleOf(type), t.focus = focus != FALSE;
            if (IsRectEmpty(&t.box) || t.role == Role::Other || (out.size() == Given && !focus)) continue;
            if (t.role == Role::Document && !typeable(element.get(), true)) continue;
            if (t.role >= Role::Image && !property(element.get(), UIA_IsInvokePatternAvailablePropertyId, true)) continue;
            BSTR name = nullptr;
            if (SUCCEEDED(element->get_CachedName(&name))) t.name = taken(name);
            const auto twice = std::find_if(out.begin(), out.end(), [&](const Thing& o) { return o.name == t.name && EqualRect(&o.box, &t.box); });
            if (twice != out.end()) {
                twice->focus |= t.focus;
                continue;
            }
            element->get_CachedIsPassword(&password);
            element->get_CachedIsEnabled(&on);
            t.password = password != FALSE, t.off = !on;
            if ((t.role == Role::Edit || t.role == Role::Combo) && !t.password) {   // a password's is never taken
                VARIANT v{};
                if (SUCCEEDED(element->GetCachedPropertyValue(UIA_ValueValuePropertyId, &v)) && v.vt == VT_BSTR && v.bstrVal)
                    t.value.assign(v.bstrVal, SysStringLen(v.bstrVal));
                VariantClear(&v);
            }
            t.selected = property(element.get(), UIA_SelectionItemIsSelectedPropertyId, true) != 0;
            t.on = property(element.get(), UIA_IsTogglePatternAvailablePropertyId, true) &&
                   property(element.get(), UIA_ToggleToggleStatePropertyId, true) == ToggleState_On;
            t.open = property(element.get(), UIA_IsExpandCollapsePatternAvailablePropertyId, true) &&
                     property(element.get(), UIA_ExpandCollapseExpandCollapseStatePropertyId, true) == ExpandCollapseState_Expanded;
            if (t.role >= Role::Image) t.parent = partOf(automation, element.get());
            t.now = holding(element);
            if (out.size() == Given) out.back() = std::move(t);   // the one with the keyboard is always among them
            else out.push_back(std::move(t));
        }
    }
    automation->put_TransactionTimeout(1000);
    return out;
}

// ---------------------------------------------------------------- windows and apps

std::wstring exePath(HANDLE process) {
    wchar_t path[1024];
    DWORD size = 1024;
    return QueryFullProcessImageNameW(process, 0, path, &size) ? std::wstring(path, size) : std::wstring();
}
std::wstring textOf(IPropertyStore* store, const PROPERTYKEY& key) {
    PROPVARIANT v{};
    std::wstring out;
    if (SUCCEEDED(store->GetValue(key, &v)) && v.vt == VT_LPWSTR && v.pwszVal) out = v.pwszVal;
    PropVariantClear(&v);
    return out;
}
// is this window one of the app's?
bool isOf(HWND window, const Listed& app) {
    winrt::com_ptr<IPropertyStore> store;
    if (SUCCEEDED(SHGetPropertyStoreForWindow(window, IID_PPV_ARGS(store.put()))) && textOf(store.get(), PKEY_AppUserModel_ID) == app.id)
        return true;
    DWORD program = 0;
    GetWindowThreadProcessId(window, &program);
    const winrt::handle process{ OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, program) };
    if (!process) return false;
    wchar_t id[512];
    UINT32 length = 512;
    if (GetApplicationUserModelId(process.get(), &length, id) == ERROR_SUCCESS && app.id == id) return true;
    const std::wstring path = exePath(process.get());
    if (!app.path.empty() && !_wcsicmp(path.c_str(), app.path.c_str())) return true;
    const size_t name = path.find_last_of(L'\\') + 1, dot = path.find_last_of(L'.');
    return dot != std::wstring::npos && dot > name && spelled(path.substr(name, dot - name)) == spelled(app.name);
}
// Windows lets only the program that sent the last input bring a window to the front: a pointer that moves by nothing.
void mayBringForward() {
    INPUT none{ INPUT_MOUSE };
    none.mi.dwFlags = MOUSEEVENTF_MOVE;
    SendInput(1, &none, sizeof none);
    AllowSetForegroundWindow(ASFW_ANY);
}

}  // namespace

namespace hands {

int risk(const std::wstring& name) {
    const std::wstring all = spelled(name);
    const bool few = std::count(all.begin(), all.end(), L' ') <= 4;   // three words at most
    const auto has = [&](const auto& list) {   // the word begins the name, or the name is short
        return std::any_of(std::begin(list), std::end(list), [&](const wchar_t* one) {
            const size_t at = all.find(L" " + std::wstring(one) + L" ");
            return at != std::wstring::npos && (few || at == 0);
        });
    };
    return has(Theirs) ? 2 : has(Asks) ? 1 : 0;
}

bool button(Role role) {
    return role == Role::Button || role == Role::Split || role == Role::Link || role == Role::MenuItem || role == Role::Check;
}

bool saysStop(const std::wstring& said) {
    const auto all = words(said);
    return !all.empty() && std::all_of(all.begin(), all.end(), [](const std::wstring& w) {
        return among(w, { L"stop", L"cancel", L"para", L"pare", L"parar", L"cancela", L"cancelar" });
    });
}

std::wstring asksToOpen(const std::wstring& said) {
    const auto all = words(said);
    if (all.size() < 2 || !among(all[0], { L"open", L"abre", L"abra", L"abrir" })) return {};
    size_t i = 1;
    while (i + 1 < all.size() && among(all[i], { L"o", L"a", L"os", L"as", L"the", L"my", L"meu", L"minha" })) ++i;
    std::wstring name = all[i];
    while (++i < all.size()) name += L" " + all[i];
    return name;
}

const Listed* find(const std::vector<Listed>& apps, const std::wstring& name, bool very) {
    const std::wstring wanted = spelled(name);
    const auto each = words(name);
    if (each.empty()) return nullptr;
    const Listed* best = nullptr;
    int rank = very ? 1 : 3;   // the lower the better
    for (const Listed& app : apps) {
        const std::wstring is = spelled(app.name);
        const int r = is == wanted ? 0 : is.starts_with(wanted) ? 1 : hasAll(app.name, each) ? 2 : 3;
        if (r < rank || (best && r == rank && app.name.size() < best->name.size())) best = &app, rank = r;
    }
    return best;
}

bool installs(const std::wstring& app) {
    const auto all = words(app);
    return std::any_of(all.begin(), all.end(), [](const std::wstring& w) {
        return w.starts_with(L"install") || w.starts_with(L"uninstall") || w.starts_with(L"setup") || w.starts_with(L"instala") ||
               w.starts_with(L"desinstala");
    });
}

std::wstring folder(const std::wstring& name) {
    const std::wstring wanted = spelled(name);
    for (const auto& f : Folders)
        if (wanted == spelled(f.name)) return f.place;
    return {};
}

// Anything that a browser might read otherwise than this does is no address: a name before an @, a backslash, a blank.
std::wstring host(const std::wstring& address) {
    if (_wcsnicmp(address.c_str(), L"https://", 8)) return {};
    for (const wchar_t c : address)
        if (c <= L' ' || c == L'\\' || c == L'"' || c == 0x7F) return {};
    std::wstring out;
    size_t i = 8;
    for (; i < address.size() && address[i] < 128 && (iswalnum(address[i]) || address[i] == L'.' || address[i] == L'-'); ++i)
        out += static_cast<wchar_t>(towlower(address[i]));
    if (i < address.size() && address[i] == L':')
        for (++i; i < address.size() && iswdigit(address[i]); ++i) {}
    if (i < address.size() && address[i] != L'/' && address[i] != L'?' && address[i] != L'#') return {};
    return out;
}

bool freeHost(const std::wstring& host, const std::wstring& said) {
    for (const std::wstring site : { L"google.com", L"youtube.com", L"bing.com", L"duckduckgo.com", L"wikipedia.org" })
        if (host == site || (host.ends_with(L"." + site) && host.find(L'.') == host.size() - site.size() - 1)) return true;
    // or their own words had its name, which only an ending follows: github.com, www.github.com, bbc.co.uk
    const std::wstring bare = host.starts_with(L"www.") ? host.substr(4) : host;
    const size_t dot = bare.find(L'.');
    if (dot == std::wstring::npos) return false;
    const std::wstring name = spelled(bare.substr(0, dot)), ending = bare.substr(dot + 1);
    const size_t second = ending.find(L'.');
    const bool only = second == std::wstring::npos ||
                      (ending.find(L'.', second + 1) == std::wstring::npos && (ending.starts_with(L"co.") || ending.starts_with(L"com.")));
    return only && name.size() > 2 && spelled(said).find(name) != std::wstring::npos;
}

bool searches(const std::wstring& name) {
    bool found = false;
    for (const auto& w : words(name)) {
        if (w == L"address" || w == L"endereco" || w == L"url") return false;
        found = found || w == L"search" || w == L"find" || w == L"localizar" || w.starts_with(L"pesquis") || w.starts_with(L"procur") ||
                w.starts_with(L"busc");
    }
    return found;
}

bool passwords(const std::wstring& exe) {
    std::wstring name = spelled(exe);
    std::erase(name, L' ');
    for (const wchar_t* one : { L"1password", L"bitwarden", L"keepass", L"dashlane", L"lastpass", L"nordpass", L"protonpass", L"enpass" })
        if (name.starts_with(one)) return true;
    return false;
}

bool terminal(const std::wstring& kind, const std::wstring& focus) {
    return kind == L"ConsoleWindowClass" || kind == L"CASCADIA_HOSTING_WINDOW_CLASS" || kind == L"mintty" ||
           spelled(focus).find(L" terminal ") != std::wstring::npos;
}

bool runsOnEnter(const std::wstring& exe) {
    for (const wchar_t* one : { L"explorer.exe", L"startmenuexperiencehost.exe", L"searchhost.exe", L"searchapp.exe", L"searchui.exe" })
        if (!_wcsicmp(exe.c_str(), one)) return true;
    return false;
}

std::vector<INPUT> keys(const std::wstring& name) {
    std::vector<INPUT> out;
    const auto press = [&](WORD vk, bool up) {
        INPUT in{ INPUT_KEYBOARD };
        in.ki.wVk = vk;
        in.ki.wScan = static_cast<WORD>(MapVirtualKeyW(vk, MAPVK_VK_TO_VSC));
        // the grey keys: without this they are the number pad's
        in.ki.dwFlags = (vk >= VK_PRIOR && vk <= VK_DOWN) || vk == VK_DELETE ? KEYEVENTF_EXTENDEDKEY : 0;
        if (up) in.ki.dwFlags |= KEYEVENTF_KEYUP;
        out.push_back(in);
    };
    for (const auto& k : Keys)
        if (name == k.name) {
            if (k.with) press(k.with, false);
            press(k.key, false), press(k.key, true);
            if (k.with) press(k.with, true);
        }
    return out;
}

std::vector<INPUT> letters(const std::wstring& text) {
    std::vector<INPUT> out;
    const auto press = [&](WORD vk, WORD letter, DWORD flags) {
        INPUT in{ INPUT_KEYBOARD };
        in.ki.wVk = vk, in.ki.wScan = letter, in.ki.dwFlags = flags;
        out.push_back(in);
    };
    for (const wchar_t c : text) {
        if (c == L'\n') {
            press(VK_SHIFT, 0, 0), press(VK_RETURN, 0, 0), press(VK_RETURN, 0, KEYEVENTF_KEYUP), press(VK_SHIFT, 0, KEYEVENTF_KEYUP);
        } else {
            press(0, c, KEYEVENTF_UNICODE), press(0, c, KEYEVENTF_UNICODE | KEYEVENTF_KEYUP);
        }
    }
    return out;
}

// ---------------------------------------------------------------- Windows

About about(HWND window) {
    About out;
    if (!window) return out;
    GetWindowThreadProcessId(window, &out.program);
    wchar_t text[256]{};
    if (GetWindowTextW(window, text, 256)) out.title = text;   // another program's is read without asking it
    if (GetClassNameW(window, text, 256)) out.kind = text;
    // a Store app's frame belongs to one program for all of them: the app is the program of the window inside
    if (out.kind == L"ApplicationFrameWindow")
        if (const HWND inside = FindWindowExW(window, nullptr, L"Windows.UI.Core.CoreWindow", nullptr))
            GetWindowThreadProcessId(inside, &out.program);
    if (const winrt::handle process{ OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, out.program) }) {
        const std::wstring path = exePath(process.get());
        out.exe = path.substr(path.find_last_of(L'\\') + 1);
    }
    return out;
}

std::vector<Thing> controls(IUIAutomation2* automation, HWND front) {
    if (!automation || !front) return {};
    // the window in front and what it has open, that first
    struct Open { HWND front; DWORD program; std::vector<HWND> windows; } open{ front, 0, {} };
    GetWindowThreadProcessId(front, &open.program);
    EnumWindows([](HWND window, LPARAM to) -> BOOL {
        Open& all = *reinterpret_cast<Open*>(to);
        DWORD program = 0;
        GetWindowThreadProcessId(window, &program);
        if (window == all.front || program != all.program || !IsWindowVisible(window)) return TRUE;
        wchar_t kind[16]{};
        GetClassNameW(window, kind, 16);
        HWND owner = GetWindow(window, GW_OWNER);
        for (int i = 0; owner && owner != all.front && i < 8; ++i) owner = GetWindow(owner, GW_OWNER);
        if (owner == all.front || !wcscmp(kind, L"#32768")) all.windows.push_back(window);   // #32768: a menu
        return TRUE;
    }, reinterpret_cast<LPARAM>(&open));
    open.windows.push_back(front);

    // Programs made with Chromium build their list only once somebody asks, and take a moment over it
    wchar_t kind[64]{};
    GetClassNameW(front, kind, 64);
    const bool chromium = !wcsncmp(kind, L"Chrome_WidgetWin_", 17);
    thread_local std::vector<HWND> woken;
    if (chromium && std::find(woken.begin(), woken.end(), front) == woken.end()) {
        woken.push_back(front);
        const auto wake = [](HWND window) {
            DWORD_PTR result = 0;
            for (const LPARAM what : { LPARAM(1), static_cast<LPARAM>(OBJID_CLIENT) })
                SendMessageTimeoutW(window, WM_GETOBJECT, 0, what, SMTO_ABORTIFHUNG, 40, &result);
        };
        wake(front);
        for (HWND child = nullptr; (child = FindWindowExW(front, child, L"Chrome_RenderWidgetHostHWND", nullptr)) != nullptr;) wake(child);
    }
    for (const double end = seconds() + 1;; Sleep(150)) {
        std::vector<Thing> out = listed(automation, open.windows);
        if (!chromium || out.size() >= 5 || seconds() > end) return out;
    }
}

Thing at(IUIAutomation2* automation, POINT p) {
    winrt::com_ptr<IUIAutomationElement> element;
    if (!automation || FAILED(automation->ElementFromPoint(p, element.put())) || !element) return {};
    return read(automation, element);
}

Thing focused(IUIAutomation2* automation) {
    winrt::com_ptr<IUIAutomationElement> element;
    if (!automation || FAILED(automation->GetFocusedElement(element.put())) || !element) return {};
    Thing out = read(automation, element);
    winrt::com_ptr<IUIAutomationTreeWalker> walker;
    automation->get_ControlViewWalker(walker.put());
    for (int up = 0; walker && element && up < 40; ++up) {   // the first of them that is a window says which one it is in
        UIA_HWND window = nullptr;
        element->get_CurrentNativeWindowHandle(&window);
        if (window) {
            out.window = GetAncestor(static_cast<HWND>(window), GA_ROOT);
            break;
        }
        winrt::com_ptr<IUIAutomationElement> over;
        if (FAILED(walker->GetParentElement(element.get(), over.put()))) break;
        element = over;
    }
    return out;
}

std::vector<Listed> apps() {
    std::vector<Listed> out;
    winrt::com_ptr<IShellItem> all;
    winrt::com_ptr<IEnumShellItems> items;
    if (FAILED(SHGetKnownFolderItem(FOLDERID_AppsFolder, KF_FLAG_DEFAULT, nullptr, IID_PPV_ARGS(all.put()))) ||
        FAILED(all->BindToHandler(nullptr, BHID_EnumItems, IID_PPV_ARGS(items.put()))))
        return out;
    const auto owned = [](wchar_t* s) {
        std::wstring text = s ? s : L"";
        CoTaskMemFree(s);
        return text;
    };
    for (winrt::com_ptr<IShellItem> item; items->Next(1, item.put(), nullptr) == S_OK; item = nullptr) {
        wchar_t *name = nullptr, *id = nullptr, *path = nullptr;
        item->GetDisplayName(SIGDN_NORMALDISPLAY, &name);
        item->GetDisplayName(SIGDN_PARENTRELATIVEPARSING, &id);
        if (const auto more = item.try_as<IShellItem2>()) more->GetString(PKEY_Link_TargetParsingPath, &path);
        out.push_back({ owned(name), owned(id), owned(path) });
    }
    return out;
}

HWND raise(const Listed& app) {
    struct Search { const Listed& app; std::vector<std::wstring> words; HWND found; } search{ app, words(app.name), nullptr };
    if (search.words.empty()) return nullptr;
    EnumWindows([](HWND window, LPARAM to) -> BOOL {
        Search& s = *reinterpret_cast<Search*>(to);
        DWORD program = 0, cloaked = 0;
        GetWindowThreadProcessId(window, &program);
        wchar_t title[256]{};
        if (!IsWindowVisible(window) || program == GetCurrentProcessId() || GetWindow(window, GW_OWNER) ||
            (GetWindowLongW(window, GWL_EXSTYLE) & WS_EX_TOOLWINDOW) || !GetWindowTextW(window, title, 256) ||
            (SUCCEEDED(DwmGetWindowAttribute(window, DWMWA_CLOAKED, &cloaked, sizeof cloaked)) && cloaked))
            return TRUE;
        if (s.app.id.empty() ? !hasAll(title, s.words) : !isOf(window, s.app)) return TRUE;
        s.found = window;
        return FALSE;
    }, reinterpret_cast<LPARAM>(&search));
    if (search.found) {
        mayBringForward();
        if (IsIconic(search.found)) ShowWindowAsync(search.found, SW_RESTORE);
        SetForegroundWindow(search.found);
    }
    return search.found;
}

void start(const std::wstring& what) {
    mayBringForward();
    // the shell can take long to answer
    std::thread([what] {
        const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
        SHELLEXECUTEINFOW go{ sizeof go };
        go.fMask = SEE_MASK_NOASYNC | SEE_MASK_FLAG_NO_UI;   // the thread ends at once; no error box, ever
        go.lpFile = what.c_str();
        go.nShow = SW_SHOWNORMAL;
        ShellExecuteExW(&go);
        if (SUCCEEDED(com)) CoUninitialize();
    }).detach();
}

bool held() {
    for (const int key : { VK_CONTROL, VK_MENU, VK_SHIFT, VK_LWIN, VK_RWIN })
        if (GetAsyncKeyState(key) & 0x8000) return true;
    return false;
}

}  // namespace hands
