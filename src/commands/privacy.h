#pragma once

#include <cstddef>
#include <memory>
#include <string>

namespace rei::commands::privacy {

// Streaming PipeWire capture monitor: keeps only minimal Node/Link fields in memory
// (never full pw-dump JSON trees). Lazy-allocates internal state on first feed().
class Monitor {
public:
    Monitor();
    ~Monitor();
    Monitor(Monitor&&) noexcept;
    Monitor& operator=(Monitor&&) noexcept;
    Monitor(const Monitor&) = delete;
    Monitor& operator=(const Monitor&) = delete;

    // Feeds raw bytes from `pw-dump --monitor --no-colors`.
    // Returns true and writes the latest "mic\tcam\tscreen" row into `outRow` when state changes.
    bool feed(const char* data, size_t len, std::string& outRow);
    void reset();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

// Monitors PipeWire capture links and prints "mic\tcam\tscreen" on stdout whenever state changes.
// If `readStdin` is true, reads pw-dump JSON frames from stdin instead of spawning pw-dump.
int monitor(bool readStdin);

// Entry point for `rei privacy monitor [--stdin]`
int runCli(int argc, char** argv);

} // namespace rei::commands::privacy
