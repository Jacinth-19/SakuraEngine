#include "sakura/engine/SmtpMailTransport.hpp"

#include <algorithm>
#include <array>
#include <cerrno>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <string>

#if defined(__unix__) || defined(__APPLE__)
#include <csignal>
#include <fcntl.h>
#include <netdb.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace sakura {
namespace {

constexpr int kMaxLineBytes = 8192;

// Pipes raise SIGPIPE when the far end dies mid-write (e.g. s_client exits on a
// bad handshake). The transport must report that as an error, not kill the process.
void ignoreSigPipeOnce() {
#if defined(__unix__) || defined(__APPLE__)
    static const bool once = [] {
        std::signal(SIGPIPE, SIG_IGN);
        return true;
    }();
    (void)once;
#endif
}

bool popLine(std::string& buffer, std::string& out) {
    const std::size_t pos = buffer.find("\r\n");
    if (pos == std::string::npos) {
        const std::size_t lonePos = buffer.find('\n');
        if (lonePos != std::string::npos) {
            out = buffer.substr(0, lonePos);
            buffer.erase(0, lonePos + 1);
            if (!out.empty() && out.back() == '\r') out.pop_back();
            return true;
        }
        return false;
    }
    out = buffer.substr(0, pos);
    buffer.erase(0, pos + 2);
    return true;
}

std::string trimCopy(const std::string& s) {
    const std::size_t b = s.find_first_not_of(" \t\r\n");
    if (b == std::string::npos) return {};
    const std::size_t e = s.find_last_not_of(" \t\r\n");
    return s.substr(b, e - b + 1);
}

} // namespace

const char* smtpSecurityName(SmtpSecurity security) noexcept {
    switch (security) {
    case SmtpSecurity::ImplicitTls: return "ImplicitTLS(465)";
    case SmtpSecurity::StartTls:    return "STARTTLS(587)";
    case SmtpSecurity::Plaintext:   return "Plaintext";
    default:                        return "Plaintext";
    }
}

std::string smtpBase64Encode(const std::string& raw) {
    static const char* kTable = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    out.reserve(((raw.size() + 2) / 3) * 4);
    std::size_t i = 0;
    while (i + 2 < raw.size()) {
        const unsigned int triple = (static_cast<unsigned char>(raw[i]) << 16) |
                                    (static_cast<unsigned char>(raw[i + 1]) << 8) |
                                    (static_cast<unsigned char>(raw[i + 2]));
        out.push_back(kTable[(triple >> 18) & 0x3F]);
        out.push_back(kTable[(triple >> 12) & 0x3F]);
        out.push_back(kTable[(triple >> 6) & 0x3F]);
        out.push_back(kTable[triple & 0x3F]);
        i += 3;
    }
    const std::size_t remaining = raw.size() - i;
    if (remaining == 1) {
        const unsigned int triple = (static_cast<unsigned char>(raw[i]) << 16);
        out.push_back(kTable[(triple >> 18) & 0x3F]);
        out.push_back(kTable[(triple >> 12) & 0x3F]);
        out += "==";
    } else if (remaining == 2) {
        const unsigned int triple = (static_cast<unsigned char>(raw[i]) << 16) |
                                    (static_cast<unsigned char>(raw[i + 1]) << 8);
        out.push_back(kTable[(triple >> 18) & 0x3F]);
        out.push_back(kTable[(triple >> 12) & 0x3F]);
        out.push_back(kTable[(triple >> 6) & 0x3F]);
        out.push_back('=');
    }
    return out;
}

// ============================================================================
// TcpSmtpChannel
// ============================================================================
TcpSmtpChannel::TcpSmtpChannel(std::string host, int port, int timeoutMs)
    : host_(std::move(host)), port_(port), timeoutMs_(std::max(200, timeoutMs)) {
    ignoreSigPipeOnce();
}

TcpSmtpChannel::~TcpSmtpChannel() { close(); }

