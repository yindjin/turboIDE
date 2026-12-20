#pragma once
#include <wx/log.h>
#include <wx/process.h>
#include <wx/stream.h>

#include <algorithm>
#include <string>

// Mengirim data ke stdin proses anak tanpa memblokir UI. Pipe di Unix
// non-blocking: saat penuh, Write() hanya menulis sebagian (atau 0 byte), jadi
// posisi dimajukan sebesar byte yang benar-benar tertulis dan sisanya dicoba
// lagi pada Pump() berikutnya. stdin baru ditutup setelah semuanya terkirim.
class StdinFeeder {
public:
    void Queue(const std::string& data) { m_buf.append(data); }
    void CloseWhenDrained() { m_closeWhenDrained = true; }
    size_t Pending() const { return m_buf.size() - m_pos; }
    bool Failed() const { return m_failed; }
    void Reset() { *this = StdinFeeder(); }

    void Pump(wxProcess* proc) {
        if (!proc || m_closed) return;
        wxOutputStream* os = proc->GetOutputStream();
        if (!os) return;
        wxLogNull quiet;  // EPIPE (proses sudah keluar) jangan jadi dialog error
        for (int i = 0; i < 32 && m_pos < m_buf.size(); ++i) {
            const size_t n = std::min<size_t>(16384, m_buf.size() - m_pos);
            os->Reset();
            os->Write(m_buf.data() + m_pos, n);
            const size_t written = os->LastWrite();
            // Pipe penuh bukan error (0 byte, NO_ERROR). Pembaca sudah tidak ada:
            // Unix → WRITE_ERROR (EPIPE), Windows → EOF (ERROR_BROKEN_PIPE).
            if (os->GetLastError() != wxSTREAM_NO_ERROR) {
                m_failed = true;
                m_closed = true;
                return;
            }
            m_pos += written;
            if (written < n) break;  // pipe penuh: lanjut di tick berikutnya
        }
        if (m_pos >= m_buf.size()) {
            m_buf.clear();
            m_pos = 0;
            if (m_closeWhenDrained) {
                proc->CloseOutput();
                m_closed = true;
            }
        }
    }

private:
    std::string m_buf;
    size_t m_pos = 0;
    bool m_closeWhenDrained = false;
    bool m_closed = false;
    bool m_failed = false;
};
