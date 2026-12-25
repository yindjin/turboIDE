#include "editor/FileIO.h"

#include <wx/file.h>
#include <wx/filename.h>
#include <wx/stc/stc.h>
#include <wx/strconv.h>

#ifdef __WXMSW__
#include <wx/msw/wrapwin.h>
#else
#include <sys/stat.h>
#include <climits>
#include <cstdlib>
#endif

#ifndef __WXMSW__
static long long MTimeNs(const struct stat& st) {
#ifdef __APPLE__
    const struct timespec& t = st.st_mtimespec;
#else
    const struct timespec& t = st.st_mtim;
#endif
    return static_cast<long long>(t.tv_sec) * 1000000000LL + t.tv_nsec;
}
#endif

const char* EncodingName(Encoding e) {
    switch (e) {
        case Encoding::Utf8: return "UTF-8";
        case Encoding::Utf8Bom: return "UTF-8 BOM";
        case Encoding::Utf16LE: return "UTF-16 LE";
        case Encoding::Utf16BE: return "UTF-16 BE";
        case Encoding::Latin1: return "Latin-1";
    }
    return "UTF-8";
}

bool IsValidUtf8(const char* p, size_t n) {
    const unsigned char* s = reinterpret_cast<const unsigned char*>(p);
    size_t i = 0;
    while (i < n) {
        unsigned char c = s[i];
        if (c < 0x80) { ++i; continue; }
        int len = (c & 0xE0) == 0xC0 ? 2 : (c & 0xF0) == 0xE0 ? 3 : (c & 0xF8) == 0xF0 ? 4 : 0;
        if (len == 0 || i + len > n) return false;
        for (int k = 1; k < len; ++k)
            if ((s[i + k] & 0xC0) != 0x80) return false;
        i += len;
    }
    return true;
}

int DetectEol(const char* p, size_t n) {
    size_t crlf = 0, lf = 0, cr = 0;
    n = n > (1u << 20) ? (1u << 20) : n;
    for (size_t i = 0; i < n; ++i) {
        if (p[i] == '\r') {
            if (i + 1 < n && p[i + 1] == '\n') { ++crlf; ++i; }
            else ++cr;
        } else if (p[i] == '\n') ++lf;
    }
    if (crlf > lf && crlf >= cr) return wxSTC_EOL_CRLF;
    if (cr > lf && cr > crlf) return wxSTC_EOL_CR;
    if (lf == 0 && crlf == 0 && cr == 0) {
#ifdef __WXMSW__
        return wxSTC_EOL_CRLF;
#endif
    }
    return wxSTC_EOL_LF;
}

wxDateTime FileMTime(const wxString& path) {
#ifdef __WXMSW__
    wxFileName fn(path);
    return fn.FileExists() ? fn.GetModificationTime() : wxDateTime();
#else
    // Sampai milidetik (wx membulatkan ke detik): agent AI bisa mengubah file dua kali dalam sedetik.
    struct stat st;
    if (stat(path.fn_str(), &st) != 0 || !S_ISREG(st.st_mode)) return wxDateTime();
    return wxDateTime(wxLongLong(MTimeNs(st) / 1000000));
#endif
}

long long DirStamp(const wxString& path) {
#ifdef __WXMSW__
    // Ditanyakan ke folder itu sendiri; salinan di folder induknya (FindFirstFile) bisa terlambat.
    WIN32_FILE_ATTRIBUTE_DATA a;
    if (!::GetFileAttributesExW(path.wc_str(), GetFileExInfoStandard, &a)) return -1;
    return static_cast<long long>(a.ftLastWriteTime.dwHighDateTime) << 32 | a.ftLastWriteTime.dwLowDateTime;
#else
    struct stat st;
    return stat(path.fn_str(), &st) == 0 ? MTimeNs(st) : -1;
#endif
}

long long FileSize(const wxString& path) {
    wxULongLong s = wxFileName::GetSize(path);
    return s == wxInvalidSize ? -1 : static_cast<long long>(s.GetValue());
}

// Surrogate harus berpasangan (D800–DBFF lalu DC00–DFFF). Dicek sendiri, karena
// dengan wchar_t 16-bit (Windows) wx menyalin UTF-16 apa adanya tanpa validasi.
static bool ValidUtf16(const char* p, size_t n, bool le) {
    const auto* b = reinterpret_cast<const unsigned char*>(p);
    auto unit = [&](size_t i) { return le ? unsigned(b[i] | b[i + 1] << 8) : unsigned(b[i] << 8 | b[i + 1]); };
    for (size_t i = 0; i + 1 < n; i += 2) {
        const unsigned u = unit(i);
        if (u >= 0xDC00 && u <= 0xDFFF) return false;  // low tanpa high
        if (u >= 0xD800 && u <= 0xDBFF) {
            if (i + 3 >= n) return false;
            const unsigned v = unit(i + 2);
            if (v < 0xDC00 || v > 0xDFFF) return false;
            i += 2;
        }
    }
    return true;
}

