// SPDX-License-Identifier: MIT
#include "prism/session/ssh.hpp"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSaveFile>

#include <algorithm>

namespace prism::session {

namespace {

constexpr qint64 kMaxFileBytes = 1024 * 1024;
constexpr QFileDevice::Permissions kOwnerOnly = QFileDevice::ReadOwner | QFileDevice::WriteOwner;

// Host and user names reach ProxyCommand and similar lines in the user's ssh
// config, which a shell interprets, and argv, where a leading "-" is an option.
// So both are restricted to characters that are inert in either place.
bool valid_host(const QString& host) {
  static const QRegularExpression name(QStringLiteral(R"(\A[A-Za-z0-9_][A-Za-z0-9._-]{0,252}\z)"));
  static const QRegularExpression ipv6(QStringLiteral(
      R"(\A(?=[^%]*:[^%]*:)[0-9A-Fa-f:][0-9A-Fa-f:.]{1,45}(%[A-Za-z0-9._-]{1,32})?\z)"));
  return name.match(host).hasMatch() || ipv6.match(host).hasMatch();
}

bool valid_user(const QString& user) {
  static const QRegularExpression re(QStringLiteral(R"(\A[A-Za-z0-9_][A-Za-z0-9._@-]{0,63}\z)"));
  return re.match(user).hasMatch();
}

bool valid_hop(const QString& hop) {
  static const QRegularExpression re(QStringLiteral(
      R"(\A(?:(?<user>[^\[\]]*)@)?(?:\[(?<v6>[^\]]*)\]|(?<host>[^@:\[\]]*))(?::(?<port>\d{1,5}))?\z)"));
  const QRegularExpressionMatch m = re.match(hop);
  if (!m.hasMatch()) return false;
  if (m.hasCaptured(u"user") && !valid_user(m.captured(u"user"))) return false;
  if (m.hasCaptured(u"port")) {
    const int port = m.captured(u"port").toInt();
    if (port < 1 || port > 65535) return false;
  }
  return valid_host(m.hasCaptured(u"v6") ? m.captured(u"v6") : m.captured(u"host"));
}

bool has_control_chars(const QString& text) {
  return std::any_of(text.begin(), text.end(), [](QChar c) { return !c.isPrint(); });
}

QString expand_home(const QString& path) {
  return path.startsWith(QLatin1String("~/")) ? QDir::homePath() + path.mid(1) : path;
}

void collect_hosts(const QString& file_path, const QString& ssh_dir, int depth, int& budget,
                   QStringList& out) {
  if (depth > 4 || --budget < 0) return;
  const QFileInfo info(file_path);
  if (!info.isFile() || info.size() > kMaxFileBytes) return;
  QFile file(file_path);
  if (!file.open(QIODevice::ReadOnly)) return;
  static const QRegularExpression separator(QStringLiteral(R"([\s=]+)"));
  while (!file.atEnd()) {
    const QString line = QString::fromUtf8(file.readLine()).trimmed();
    if (line.isEmpty() || line.startsWith(u'#')) continue;
    QStringList words = line.split(separator, Qt::SkipEmptyParts);
    if (words.isEmpty()) continue;
    const QString keyword = words.takeFirst().toLower();
    for (QString word : words) {
      if (word.startsWith(u'#')) break;
      word.remove(u'"');
      if (keyword == QLatin1String("host")) {
        // Wildcard and negated patterns are not hosts one can connect to.
        if (valid_host(word) && !out.contains(word)) out.push_back(word);
      } else if (keyword == QLatin1String("include")) {
        QString pattern = expand_home(word);
        if (QDir::isRelativePath(pattern)) pattern = ssh_dir + u'/' + pattern;
        const QFileInfo target(pattern);
        const QDir dir(target.path());
        for (const QString& name :
             dir.entryList({target.fileName()}, QDir::Files | QDir::Hidden, QDir::Name)) {
          collect_hosts(dir.filePath(name), ssh_dir, depth + 1, budget, out);
        }
      }
    }
  }
}

}  // namespace

QString SshProfile::target() const {
  QString out = user.isEmpty() ? host : user + u'@' + host;
  if (port > 0) {
    if (host.contains(u':')) out = (user.isEmpty() ? QString() : user + u'@') + u'[' + host + u']';
    out += u':' + QString::number(port);
  }
  return out;
}

QString ssh_validate(const SshProfile& p) {
  if (p.name.size() > 64 || has_control_chars(p.name)) {
    return QStringLiteral("The name must be at most 64 printable characters.");
  }
  if (p.host.isEmpty()) return QStringLiteral("Enter a host name or address.");
  if (!valid_host(p.host)) {
    return QStringLiteral(
        "The host must be a plain host name or IP address. Put the user and port in their own "
        "fields.");
  }
  if (!p.user.isEmpty() && !valid_user(p.user)) {
    return QStringLiteral(
        "The user name has characters that are not allowed. Do not enter passwords here; ssh "
        "asks for them when it connects.");
  }
  if (p.port < 0 || p.port > 65535) return QStringLiteral("The port must be between 1 and 65535.");
  if (!p.identity.isEmpty()) {
    // ssh expands % tokens and ${VARIABLES} in identity paths.
    if (p.identity.size() > 4096 || has_control_chars(p.identity) || p.identity.contains(u'%') ||
        p.identity.contains(u'$') || p.identity.contains(QLatin1String("PRIVATE KEY")) ||
        !(p.identity.startsWith(u'/') || p.identity.startsWith(QLatin1String("~/")))) {
      return QStringLiteral(
          "The key must be the path of a key file, starting with / or ~/ and without % or $.");
    }
  }
  if (!p.jump.isEmpty()) {
    const QStringList hops = p.jump.split(u',');
    if (hops.size() > 8 || !std::all_of(hops.begin(), hops.end(), valid_hop)) {
      return QStringLiteral(
          "Jump hosts must look like user@host:port, separated by commas, without passwords.");
    }
  }
  return {};
}

QStringList ssh_arguments(const SshProfile& p) {
  QStringList args;
  if (!p.from_config) {
    // Stated explicitly so that what the dialog shows is what happens.
    args << (p.forward_agent ? QStringLiteral("-A") : QStringLiteral("-a"));
    if (p.port > 0) args << QStringLiteral("-p") << QString::number(p.port);
    if (!p.user.isEmpty()) args << QStringLiteral("-l") << p.user;
    if (!p.identity.isEmpty()) {
      // Offer only this key, not every key the agent holds.
      args << QStringLiteral("-i") << expand_home(p.identity) << QStringLiteral("-o")
           << QStringLiteral("IdentitiesOnly=yes");
    }
    if (!p.jump.isEmpty()) args << QStringLiteral("-J") << p.jump;
  }
  // Host key checking is deliberately left to ssh and the user's config.
  args << QStringLiteral("--") << p.host;
  return args;
}

QString find_ssh() {
  const QStringList dirs = QString::fromLocal8Bit(qgetenv("PATH")).split(u':', Qt::SkipEmptyParts);
  for (const QString& dir : dirs) {
    if (QDir::isRelativePath(dir)) continue;  // never run an ssh from the current directory
    const QFileInfo info(dir + QStringLiteral("/ssh"));
    if (info.isFile() && info.isExecutable()) return info.absoluteFilePath();
  }
  return {};
}

pty::Profile ssh_launch(const SshProfile& profile, const QString& ssh_path) {
  pty::Profile out;
  out.shell = ssh_path.toStdString();
  for (const QString& arg : ssh_arguments(profile)) out.args.push_back(arg.toStdString());
  out.cwd = QDir::homePath().toStdString();
  return out;
}

std::optional<std::vector<SshProfile>> load_ssh_profiles(const QString& path, QString* error) {
  auto fail = [&](const QString& why) -> std::optional<std::vector<SshProfile>> {
    if (error != nullptr) *error = why;
    return std::nullopt;
  };
  QFile file(path);
  if (!file.exists()) return std::vector<SshProfile>{};
  if (file.size() > kMaxFileBytes || !file.open(QIODevice::ReadOnly)) {
    return fail(QStringLiteral("Cannot read %1").arg(path));
  }
  // Repair a file that was copied or restored with a permissive mode.
  if ((file.permissions() & (QFileDevice::ReadGroup | QFileDevice::WriteGroup |
                             QFileDevice::ReadOther | QFileDevice::WriteOther)) != 0) {
    (void)file.setPermissions(kOwnerOnly);
  }
  const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
  const QJsonValue list = doc.object().value(QLatin1String("connections"));
  if (!list.isArray()) return fail(QStringLiteral("%1 is damaged; fix or remove it").arg(path));
  std::vector<SshProfile> out;
  for (const QJsonValue& value : list.toArray()) {
    const QJsonObject o = value.toObject();
    SshProfile p;
    p.name = o.value(QLatin1String("name")).toString();
    p.host = o.value(QLatin1String("host")).toString();
    p.user = o.value(QLatin1String("user")).toString();
    p.port = o.value(QLatin1String("port")).toInt();
    p.identity = o.value(QLatin1String("identity")).toString();
    p.jump = o.value(QLatin1String("jump")).toString();
    p.forward_agent = o.value(QLatin1String("forwardAgent")).toBool(false);
    p.remote_clipboard = o.value(QLatin1String("remoteClipboard")).toBool(false);
    if (!p.name.isEmpty()) out.push_back(std::move(p));
  }
  return out;
}

bool save_ssh_profiles(const QString& path, const std::vector<SshProfile>& profiles,
                       QString* error) {
  QJsonArray list;
  for (const SshProfile& p : profiles) {
    list.append(QJsonObject{{QStringLiteral("name"), p.name},
                            {QStringLiteral("host"), p.host},
                            {QStringLiteral("user"), p.user},
                            {QStringLiteral("port"), p.port},
                            {QStringLiteral("identity"), p.identity},
                            {QStringLiteral("jump"), p.jump},
                            {QStringLiteral("forwardAgent"), p.forward_agent},
                            {QStringLiteral("remoteClipboard"), p.remote_clipboard}});
  }
  const QByteArray bytes = QJsonDocument(QJsonObject{{QStringLiteral("version"), 1},
                                                     {QStringLiteral("connections"), list}})
                               .toJson();
  QDir().mkpath(QFileInfo(path).absolutePath());
  QSaveFile file(path);
  // Restrict the temporary file before anything is written to it.
  if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate) || !file.setPermissions(kOwnerOnly) ||
      file.write(bytes) != bytes.size() || !file.commit()) {
    if (error != nullptr) *error = QStringLiteral("Cannot write %1").arg(path);
    return false;
  }
  return true;
}

QStringList ssh_config_hosts(const QString& ssh_dir) {
  QStringList out;
  int budget = 64;
  collect_hosts(ssh_dir + QStringLiteral("/config"), ssh_dir, 0, budget, out);
  return out;
}

}  // namespace prism::session