bool TcpSmtpChannel::open(std::string& error) {
#if defined(__unix__) || defined(__APPLE__)
    addrinfo hints{};
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    addrinfo* resolved = nullptr;
    const std::string portStr = std::to_string(port_);
    if (::getaddrinfo(host_.c_str(), portStr.c_str(), &hints, &resolved) != 0 || resolved == nullptr) {
        error = "getaddrinfo failed for " + host_ + ":" + portStr;
        return false;
    }
    int lastErrno = 0;
    for (addrinfo* it = resolved; it != nullptr; it = it->ai_next) {
        const int fd = ::socket(it->ai_family, it->ai_socktype, it->ai_protocol);
        if (fd < 0) {
            lastErrno = errno;
            continue;
        }
        const int flags = ::fcntl(fd, F_GETFL, 0);
        ::fcntl(fd, F_SETFL, flags | O_NONBLOCK);
        int rc = ::connect(fd, it->ai_addr, it->ai_addrlen);
        if (rc != 0 && errno == EINPROGRESS) {
            pollfd pfd{fd, POLLOUT, 0};
            rc = ::poll(&pfd, 1, timeoutMs_);
            if (rc > 0) {
                int soError = 0;
                socklen_t len = sizeof(soError);
                ::getsockopt(fd, SOL_SOCKET, SO_ERROR, &soError, &len);
                rc = (soError == 0) ? 0 : -1;
                if (soError != 0) errno = soError;
            } else {
                rc = -1;
                errno = ETIMEDOUT;
            }
        }
        if (rc == 0) {
            ::fcntl(fd, F_SETFL, flags); // back to blocking; reads are poll-gated
            timeval tv{timeoutMs_ / 1000, (timeoutMs_ % 1000) * 1000};
            ::setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
            ::setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
            fd_ = fd;
            ::freeaddrinfo(resolved);
            return true;
        }
        lastErrno = errno;
        ::close(fd);
    }
    ::freeaddrinfo(resolved);
    error = "connect failed for " + host_ + ":" + portStr + " (" + std::strerror(lastErrno) + ")";
    return false;
#else
    error = "TCP SMTP transport is POSIX-only in this build";
    return false;

#endif
}

bool TcpSmtpChannel::writeLine(const std::string& line, std::string& error) {
#if defined(__unix__) || defined(__APPLE__)
    if (fd_ < 0) {
        error = "socket not open";
        return false;
    }
    std::string payload = line;
    payload += "\r\n";
    std::size_t sent = 0;
    while (sent < payload.size()) {
        const ssize_t n = ::send(fd_, payload.data() + sent, payload.size() - sent, 0);
        if (n <= 0) {
            error = std::string("send failed: ") + std::strerror(errno);
            return false;
        }
        sent += static_cast<std::size_t>(n);
    }
    return true;
#else
    (void)line;
    error = "TCP SMTP transport is POSIX-only in this build";
    return false;

#endif
}

bool TcpSmtpChannel::readLine(std::string& out, std::string& error) {
#if defined(__unix__) || defined(__APPLE__)
    if (fd_ < 0) {
        error = "socket not open";
        return false;
    }
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs_);
    while (true) {
        if (popLine(rxBuffer_, out)) return true;
        if (rxBuffer_.size() > static_cast<std::size_t>(kMaxLineBytes) * 8u) {
            error = "SMTP reply exceeded line budget";
            return false;
        }
        const auto remaining = std::chrono::duration_cast<std::chrono::milliseconds>(
                                   deadline - std::chrono::steady_clock::now()).count();
        if (remaining <= 0) {
            error = "SMTP read timed out";
            return false;
        }
        pollfd pfd{fd_, POLLIN, 0};
        const int ready = ::poll(&pfd, 1, static_cast<int>(remaining));
        if (ready == 0) {
            error = "SMTP read timed out";
            return false;
        }
        if (ready < 0) {
            error = std::string("poll failed: ") + std::strerror(errno);
            return false;
        }
        char chunk[1024];
        const ssize_t n = ::recv(fd_, chunk, sizeof(chunk), 0);
        if (n <= 0) {
            error = (n == 0) ? "SMTP server closed the connection" : std::string("recv failed: ") + std::strerror(errno);
            return false;
        }
        rxBuffer_.append(chunk, static_cast<std::size_t>(n));
    }
#else
    (void)out;
    error = "TCP SMTP transport is POSIX-only in this build";
    return false;

#endif
}

void TcpSmtpChannel::close() {
#if defined(__unix__) || defined(__APPLE__)
    if (fd_ >= 0) {
        ::shutdown(fd_, SHUT_RDWR);
        ::close(fd_);
        fd_ = -1;
    }
#endif
    rxBuffer_.clear();
}

// ============================================================================
// OpenSslCliChannel -- TLS hosted by the `openssl s_client` executable
// ============================================================================
std::string OpenSslCliChannel::opensslPath() {
#if defined(__unix__) || defined(__APPLE__)
    const char* pathEnv = std::getenv("PATH");
    if (pathEnv == nullptr) return {};
    std::string paths(pathEnv);
    std::size_t start = 0;
    while (start <= paths.size()) {
        const std::size_t end = paths.find(':', start);
        const std::string dir = paths.substr(start, (end == std::string::npos) ? std::string::npos : end - start);
        if (!dir.empty()) {
            const std::string candidate = dir + "/openssl";
            if (::access(candidate.c_str(), X_OK) == 0) return candidate;
        }
        if (end == std::string::npos) break;
        start = end + 1;
    }
#endif
    return {};
}

