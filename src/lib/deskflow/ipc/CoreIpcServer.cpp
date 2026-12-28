/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2025-2026 Synergy App Ltd
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "CoreIpcServer.h"

#include "base/Log.h"
#include "common/Constants.h"
#include "common/PhoneEdgeLink.h"

#include <QLocalSocket>

namespace deskflow::core::ipc {

static CoreIpcServer *s_instance = nullptr;

CoreIpcServer::CoreIpcServer(QObject *parent) : IpcServer(parent, kCoreIpcName, QStringLiteral("core"))
{
  assert(s_instance == nullptr);
  s_instance = this;
}

CoreIpcServer &CoreIpcServer::instance()
{
  assert(s_instance != nullptr);
  return *s_instance;
}

void CoreIpcServer::processCommand(QLocalSocket *clientSocket, const QString &command, const QStringList &parts)
{
  if (command == QStringLiteral("stop")) {
    LOG_DEBUG("core ipc server got stop message");
    writeToClientSocket(clientSocket, QStringLiteral("ok"));
    broadcastCommand(QStringLiteral("bye"));
    Q_EMIT stopProcessRequested();
    return;
  }
  if (command == QStringLiteral("phoneEdges")) {
    const auto payload = parts.size() >= 2 ? parts.mid(1).join(QLatin1Char('=')) : QString();
    deskflow::PhoneEdgeHub::instance().setEdges(deskflow::decodePhoneEdges(payload));
    writeToClientSocket(clientSocket, QStringLiteral("ok"));
    return;
  }
  if (command == QStringLiteral("phoneLayout")) {
    const auto payload = parts.size() >= 2 ? parts.mid(1).join(QLatin1Char('=')) : QString();
    deskflow::PhoneEdgeHub::instance().setPhones(deskflow::decodePhoneLayout(payload));
    writeToClientSocket(clientSocket, QStringLiteral("ok"));
    return;
  }
  if (command == QStringLiteral("phoneSwitch")) {
    const auto payload = parts.size() >= 2 ? parts.mid(1).join(QLatin1Char('=')) : QString();
    QString phoneId;
    int x = 0;
    int y = 0;
    if (deskflow::decodePhonePass(payload, phoneId, x, y)) {
      deskflow::PhoneEdgeHub::instance().notifyPass(x, y);
    }
    writeToClientSocket(clientSocket, QStringLiteral("ok"));
    return;
  }
  LOG_WARN("core ipc server got unknown command: %s", command.toUtf8().constData());
}

} // namespace deskflow::core::ipc
