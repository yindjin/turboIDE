#pragma once
#include <wx/arrstr.h>
#include <wx/utils.h>

#include <string>
#include <vector>

// argv untuk wxExecute tanpa shell (tidak ada masalah quoting), aman untuk
// build wxString UTF-8 maupun wchar_t.
class ArgvW {
public:
    explicit ArgvW(const wxArrayString& args) {
        for (const wxString& a : args) m_store.push_back(a.ToStdWstring());
        for (const std::wstring& s : m_store) m_ptrs.push_back(s.c_str());
        m_ptrs.push_back(nullptr);
    }
    const wchar_t* const* Get() const { return m_ptrs.data(); }

private:
    std::vector<std::wstring> m_store;
    std::vector<const wchar_t*> m_ptrs;
};

inline long ExecArgv(const wxArrayString& args, int flags, wxProcess* proc = nullptr,
                     const wxExecuteEnv* env = nullptr) {
    ArgvW argv(args);
    return wxExecute(argv.Get(), flags, proc, env);
}