bool OpenSslCliChannel::available() { return !opensslPath().empty(); }

OpenSslCliChannel::OpenSslCliChannel(std::string host, int port, SmtpSecurity security,
                                     std::string caFile, int timeoutMs)
    : host_(std::move(host)), port_(port), security_(security), caFile_(std::move(caFile)),
      timeoutMs_(std::max(500, timeoutMs)) {
    ignoreSigPipeOnce();
}

OpenSslCliChannel::~OpenSslCliChannel() { close(); }

bool OpenSslCliChannel::open(std::string& error) {
#if defined(__unix__) || defined(__APPLE__)
    const std::string cli = opensslPath();
    if (cli.empty()) {
        error = "no `openssl` executable on PATH; TLS submission unavailable";
        return false;
    }
    if (security_ == SmtpSecurity::Plaintext) {
        error = "OpenSslCliChannel cannot serve plaintext mode";
        return false;
    }

    int toChildPipe[2]{-1, -1};
    int fromChildPipe[2]{-1, -1};
    if (::pipe(toChildPipe) != 0) {
        error = std::string("pipe() failed: ") + std::strerror(errno);
        return false;
    }
    if (::pipe(fromChildPipe) != 0) {
        ::close(toChildPipe[0]);
        ::close(toChildPipe[1]);
        error = std::string("pipe() failed: ") + std::strerror(errno);
        return false;
    }

    const std::string endpoint = host_ + ":" + std::to_string(port_);
    std::vector<std::string> argv{
        cli, "s_client", "-quiet", "-connect", endpoint, "-servername", host_,
    };
    if (security_ == SmtpSecurity::StartTls) {
        argv.insert(argv.end(), {"-starttls", "smtp"});
    }
    if (!caFile_.empty()) {
        argv.insert(argv.end(), {"-CAfile", caFile_, "-verify_return_error"});
    }

    const pid_t pid = ::fork();
    if (pid < 0) {
        ::close(toChildPipe[0]);
        ::close(toChildPipe[1]);
        ::close(fromChildPipe[0]);
        ::close(fromChildPipe[1]);
        error = std::string("fork() failed: ") + std::strerror(errno);
        return false;
    }
    if (pid == 0) {
        ::dup2(toChildPipe[0], STDIN_FILENO);
        ::dup2(fromChildPipe[1], STDOUT_FILENO);
        const int devNull = ::open("/dev/null", O_WRONLY);
        if (devNull >= 0) {
            ::dup2(devNull, STDERR_FILENO);
            ::close(devNull);
        }
        ::close(toChildPipe[0]);
        ::close(toChildPipe[1]);
        ::close(fromChildPipe[0]);
        ::close(fromChildPipe[1]);
        std::vector<char*> raw;
        raw.reserve(argv.size() + 1);
        for (auto& arg : argv) raw.push_back(const_cast<char*>(arg.c_str()));
        raw.push_back(nullptr);
        ::execv(cli.c_str(), raw.data());
        ::_exit(127);
    }

    ::close(toChildPipe[0]);
    ::close(fromChildPipe[1]);
    childPid_ = pid;
    toChild_ = toChildPipe[1];
    fromChild_ = fromChildPipe[0];
    return true;
#else
    (void)error;
    error = "TLS SMTP transport requires a POSIX host with the openssl CLI";
    return false;
#endif
}

bool OpenSslCliChannel::writeLine(const std::string& line, std::string& error) {
#if defined(__unix__) || defined(__APPLE__)
    if (toChild_ < 0) {
        error = "TLS channel not open";
        return false;
    }
    std::string payload = line;
    payload += "\r\n";
    std::size_t sent = 0;
    while (sent < payload.size()) {
        const ssize_t n = ::write(toChild_, payload.data() + sent, payload.size() - sent);
        if (n <= 0) {
            error = std::string("TLS write failed: ") + std::strerror(errno);
            return false;
        }
        sent += static_cast<std::size_t>(n);
    }
    return true;
#else
    (void)line;
    error = "TLS SMTP transport requires POSIX";
    return false;

#endif
}

