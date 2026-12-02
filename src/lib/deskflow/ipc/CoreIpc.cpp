/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Synergy App Ltd
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "CoreIpc.h"

#include "CoreIpcServer.h"

#include <QMetaEnum>

#include <atomic>

void ipcSendToClient(const QString &command, const QString &args)
{
  // Queued because callers may not be on the main thread,
  // and QLocalSocket can only be written to from its owning thread.
  auto &server = deskflow::core::ipc::CoreIpcServer::instance();
  QMetaObject::invokeMethod(
      &server, [command, args] { deskflow::core::ipc::CoreIpcServer::instance().broadcastCommand(command, args); },
      Qt::QueuedConnection
  );
}

void ipcSendConnectionState(deskflow::core::ConnectionState state)
{
  const auto metaEnum = QMetaEnum::fromType<deskflow::core::ConnectionState>();
  ipcSendToClient(QStringLiteral("connectionState"), metaEnum.valueToKey(static_cast<int>(state)));
}

uint64_t ipcNextClipboardTransferId()
{
  static std::atomic_uint64_t nextId{1};
  return nextId.fetch_add(1, std::memory_order_relaxed);
}

void ipcSendClipboardTransfer(uint64_t id, ClipboardTransferState state, uint64_t bytes, uint64_t total)
{
  auto *server = deskflow::core::ipc::CoreIpcServer::instanceIfRunning();
  if (!server) {
    return;
  }

  // The local socket can span user accounts. Send status and counts only, without clipboard data or paths.
  const auto args = QStringLiteral("%1,%2,%3,%4").arg(id).arg(static_cast<int>(state)).arg(bytes).arg(total);
  QMetaObject::invokeMethod(
      server, [server, args] { server->broadcastCommand(QStringLiteral("clipboardTransfer"), args, false); },
      Qt::QueuedConnection
  );
}
