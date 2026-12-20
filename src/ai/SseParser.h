#pragma once
#include <functional>
#include <string>

// Parser Server-Sent Events minimal (event:/data:/baris kosong).
class SseParser {
public:
    std::function<void(const std::string& event, const std::string& data)> onEvent;
    void Feed(const char* p, size_t n);
    void Finish();
    void Reset();

private:
    void Line(std::string line);
    std::string m_buf, m_event, m_data;
};
