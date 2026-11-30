// SakuraEngine -- real SMTP submission with TLS for crash-report delivery.
//
// Why this file exists
// --------------------
// v0.8.x shipped a "best effort" crash mailer: it wrote an RFC-5322 `.eml`, built a
// `mailto:` URI, and at most opened a plaintext socket long enough to say `EHLO`.
// No submission ever happened. v0.9.0 replaces that with an actual SMTP dialogue
// (EHLO -> AUTH -> MAIL FROM -> RCPT TO -> DATA -> QUIT) executed over a TLS channel.
//
// TLS without a dev-time OpenSSL
// -----------------------------
// The build image has `libssl.so.3` and the `openssl` CLI but no `include/openssl`
// headers and no `pkg-config`, so `<openssl/ssl.h>` cannot be compiled here. Rather
// than ship a line-by-line TLS 1.3 stack, the channel runs the system `openssl`
// binary (`s_client`) as a child process and speaks SMTP over its stdin/stdout.
// That is genuine TLS -- the handshake, record layer, certificate chain and
// encryption are all OpenSSL's -- just hosted out of process.
//
//   implicit TLS (port 465):  openssl s_client -quiet -connect host:port -servername host
//   STARTTLS     (port 587):  openssl s_client -quiet -starttls smtp -connect host:port
//
// Consequences, documented rather than hidden:
//   * delivery requires an `openssl` executable on PATH (checked up front);
//   * certificate verification is off unless `caFile` is set (s_client's default),
//     so a `strictCertificateCheck` flag exists to make that explicit in the report;
//   * on platforms without the CLI the caller falls back to the `.eml` outbox.
//
// The SMTP state machine is channel-agnostic (`ISmtpChannel`), so tests drive the
// exact same dialogue over a scripted channel and over a live in-process server.

#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace sakura {

enum class SmtpSecurity : std::uint8_t {
    ImplicitTls = 0, // connect, TLS immediately (SMTPS, usually port 465)
    StartTls = 1,    // EHLO/STARTTLS upgrade (submission, usually port 587)
    Plaintext = 2,   // no TLS at all: test harnesses and a trusted local relay only
};

const char* smtpSecurityName(SmtpSecurity security) noexcept;

struct SmtpCredentials {
    std::string host = "smtp.sakuraengine.dev";
    int port = 587;
    SmtpSecurity security = SmtpSecurity::StartTls;
    std::string username{};          // empty => no AUTH is attempted
    std::string password{};
    std::string fromAddress = "noreply@sakuraengine.dev";
    std::string heloDomain = "sakuraengine.local";
    std::string caFile{};            // optional: verified chain when set
    int timeoutMs = 5000;
};

struct SmtpMessage {
    std::string to{};
    std::string subject{};
    std::string body{};
};

// Result of a submission attempt. `transcript` keeps the literal dialogue
// (password redacted) so a report can be audited after the fact.
struct SmtpDeliveryReport {
    bool sent = false;
    int lastReplyCode = 0;
    std::string lastReplyLine{};
    std::string error{};
    std::string transportLabel = "SMTP-TLS";
    std::vector<std::string> transcript{};
};

// Duplex line-oriented byte channel. Implementations own their timeout policy.
class ISmtpChannel {
public:
    virtual ~ISmtpChannel() = default;
    virtual bool open(std::string& error) = 0;
    virtual bool writeLine(const std::string& line, std::string& error) = 0;
    virtual bool readLine(std::string& out, std::string& error) = 0;
    virtual void close() = 0;
    virtual std::string label() const { return "plaintext"; }
};

// POSIX TCP channel. Used for Plaintext mode and as the base of the TLS channel's
// reachability probe.
class TcpSmtpChannel final : public ISmtpChannel {
public:
    TcpSmtpChannel(std::string host, int port, int timeoutMs = 5000);
    ~TcpSmtpChannel() override;
    bool open(std::string& error) override;
    bool writeLine(const std::string& line, std::string& error) override;
    bool readLine(std::string& out, std::string& error) override;
    void close() override;
    std::string label() const override { return "TCP-Plaintext"; }

private:
    std::string host_;
    int port_ = 0;
    int timeoutMs_ = 5000;
    int fd_ = -1;
    std::string rxBuffer_;
};

// TLS channel hosted by the system `openssl s_client` executable.
class OpenSslCliChannel final : public ISmtpChannel {
public:
    OpenSslCliChannel(std::string host, int port, SmtpSecurity security, std::string caFile,
                      int timeoutMs = 5000);
    ~OpenSslCliChannel() override;
    bool open(std::string& error) override;
    bool writeLine(const std::string& line, std::string& error) override;
    bool readLine(std::string& out, std::string& error) override;
    void close() override;
    std::string label() const override { return "SMTP-TLS(openssl-s_client)"; }

    // True when an `openssl` executable is on PATH.
    static bool available();
    // Absolute path resolved from PATH, or empty.
    static std::string opensslPath();

private:
    std::string host_;
    int port_ = 0;
    SmtpSecurity security_ = SmtpSecurity::ImplicitTls;
    std::string caFile_;
    int timeoutMs_ = 5000;
    int childPid_ = -1;
    int toChild_ = -1;
    int fromChild_ = -1;
    std::string rxBuffer_;
};

// Channel-agnostic SMTP dialogue. Owns the state machine, not the transport.
class SmtpSession {
public:
    SmtpSession(ISmtpChannel& channel, SmtpCredentials credentials);

    // Runs the full dialogue. Returns a report; `report.sent` is only true when the
    // server accepted the DATA payload (250 after the terminating dot) and QUIT was sent.
    SmtpDeliveryReport deliver(const SmtpMessage& message);

    // Dot-stuffing + CRLF normalisation + guaranteed trailing terminator, per RFC 5321 4.5.2.
    static std::string encodeDataPayload(const std::string& body);

private:
    bool readReply(int& code, std::string& line, std::string& error);
    bool command(const std::string& line, const char* redactedLabel, int expectedCode,
                 int& code, std::string& error);

    ISmtpChannel& channel_;
    SmtpCredentials creds_;
    SmtpDeliveryReport report_{};
};

// Base64 (AUTH PLAIN / AUTH LOGIN payloads). Exposed for tests.
std::string smtpBase64Encode(const std::string& raw);

// Builds the correct channel for the requested security mode.
std::unique_ptr<ISmtpChannel> makeSmtpChannel(const SmtpCredentials& creds);

// End-to-end convenience: builds a channel, runs the session, always closes.
SmtpDeliveryReport sendSmtpMessage(const SmtpCredentials& creds, const SmtpMessage& message);

} // namespace sakura