bool OpenSslCliChannel::readLine(std::string& out, std::string& error) {
#if defined(__unix__) || defined(__APPLE__)
    if (fromChild_ < 0) {
        error = "TLS channel not open";
        return false;
    }
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs_);
    while (true) {
        if (popLine(rxBuffer_, out)) return true;
        const auto remaining = std::chrono::duration_cast<std::chrono::milliseconds>(
                                   deadline - std::chrono::steady_clock::now()).count();
        if (remaining <= 0) {
            error = "TLS read timed out (handshake or server stall)";
            return false;
        }
        pollfd pfd{fromChild_, POLLIN, 0};
        const int ready = ::poll(&pfd, 1, static_cast<int>(remaining));
        if (ready == 0) {
            error = "TLS read timed out (handshake or server stall)";
            return false;
        }
        if (ready < 0) {
            error = std::string("poll failed: ") + std::strerror(errno);
            return false;
        }
        char chunk[1024];
        const ssize_t n = ::read(fromChild_, chunk, sizeof(chunk));
        if (n <= 0) {
            error = "TLS peer closed the channel (openssl s_client exited)";
            return false;
        }
        rxBuffer_.append(chunk, static_cast<std::size_t>(n));
    }
#else
    (void)out;
    error = "TLS SMTP transport requires POSIX";
    return false;

#endif
}

void OpenSslCliChannel::close() {
#if defined(__unix__) || defined(__APPLE__)
    if (toChild_ >= 0) {
        ::close(toChild_); // EOF tells s_client to tear the session down
        toChild_ = -1;
    }
    if (fromChild_ >= 0) {
        ::close(fromChild_);
        fromChild_ = -1;
    }
    if (childPid_ > 0) {
        int status = 0;
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(500);
        bool reaped = false;
        while (std::chrono::steady_clock::now() < deadline) {
            const pid_t r = ::waitpid(childPid_, &status, WNOHANG);
            if (r == childPid_ || r < 0) {
                reaped = true;
                break;
            }
            ::usleep(10 * 1000);
        }
        if (!reaped) {
            ::kill(childPid_, SIGKILL);
            ::waitpid(childPid_, &status, 0);
        }
        childPid_ = -1;
    }
#endif
    rxBuffer_.clear();
}

// ============================================================================
// SmtpSession
// ============================================================================
SmtpSession::SmtpSession(ISmtpChannel& channel, SmtpCredentials credentials)
    : channel_(channel), creds_(std::move(credentials)) {}

std::string SmtpSession::encodeDataPayload(const std::string& body) {
    std::string normalised;
    normalised.reserve(body.size() + 32);
    for (std::size_t i = 0; i < body.size(); ++i) {
        const char c = body[i];
        if (c == '\n') {
            if (i == 0 || body[i - 1] != '\r') normalised += "\r\n";
            else normalised += '\n'; // caller already wrote CRLF
        } else if (c == '\r') {
            if (i + 1 < body.size() && body[i + 1] == '\n') normalised += '\r';
            else normalised += "\r\n";
        } else {
            normalised.push_back(c);
        }
    }
    while (!normalised.empty() && (normalised.back() == '\n' || normalised.back() == '\r')) {
        normalised.pop_back();
    }

    std::string stuffed;
    std::size_t start = 0;
    while (true) {
        const std::size_t end = normalised.find("\r\n", start);
        std::string line = (end == std::string::npos) ? normalised.substr(start)
                                                     : normalised.substr(start, end - start);
        if (!line.empty() && line.front() == '.') line.insert(line.begin(), '.'); // RFC 5321 4.5.2
        stuffed += line;
        stuffed += "\r\n";
        if (end == std::string::npos) break;
        start = end + 2;
    }
    if (stuffed.empty()) stuffed = "\r\n";
    return stuffed;
}

bool SmtpSession::readReply(int& code, std::string& line, std::string& error) {
    code = 0;
    std::string lastLine;
    while (true) {
        std::string current;
        if (!channel_.readLine(current, error)) return false;
        report_.transcript.push_back("< " + current);
        lastLine = current;
        if (current.size() < 4) {
            error = "malformed SMTP reply: " + current;
            return false;
        }
        const bool multiline = (current[3] == '-');
        code = std::atoi(current.substr(0, 3).c_str());
        if (!multiline) break;
    }
    line = lastLine;
    report_.lastReplyCode = code;
    report_.lastReplyLine = trimCopy(lastLine);
    return true;
}

