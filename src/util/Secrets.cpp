#include "util/Secrets.h"

#include <wx/secretstore.h>

namespace secrets {

bool Available(wxString* why) {
#if wxUSE_SECRETSTORE
    return wxSecretStore::GetDefault().IsOk(why);
#else
    if (why) *why = "wxSecretStore tidak tersedia di build ini";
    return false;
#endif
}

bool Save(const wxString& service, const wxString& user, const wxString& secret) {
#if wxUSE_SECRETSTORE
    wxSecretStore store = wxSecretStore::GetDefault();
    return store.IsOk() && store.Save(service, user, wxSecretValue(secret));
#else
    return false;
#endif
}

bool Load(const wxString& service, wxString* secret, wxString* user) {
#if wxUSE_SECRETSTORE
    wxSecretStore store = wxSecretStore::GetDefault();
    if (!store.IsOk()) return false;
    wxString u;
    wxSecretValue v;
    if (!store.Load(service, u, v)) return false;
    if (secret) *secret = v.GetAsString();
    if (user) *user = u;
    return true;
#else
    return false;
#endif
}

bool Delete(const wxString& service) {
#if wxUSE_SECRETSTORE
    wxSecretStore store = wxSecretStore::GetDefault();
    return store.IsOk() && store.Delete(service);
#else
    return false;
#endif
}

}  // namespace secrets
