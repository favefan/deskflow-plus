/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "ClipboardTransferCard.h"

#include <QCursor>
#include <QGuiApplication>
#include <QLabel>
#include <QLocale>
#include <QProgressBar>
#include <QScreen>
#include <QVBoxLayout>

#include <algorithm>
#include <limits>

namespace {
constexpr int s_showDelayMs = 500;
constexpr int s_successDurationMs = 1800;
constexpr int s_errorDurationMs = 6000;
constexpr int s_cardWidth = 320;
constexpr int s_screenMargin = 16;
} // namespace

ClipboardTransferCard::ClipboardTransferCard()
    : QFrame(
          nullptr, Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::WindowDoesNotAcceptFocus |
                       Qt::WindowTransparentForInput
      ),
      m_status{new QLabel(this)},
      m_result{new QLabel(this)},
      m_progress{new QProgressBar(this)}
{
  setAttribute(Qt::WA_ShowWithoutActivating);
  setAttribute(Qt::WA_QuitOnClose, false);
  setAutoFillBackground(true);
  setFrameShape(QFrame::StyledPanel);

  auto *title = new QLabel(tr("Deskflow clipboard"), this);
  auto titleFont = title->font();
  titleFont.setBold(true);
  title->setFont(titleFont);
  m_status->setWordWrap(true);
  m_result->setWordWrap(true);
  m_progress->setAccessibleName(tr("Clipboard transfer progress"));

  auto *layout = new QVBoxLayout(this);
  layout->addWidget(title);
  layout->addWidget(m_status);
  layout->addWidget(m_progress);
  layout->addWidget(m_result);

  m_clock.start();
  m_refreshTimer.setSingleShot(true);
  m_refreshTimer.setTimerType(Qt::PreciseTimer);
  connect(&m_refreshTimer, &QTimer::timeout, this, &ClipboardTransferCard::refresh);
}

void ClipboardTransferCard::updateTransfer(uint64_t id, ClipboardTransferState state, uint64_t bytes, uint64_t total)
{
  using enum ClipboardTransferState;
  const auto now = m_clock.elapsed();
  if (state == Started || state == Progress) {
    auto it = m_transfers.find(id);
    if (it == m_transfers.end()) {
      m_transfers.insert(id, {now + s_showDelayMs, bytes, total});
    } else {
      it->bytes = bytes;
      it->total = total;
    }
  } else {
    const auto it = m_transfers.constFind(id);
    const bool wasSlow = it != m_transfers.cend() && it->showAt <= now;
    m_transfers.remove(id);

    if (state == Oversize) {
      if (total > 0 && total <= static_cast<uint64_t>(std::numeric_limits<qint64>::max())) {
        const auto limit = QLocale().formattedDataSize(static_cast<qint64>(total));
        m_result->setText(tr("Clipboard content exceeds the %1 sharing limit.").arg(limit));
      } else {
        m_result->setText(tr("Clipboard content exceeds the sharing limit."));
      }
      m_resultUntil = now + s_errorDurationMs;
    } else if (state == Failed) {
      m_result->setText(tr("Could not synchronize the clipboard. Copy the content again to retry."));
      m_resultUntil = now + s_errorDurationMs;
    } else if (state == Interrupted && wasSlow) {
      m_result->setText(tr("The connection closed before clipboard synchronization completed."));
      m_resultUntil = now + s_errorDurationMs;
    } else if ((state == Completed || state == Cancelled) && wasSlow && m_resultUntil <= now) {
      m_result->setText(state == Completed ? tr("Clipboard data received.") : tr("Clipboard transfer cancelled."));
      m_resultUntil = now + s_successDurationMs;
    }
  }
  refresh();
}

void ClipboardTransferCard::clearActiveTransfers()
{
  const auto now = m_clock.elapsed();
  const bool wasSlow =
      std::any_of(m_transfers.cbegin(), m_transfers.cend(), [now](const auto &job) { return job.showAt <= now; });
  if (wasSlow && m_resultUntil <= now) {
    m_result->setText(tr("Clipboard transfer interrupted."));
    m_resultUntil = now + s_errorDurationMs;
  }
  m_transfers.clear();
  refresh();
}

void ClipboardTransferCard::refresh()
{
  const auto now = m_clock.elapsed();
  const bool showResult = m_resultUntil > now;
  auto nextUpdate = showResult ? m_resultUntil : std::numeric_limits<qint64>::max();
  const Transfer *current = nullptr;
  int visibleTransfers = 0;

  for (auto it = m_transfers.cbegin(); it != m_transfers.cend(); ++it) {
    if (it->showAt > now) {
      nextUpdate = std::min(nextUpdate, it->showAt);
      continue;
    }
    ++visibleTransfers;
    current = &it.value();
  }

  m_result->setVisible(showResult);
  m_progress->setVisible(current != nullptr);
  m_status->setVisible(current != nullptr);
  if (current) {
    if (visibleTransfers > 1) {
      m_status->setText(tr("Synchronizing clipboard (%1 transfers)...").arg(visibleTransfers));
    } else {
      m_status->setText(current->bytes == 0 ? tr("Waiting for clipboard data...") : tr("Synchronizing clipboard..."));
    }
    if (current->total == 0 || current->bytes == 0 || visibleTransfers > 1) {
      m_progress->setRange(0, 0);
    } else {
      const auto percent = 100.0 * static_cast<double>(std::min(current->bytes, current->total)) / current->total;
      m_progress->setRange(0, 100);
      m_progress->setValue(std::min(static_cast<int>(percent), 99));
    }
  }

  if (current || showResult) {
    auto *screen = QGuiApplication::screenAt(QCursor::pos());
    if (!screen) {
      screen = QGuiApplication::primaryScreen();
    }
    if (screen) {
      const auto area = screen->availableGeometry();
      setFixedWidth(std::max(1, std::min(s_cardWidth, area.width() - 2 * s_screenMargin)));
      adjustSize();
      move(area.right() - width() + 1 - s_screenMargin, area.bottom() - height() + 1 - s_screenMargin);
    }
    show();
  } else {
    hide();
  }

  if (nextUpdate != std::numeric_limits<qint64>::max()) {
    m_refreshTimer.start(static_cast<int>(nextUpdate - now));
  } else {
    m_refreshTimer.stop();
  }
}