bool SmtpSession::command(const std::string& line, const char* redactedLabel, int expectedCode,
                          int& code, std::string& error) {
    if (!channel_.writeLine(line, error)) return false;
    report_.transcript.push_back("> " + (redactedLabel != nullptr ? std::string(redactedLabel) : line));
    std::string replyLine;
    if (!readReply(code, replyLine, error)) return false;
    if (expectedCode > 0 && code != expectedCode) {
        error = "unexpected SMTP reply " + std::to_string(code) + " (expected " +
                std::to_string(expectedCode) + ")";
        return false;
    }
    return true;
}

SmtpDeliveryReport SmtpSession::deliver(const SmtpMessage& message) {
    report_ = SmtpDeliveryReport{};
    report_.transportLabel = channel_.label() + " / " + smtpSecurityName(creds_.security);

    std::string error;
    int code = 0;

    if (!channel_.open(error)) {
        report_.error = error;
        return report_;
    }

    auto fail = [&]() {
        report_.sent = false;
        report_.error = error;
        channel_.close();
        return report_;
    };

    // 1. Greeting
    std::string greeting;
    if (!readReply(code, greeting, error)) return fail();
    if (code != 220) {
        error = "server did not greet with 220";
        return fail();
    }

    // 2. EHLO
    if (!command("EHLO " + creds_.heloDomain, nullptr, 250, code, error)) return fail();

    // 3. AUTH (optional)
    if (!creds_.username.empty()) {
        const std::string plain = std::string("\0", 1) + creds_.username + std::string("\0", 1) + creds_.password;
        const std::string payload = smtpBase64Encode(plain);
        if (!command("AUTH PLAIN " + payload, "AUTH PLAIN <redacted>", 0, code, error)) return fail();
        if (code != 235 && code != 503) {
            // Some relays only expose AUTH LOGIN.
            if (!command("AUTH LOGIN", nullptr, 334, code, error)) return fail();
            if (!command(smtpBase64Encode(creds_.username), "base64(username)", 334, code, error)) return fail();
            if (!command(smtpBase64Encode(creds_.password), "base64(password)", 235, code, error)) return fail();
        }
    }

    // 4. Envelope
    const std::string fromAddrArg = "<" + creds_.fromAddress + ">";
    if (!command("MAIL FROM:" + fromAddrArg, nullptr, 250, code, error)) return fail();
    if (!command("RCPT TO:<" + message.to + ">", nullptr, 0, code, error)) return fail();
    if (code != 250 && code != 251) {
        error = "recipient rejected with " + std::to_string(code);
        return fail();
    }

    // 5. DATA
    if (!command("DATA", nullptr, 354, code, error)) return fail();
    const std::string headerSubject = trimCopy(message.subject);
    if (!channel_.writeLine("Subject: " + headerSubject, error)) return fail();
    report_.transcript.push_back("> Subject: " + headerSubject);
    const std::string payload = encodeDataPayload(message.body);
    std::size_t start = 0;
    while (start < payload.size()) {
        const std::size_t end = payload.find("\r\n", start);
        const std::string line = payload.substr(start, (end == std::string::npos) ? std::string::npos : end - start);
        if (!channel_.writeLine(line, error)) return fail();
        if (end == std::string::npos) break;
        start = end + 2;
    }
    report_.transcript.push_back("> <" + std::to_string(payload.size()) + " bytes of data>");
    if (!channel_.writeLine(".", error)) return fail();
    std::string acceptLine;
    if (!readReply(code, acceptLine, error)) return fail();
    if (code != 250) {
        error = "message data rejected with " + std::to_string(code);
        return fail();
    }
    report_.sent = true;
    const int acceptanceCode = code;
    const std::string acceptanceLine = report_.lastReplyLine;

    // 6. QUIT -- a failure here does not invalidate the accepted message, and the
    //    report keeps the acceptance reply rather than the goodbye.
    std::string quitError;
    int quitCode = 0;
    (void)command("QUIT", nullptr, 0, quitCode, quitError);
    channel_.close();
    report_.lastReplyCode = acceptanceCode;
    report_.lastReplyLine = acceptanceLine;
    return report_;
}

std::unique_ptr<ISmtpChannel> makeSmtpChannel(const SmtpCredentials& creds) {
    if (creds.security == SmtpSecurity::Plaintext) {
        return std::make_unique<TcpSmtpChannel>(creds.host, creds.port, creds.timeoutMs);
    }
    return std::make_unique<OpenSslCliChannel>(creds.host, creds.port, creds.security, creds.caFile,
                                               creds.timeoutMs);
}

SmtpDeliveryReport sendSmtpMessage(const SmtpCredentials& creds, const SmtpMessage& message) {
    auto channel = makeSmtpChannel(creds);
    SmtpSession session(*channel, creds);
    return session.deliver(message);
}

} // namespace sakura
