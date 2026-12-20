#include "ai/SseParser.h"

void SseParser::Reset() {
    m_buf.clear();
    m_event.clear();
    m_data.clear();
}

void SseParser::Feed(const char* p, size_t n) {
    m_buf.append(p, n);
    size_t nl;
    while ((nl = m_buf.find('\n')) != std::string::npos) {
        std::string line = m_buf.substr(0, nl);
        m_buf.erase(0, nl + 1);
        Line(std::move(line));
    }
}

void SseParser::Finish() {
    if (!m_buf.empty()) {
        std::string rest;
        rest.swap(m_buf);
        Line(std::move(rest));
    }
    Line(std::string());
}

void SseParser::Line(std::string line) {
    if (!line.empty() && line.back() == '\r') line.pop_back();
    if (line.empty()) {
        if (!m_data.empty() && onEvent) onEvent(m_event, m_data);
        m_event.clear();
        m_data.clear();
        return;
    }
    if (line[0] == ':') return;
    size_t colon = line.find(':');
    std::string field = line.substr(0, colon);
    std::string value = colon == std::string::npos ? std::string() : line.substr(colon + 1);
    if (!value.empty() && value[0] == ' ') value.erase(0, 1);
    if (field == "event") m_event = value;
    else if (field == "data") {
        if (!m_data.empty()) m_data += "\n";
        m_data += value;
    }
}
