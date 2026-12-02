/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Synergy App Ltd
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

#include "common/Enums.h"

#include <QString>

#include <cstdint>

enum class ClipboardTransferState
{
  Started,
  Progress,
  Completed,
  Oversize,
  Failed,
  Cancelled,
  Interrupted,
  Superseded
};

void ipcSendToClient(const QString &command, const QString &args = "");
void ipcSendConnectionState(deskflow::core::ConnectionState state);
uint64_t ipcNextClipboardTransferId();
void ipcSendClipboardTransfer(uint64_t id, ClipboardTransferState state, uint64_t bytes = 0, uint64_t total = 0);
