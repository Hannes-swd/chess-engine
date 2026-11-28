#include "engine/process.hpp"

#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <csignal>
#include <fcntl.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace chess {

struct Process::Impl {
    std::mutex mutex;
    std::condition_variable cv;
    std::deque<std::string> lines;
    bool eof = false;
    std::thread reader;

#ifdef _WIN32
    HANDLE process = nullptr;
    HANDLE stdinWrite = nullptr;
    HANDLE stdoutRead = nullptr;

    void readerLoop() {
        std::string buf;
        char chunk[4096];
        DWORD n = 0;
        while (ReadFile(stdoutRead, chunk, sizeof(chunk), &n, nullptr) && n > 0) {
            buf.append(chunk, n);
            size_t pos;
            while ((pos = buf.find('\n')) != std::string::npos) {
                std::string line = buf.substr(0, pos);
                buf.erase(0, pos + 1);
                if (!line.empty() && line.back() == '\r') line.pop_back();
                {
                    std::lock_guard<std::mutex> lk(mutex);
                    lines.push_back(std::move(line));
                }
                cv.notify_one();
            }
        }
        {
            std::lock_guard<std::mutex> lk(mutex);
            if (!buf.empty()) lines.push_back(buf);
            eof = true;
        }
        cv.notify_all();
    }
#else
    pid_t pid = -1;
    int stdinWrite = -1;
    int stdoutRead = -1;

    void readerLoop() {
        std::string buf;
        char chunk[4096];
        ssize_t n = 0;
        while ((n = ::read(stdoutRead, chunk, sizeof(chunk))) > 0) {
            buf.append(chunk, static_cast<size_t>(n));
            size_t pos;
            while ((pos = buf.find('\n')) != std::string::npos) {
                std::string line = buf.substr(0, pos);
                buf.erase(0, pos + 1);
                if (!line.empty() && line.back() == '\r') line.pop_back();
                {
                    std::lock_guard<std::mutex> lk(mutex);
                    lines.push_back(std::move(line));
                }
                cv.notify_one();
            }
        }
        {
            std::lock_guard<std::mutex> lk(mutex);
            if (!buf.empty()) lines.push_back(buf);
            eof = true;
        }
        cv.notify_all();
    }
#endif
};

Process::Process() : impl_(std::make_unique<Impl>()) {}

Process::~Process() { stop(std::chrono::milliseconds(500)); }

#ifdef _WIN32

bool Process::start(const std::filesystem::path& executable, std::string& error) {
    if (impl_->process) {
        error = "Prozess läuft bereits";
        return false;
    }
    if (!std::filesystem::exists(executable)) {
        error = "Datei nicht gefunden: " + executable.string();
        return false;
    }

    SECURITY_ATTRIBUTES sa{};
    sa.nLength = sizeof(sa);
    sa.bInheritHandle = TRUE;

    HANDLE childStdinRead = nullptr, childStdoutWrite = nullptr;
    if (!CreatePipe(&childStdinRead, &impl_->stdinWrite, &sa, 0) ||
        !CreatePipe(&impl_->stdoutRead, &childStdoutWrite, &sa, 0)) {
        error = "Pipes konnten nicht erstellt werden";
        return false;
    }
    // Unsere Enden duerfen nicht ans Kind vererbt werden
    SetHandleInformation(impl_->stdinWrite, HANDLE_FLAG_INHERIT, 0);
    SetHandleInformation(impl_->stdoutRead, HANDLE_FLAG_INHERIT, 0);

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = childStdinRead;
    si.hStdOutput = childStdoutWrite;
    si.hStdError = childStdoutWrite;

    PROCESS_INFORMATION pi{};
    std::wstring cmd = L"\"" + executable.wstring() + L"\"";
    const std::wstring workdir = executable.parent_path().wstring();
    const BOOL ok = CreateProcessW(executable.wstring().c_str(), cmd.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW,
                                   nullptr, workdir.empty() ? nullptr : workdir.c_str(), &si, &pi);
    CloseHandle(childStdinRead);
    CloseHandle(childStdoutWrite);
    if (!ok) {
        error = "Programm konnte nicht gestartet werden (Fehler " + std::to_string(GetLastError()) + ")";
        CloseHandle(impl_->stdinWrite);
        CloseHandle(impl_->stdoutRead);
        impl_->stdinWrite = impl_->stdoutRead = nullptr;
        return false;
    }
    CloseHandle(pi.hThread);
    impl_->process = pi.hProcess;
    impl_->eof = false;
    impl_->reader = std::thread([this] { impl_->readerLoop(); });
    return true;
}

bool Process::writeLine(const std::string& line) {
    if (!impl_->stdinWrite) return false;
    const std::string data = line + "\n";
    DWORD written = 0;
    return WriteFile(impl_->stdinWrite, data.data(), static_cast<DWORD>(data.size()), &written, nullptr) &&
           written == data.size();
}

