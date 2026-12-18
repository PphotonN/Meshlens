#include "Assoc.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifdef APIENTRY
#undef APIENTRY
#endif
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shlwapi.h>

#include <string>
#include <vector>

static const wchar_t* kProgId = L"Meshlens.Model";
static const wchar_t* kAppKey = L"Software\\Meshlens";
static const wchar_t* kBackupKey = L"Software\\Meshlens\\Replaced";

// The same list Setup registers (Setup.cs, Shell.Extensions); Setup also writes it to HKCU\Software\Meshlens\Extensions.
static std::vector<std::wstring> Extensions() {
    std::vector<std::wstring> out;
    wchar_t buf[2048];
    DWORD size = sizeof(buf);
    if (RegGetValueW(HKEY_CURRENT_USER, kAppKey, L"Extensions", RRF_RT_REG_SZ, nullptr, buf, &size) == ERROR_SUCCESS) {
        std::wstring s(buf), cur;
        for (wchar_t c : s + L";") {
            if (c == L';') { if (!cur.empty()) out.push_back(cur); cur.clear(); }
            else cur += c;
        }
    }
    if (out.empty())
        out = {L".fbx", L".glb", L".gltf", L".obj", L".dae", L".3ds", L".stl", L".ply", L".3mf", L".x", L".ms3d", L".md2", L".md3", L".md5mesh",
               L".mdl", L".smd", L".b3d", L".lwo", L".lws", L".ase", L".ac", L".off", L".iqm", L".x3d", L".pmx", L".ogex", L".cob", L".q3o", L".xgl", L".zgl"};
    return out;
}

static bool HasValue(HKEY root, const std::wstring& path, const wchar_t* name) {
    return RegGetValueW(root, path.c_str(), name, RRF_RT_REG_SZ, nullptr, nullptr, nullptr) == ERROR_SUCCESS;
}

static std::wstring ReadString(HKEY root, const std::wstring& path, const wchar_t* name) {
    wchar_t buf[512];
    DWORD size = sizeof(buf);
    if (RegGetValueW(root, path.c_str(), name, RRF_RT_REG_SZ, nullptr, buf, &size) != ERROR_SUCCESS) return {};
    return buf;
}

static void WriteString(const std::wstring& path, const wchar_t* name, const std::wstring& value) {
    RegSetKeyValueW(HKEY_CURRENT_USER, path.c_str(), name, REG_SZ, value.c_str(), DWORD((value.size() + 1) * sizeof(wchar_t)));
}

static bool OpensInMeshlens(const std::wstring& ext) {
    wchar_t buf[256];
    DWORD n = 256;
    if (FAILED(AssocQueryStringW(ASSOCF_NONE, ASSOCSTR_PROGID, ext.c_str(), nullptr, buf, &n))) return false;
    return _wcsicmp(buf, kProgId) == 0;
}

// The user picked a program for this format (in "Open with" or Settings): only Settings may change it.
static bool UserChose(const std::wstring& ext) {
    std::wstring base = L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\FileExts\\" + ext;
    return HasValue(HKEY_CURRENT_USER, base + L"\\UserChoice", L"ProgId")
        || HasValue(HKEY_CURRENT_USER, base + L"\\UserChoiceLatest\\ProgId", L"ProgId");
}

AssocState QueryAssoc() {
    AssocState s;
    s.registered = HasValue(HKEY_CURRENT_USER, L"Software\\RegisteredApplications", L"Meshlens");
    for (auto& e : Extensions()) {
        ++s.total;
        if (OpensInMeshlens(e)) ++s.ours;
    }
    return s;
}

AssocState MakeDefault(bool openSettings) {
    bool changed = false, left = false;
    for (auto& e : Extensions()) {
        if (OpensInMeshlens(e)) continue;
        if (UserChose(e)) { left = true; continue; }
        std::wstring key = L"Software\\Classes\\" + e;
        std::wstring old = ReadString(HKEY_CURRENT_USER, key, nullptr);
        if (!old.empty() && _wcsicmp(old.c_str(), kProgId) != 0 && !HasValue(HKEY_CURRENT_USER, kBackupKey, key.c_str()))
            WriteString(kBackupKey, key.c_str(), old);
        WriteString(key, nullptr, kProgId);
        // no "new app can open this file" prompt for a format Meshlens was just given
        DWORD zero = 0;
        std::wstring toast = std::wstring(kProgId) + L"_" + e;
        RegSetKeyValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\ApplicationAssociationToasts",
                        toast.c_str(), REG_DWORD, &zero, sizeof(zero));
        changed = true;
    }
    if (changed) SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
    if (left && openSettings)
        ShellExecuteW(nullptr, L"open", L"ms-settings:defaultapps?registeredAppUser=Meshlens", nullptr, nullptr, SW_SHOWNORMAL);
    return QueryAssoc();
}
