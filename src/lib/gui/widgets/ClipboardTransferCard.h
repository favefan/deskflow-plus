/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

#include "deskflow/ipc/CoreIpc.h"

#include <QElapsedTimer>
#include <QFrame>
#include <QHash>
#include <QTimer>

class QLabel;
class QProgressBar;

class ClipboardTransferCard : public QFrame
{
  Q_OBJECT

public:
  ClipboardTransferCard();

  void updateTransfer(uint64_t id, ClipboardTransferState state, uint64_t bytes, uint64_t total);
  void clearActiveTransfers();

private:
  struct Transfer
  {
    qint64 showAt;
    uint64_t bytes;
    uint64_t total;
  };

  void refresh();

  QLabel *m_status;
  QLabel *m_result;
  QProgressBar *m_progress;
  QElapsedTimer m_clock;
  QTimer m_refreshTimer;
  QHash<uint64_t, Transfer> m_transfers;
  qint64 m_resultUntil = 0;
};