void Process::stop(std::chrono::milliseconds grace) {
    if (!impl_->process) return;
    if (impl_->stdinWrite) {
        CloseHandle(impl_->stdinWrite);
        impl_->stdinWrite = nullptr;
    }
    if (WaitForSingleObject(impl_->process, static_cast<DWORD>(grace.count())) == WAIT_TIMEOUT)
        TerminateProcess(impl_->process, 1);
    WaitForSingleObject(impl_->process, 2000);
    if (impl_->reader.joinable()) impl_->reader.join();
    CloseHandle(impl_->stdoutRead);
    CloseHandle(impl_->process);
    impl_->stdoutRead = nullptr;
    impl_->process = nullptr;
}

#else

// POSIX (Android, Linux, macOS): Kind-Prozess mit zwei Pipes fuer stdin/stdout
bool Process::start(const std::filesystem::path& executable, std::string& error) {
    if (impl_->pid > 0) {
        error = "Prozess läuft bereits";
        return false;
    }
    if (!std::filesystem::exists(executable)) {
        error = "Datei nicht gefunden: " + executable.string();
        return false;
    }
    int toChild[2], fromChild[2];
    if (::pipe(toChild) != 0) {
        error = "Pipes konnten nicht erstellt werden";
        return false;
    }
    if (::pipe(fromChild) != 0) {
        ::close(toChild[0]);
        ::close(toChild[1]);
        error = "Pipes konnten nicht erstellt werden";
        return false;
    }
    const std::string exe = executable.string();
    const std::string dir = executable.parent_path().string();
    const pid_t pid = ::fork();
    if (pid < 0) {
        error = "Programm konnte nicht gestartet werden (fork)";
        for (int fd : {toChild[0], toChild[1], fromChild[0], fromChild[1]}) ::close(fd);
        return false;
    }
    if (pid == 0) {  // Kind
        ::dup2(toChild[0], STDIN_FILENO);
        ::dup2(fromChild[1], STDOUT_FILENO);
        ::dup2(fromChild[1], STDERR_FILENO);
        for (int fd : {toChild[0], toChild[1], fromChild[0], fromChild[1]}) ::close(fd);
        if (!dir.empty() && ::chdir(dir.c_str()) != 0) {
            // Arbeitsordner egal, Stockfish braucht ihn nicht
        }
        ::execl(exe.c_str(), exe.c_str(), static_cast<char*>(nullptr));
        ::_exit(127);
    }
    ::close(toChild[0]);
    ::close(fromChild[1]);
    ::signal(SIGPIPE, SIG_IGN);  // Schreiben in eine geschlossene Pipe soll nicht das Programm beenden
    impl_->pid = pid;
    impl_->stdinWrite = toChild[1];
    impl_->stdoutRead = fromChild[0];
    impl_->eof = false;
    impl_->reader = std::thread([this] { impl_->readerLoop(); });
    return true;
}

bool Process::writeLine(const std::string& line) {
    if (impl_->stdinWrite < 0) return false;
    const std::string data = line + "\n";
    size_t done = 0;
    while (done < data.size()) {
        const ssize_t n = ::write(impl_->stdinWrite, data.data() + done, data.size() - done);
        if (n <= 0) return false;
        done += static_cast<size_t>(n);
    }
    return true;
}

void Process::stop(std::chrono::milliseconds grace) {
    if (impl_->pid <= 0) return;
    if (impl_->stdinWrite >= 0) {
        ::close(impl_->stdinWrite);
        impl_->stdinWrite = -1;
    }
    const auto deadline = std::chrono::steady_clock::now() + grace;
    int status = 0;
    bool exited = false;
    while (std::chrono::steady_clock::now() < deadline) {
        if (::waitpid(impl_->pid, &status, WNOHANG) == impl_->pid) {
            exited = true;
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    if (!exited) {
        ::kill(impl_->pid, SIGKILL);
        ::waitpid(impl_->pid, &status, 0);
    }
    if (impl_->reader.joinable()) impl_->reader.join();
    ::close(impl_->stdoutRead);
    impl_->stdoutRead = -1;
    impl_->pid = -1;
}

#endif

std::optional<std::string> Process::readLine(std::chrono::milliseconds timeout) {
    std::unique_lock<std::mutex> lk(impl_->mutex);
    impl_->cv.wait_for(lk, timeout, [&] { return !impl_->lines.empty() || impl_->eof; });
    if (impl_->lines.empty()) return std::nullopt;
    std::string line = std::move(impl_->lines.front());
    impl_->lines.pop_front();
    return line;
}

bool Process::finished() const {
    std::lock_guard<std::mutex> lk(impl_->mutex);
    return impl_->eof && impl_->lines.empty();
}

}  // namespace chess
