// SPDX-License-Identifier: MIT
#include "prism/app/crash.hpp"

#include <QDir>
#include <QFileInfo>

#include <csignal>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#if defined(__linux__) || defined(__APPLE__)
#include <execinfo.h>
#endif

namespace prism::app {

namespace {

char g_log_path[1024] = {0};
volatile std::sig_atomic_t g_in_handler = 0;

void write_all(int fd, const char* data, std::size_t size) {
  while (size > 0) {
    const ssize_t n = ::write(fd, data, size);
    if (n <= 0) break;
    data += n;
    size -= static_cast<std::size_t>(n);
  }
}

void write_str(int fd, const char* s) { write_all(fd, s, std::strlen(s)); }

const char* signal_name(int sig) {
  switch (sig) {
    case SIGSEGV: return "SIGSEGV";
    case SIGABRT: return "SIGABRT";
    case SIGBUS: return "SIGBUS";
    case SIGFPE: return "SIGFPE";
    case SIGILL: return "SIGILL";
    default: return "SIGNAL";
  }
}

void crash_handler(int sig, siginfo_t* info, void* /*ucontext*/) {
  if (g_in_handler != 0) {
    ::signal(sig, SIG_DFL);
    ::raise(sig);
    return;
  }
  g_in_handler = 1;

  int log_fd = -1;
  if (g_log_path[0] != 0) {
    log_fd = ::open(g_log_path, O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0600);
  }

  char header[512];
  const int pid = static_cast<int>(::getpid());
  const long long addr = static_cast<long long>(
      reinterpret_cast<unsigned long>(info != nullptr ? info->si_addr : nullptr));
  const std::time_t now = std::time(nullptr);
  const int n = std::snprintf(
      header, sizeof(header),
      "\nPrism crashed: signal %d (%s) pid %d addr 0x%llx time %lld\n", sig,
      signal_name(sig), pid, addr, static_cast<long long>(now));
  const std::size_t header_len =
      n > 0 ? static_cast<std::size_t>(n < static_cast<int>(sizeof(header)) ? n
                                                                            : sizeof(header) - 1)
            : 0;

  // Both stderr and the crash log get the header + backtrace.
  write_all(2, header, header_len);
  if (log_fd >= 0) write_all(log_fd, header, header_len);

#if defined(__linux__) || defined(__APPLE__)
  void* frames[48];
  const int count = ::backtrace(frames, 48);
  write_str(2, "Backtrace:\n");
  if (count > 0) ::backtrace_symbols_fd(frames, count, 2);
  if (log_fd >= 0) {
    write_str(log_fd, "Backtrace:\n");
    if (count > 0) ::backtrace_symbols_fd(frames, count, log_fd);
  }
#else
  write_str(2, "Backtrace: unavailable on this platform\n");
  if (log_fd >= 0) write_str(log_fd, "Backtrace: unavailable on this platform\n");
#endif
  write_str(2, "End of crash report\n");
  if (log_fd >= 0) {
    write_str(log_fd, "End of crash report\n");
    ::close(log_fd);
  }

  ::signal(sig, SIG_DFL);
  ::raise(sig);
}

}  // namespace

QString crash_log_path() {
  QString base = QString::fromLocal8Bit(qgetenv("XDG_STATE_HOME")).trimmed();
  if (base.isEmpty()) {
    QString home = QString::fromLocal8Bit(qgetenv("HOME")).trimmed();
    if (home.isEmpty()) home = QDir::homePath();
    base = home + QStringLiteral("/.local/state");
  }
  return base + QStringLiteral("/prism/crash.log");
}

void install_crash_handler(const QString& log_path) {
  const QString path = log_path.isEmpty() ? crash_log_path() : log_path;
  const QFileInfo info(path);
  QDir().mkpath(info.absolutePath());
  const QByteArray bytes = path.toLocal8Bit();
  std::memset(g_log_path, 0, sizeof(g_log_path));
  if (bytes.size() < static_cast<int>(sizeof(g_log_path))) {
    std::memcpy(g_log_path, bytes.constData(), static_cast<std::size_t>(bytes.size()));
  }

  struct sigaction sa {};
  sa.sa_sigaction = crash_handler;
  sa.sa_flags = SA_SIGINFO | SA_RESETHAND | SA_NODEFER;
  sigemptyset(&sa.sa_mask);
  for (int sig : {SIGSEGV, SIGABRT, SIGBUS, SIGFPE, SIGILL}) {
    ::sigaction(sig, &sa, nullptr);
  }
}

}  // namespace prism::app