// false = data UTF-16 rusak (terpotong / jumlah byte ganjil / surrogate tanpa pasangan).
static bool FromWide(const wxMBConv& conv, const char* p, size_t n, bool le, std::string* out) {
    out->clear();
    if (n == 0) return true;
    if (n % 2 != 0 || !ValidUtf16(p, n, le)) return false;
    size_t outLen = 0;
    wxWCharBuffer w = conv.cMB2WC(p, n, &outLen);
    if (!w.data() || outLen == wxCONV_FAILED) return false;
    wxString s(w.data(), outLen);
    wxScopedCharBuffer u = s.utf8_str();
    // wchar_t 16-bit (Windows) meloloskan surrogate tanpa pasangan; konversi ke UTF-8
    // lalu gagal jadi kosong. Teks kosong dari input tidak kosong = rusak.
    if (outLen > 0 && u.length() == 0) return false;
    out->assign(u.data(), u.length());
    return true;
}

bool ReadTextFile(const wxString& path, LoadedFile* out, wxString* err) {
    wxFile f;
    if (!f.Open(path, wxFile::read)) {
        if (err) *err = "tidak bisa membuka file";
        return false;
    }
    wxFileOffset len = f.Length();
    std::string raw;
    raw.resize(static_cast<size_t>(len > 0 ? len : 0));
    if (len > 0 && static_cast<size_t>(f.Read(&raw[0], raw.size())) != raw.size()) {
        if (err) *err = "gagal membaca file";
        return false;
    }
    const unsigned char* b = reinterpret_cast<const unsigned char*>(raw.data());
    if (raw.size() >= 3 && b[0] == 0xEF && b[1] == 0xBB && b[2] == 0xBF) {
        out->enc = Encoding::Utf8Bom;
        out->utf8 = raw.substr(3);
    } else if (raw.size() >= 2 && ((b[0] == 0xFF && b[1] == 0xFE) || (b[0] == 0xFE && b[1] == 0xFF))) {
        const bool le = b[0] == 0xFF;
        out->enc = le ? Encoding::Utf16LE : Encoding::Utf16BE;
        const bool ok = le ? FromWide(wxMBConvUTF16LE(), raw.data() + 2, raw.size() - 2, true, &out->utf8)
                           : FromWide(wxMBConvUTF16BE(), raw.data() + 2, raw.size() - 2, false, &out->utf8);
        if (!ok) {  // jangan buka kosong: menyimpan nanti akan menghapus isinya
            if (err) *err = wxString::Format("file %s rusak atau terpotong (%zu byte) — tidak dibuka agar isinya tidak hilang",
                                             le ? "UTF-16 LE" : "UTF-16 BE", raw.size());
            return false;
        }
    } else {
        size_t probe = raw.size() < 8192 ? raw.size() : 8192;
        out->binary = raw.find('\0') < probe;
        if (IsValidUtf8(raw.data(), raw.size())) {
            out->enc = Encoding::Utf8;
            out->utf8.swap(raw);
        } else {
            out->enc = Encoding::Latin1;  // setiap byte valid → tidak ada data yang hilang
            std::string u;
            u.reserve(raw.size() + raw.size() / 8);
            for (unsigned char c : raw) {
                if (c < 0x80) u.push_back(static_cast<char>(c));
                else { u.push_back(static_cast<char>(0xC0 | (c >> 6))); u.push_back(static_cast<char>(0x80 | (c & 0x3F))); }
            }
            out->utf8.swap(u);
        }
    }
    out->eol = DetectEol(out->utf8.data(), out->utf8.size());
    return true;
}

wxString RealPath(const wxString& path) {
#ifndef __WXMSW__
    char buf[PATH_MAX];
    if (realpath(path.fn_str(), buf)) return wxString(buf, wxConvFile);
#endif
    return path;  // file baru (belum ada) atau Windows
}

bool WriteTextFile(const wxString& path, const char* utf8, size_t len, Encoding enc, wxString* err) {
    std::string bytes;
    if (enc == Encoding::Utf8 || enc == Encoding::Utf8Bom) {
        if (enc == Encoding::Utf8Bom) bytes = "\xEF\xBB\xBF";
        bytes.append(utf8, len);
    } else {
        wxString s = wxString::FromUTF8(utf8, len);
        size_t outLen = 0;
        wxCharBuffer buf;
        if (enc == Encoding::Latin1) {
            wxCSConv conv(wxFONTENCODING_ISO8859_1);
            buf = conv.cWC2MB(s.wc_str(), s.length(), &outLen);
        } else if (enc == Encoding::Utf16LE) {
            bytes = "\xFF\xFE";
            buf = wxMBConvUTF16LE().cWC2MB(s.wc_str(), s.length(), &outLen);
        } else {
            bytes = "\xFE\xFF";
            buf = wxMBConvUTF16BE().cWC2MB(s.wc_str(), s.length(), &outLen);
        }
        if (!buf.data() || outLen == wxCONV_FAILED) {
            if (err) *err = wxString::Format("teks berisi karakter yang tidak bisa disimpan sebagai %s — ganti encoding ke UTF-8",
                                             EncodingName(enc));
            return false;
        }
        bytes.append(buf.data(), outLen);
    }
    // Tulis ke file sementara lalu rename: file lama aman kalau terjadi crash.
    // Lewat symlink? Tulis ke file aslinya, kalau tidak symlink berubah jadi file biasa.
    const wxString target = RealPath(path);
    wxTempFile tmp;
    if (!tmp.Open(target) || !tmp.Write(bytes.data(), bytes.size()) || !tmp.Commit()) {
        if (err) *err = "gagal menulis file (izin akses / disk penuh?)";
        return false;
    }
    return true;
}
