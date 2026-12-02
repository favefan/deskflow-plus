/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2013 - 2016, 2026 Synergy App Ltd
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "deskflow/StreamChunker.h"

#include "base/IEventQueue.h"
#include "deskflow/ProtocolTypes.h"
#include "deskflow/ProtocolUtil.h"
#include "deskflow/ipc/CoreIpc.h"
#include "io/IStream.h"

#include <algorithm>
#include <utility>

namespace {
constexpr size_t kChunkSize = 64 * 1024;
}

StreamChunker::StreamChunker(IEventQueue *events, deskflow::IStream *stream)
    : m_events(events), m_stream(stream), m_streamTarget(stream->getEventTarget())
{
  m_events->addHandler(EventTypes::StreamOutputFlushed, m_streamTarget, [this](const auto &) { sendNextChunk(); });
}

StreamChunker::~StreamChunker()
{
  m_events->removeHandler(EventTypes::StreamOutputFlushed, m_streamTarget);
}

void StreamChunker::sendClipboard(std::string data, ClipboardID id, uint32_t sequence)
{
  if (id >= kClipboardEnd) {
    return;
  }

  // Keep the most recent pending value per clipboard. Finish the active frame sequence before switching IDs.
  m_pending[id] = Transfer{std::move(data), sequence};
  if (!m_active) {
    sendNextChunk();
  }
}

void StreamChunker::cancelClipboard(ClipboardID id)
{
  if (id >= kClipboardEnd) {
    return;
  }
  m_pending[id].reset();
  if (m_active && m_activeId == id) {
    m_active.reset();
  }
}

void StreamChunker::sendNextChunk()
{
  // A flush notification can be queued while an input event writes more data to the stream.
  if (m_stream->hasPendingOutput()) {
    return;
  }

  if (!m_active) {
    const auto next = std::ranges::find_if(m_pending, [](const auto &transfer) { return transfer.has_value(); });
    if (next == m_pending.end()) {
      return;
    }
    m_activeId = static_cast<ClipboardID>(next - m_pending.begin());
    m_active = std::move(*next);
    next->reset();
    m_sent = 0;
    const auto size = std::to_string(m_active->data.size());
    ProtocolUtil::writef(m_stream, kMsgDClipboard, m_activeId, m_active->sequence, ChunkType::DataStart, &size);
    return;
  }

  if (m_sent < m_active->data.size()) {
    const auto chunk = m_active->data.substr(m_sent, kChunkSize);
    ProtocolUtil::writef(m_stream, kMsgDClipboard, m_activeId, m_active->sequence, ChunkType::DataChunk, &chunk);
    m_sent += chunk.size();
    return;
  }

  const std::string empty;
  ProtocolUtil::writef(m_stream, kMsgDClipboard, m_activeId, m_active->sequence, ChunkType::DataEnd, &empty);
  m_active.reset();
}

ClipboardReceiveProgress::~ClipboardReceiveProgress()
{
  if (m_id != 0) {
    ipcSendClipboardTransfer(m_id, ClipboardTransferState::Interrupted);
  }
}

void ClipboardReceiveProgress::supersede()
{
  if (m_id != 0) {
    ipcSendClipboardTransfer(m_id, ClipboardTransferState::Superseded);
    m_id = 0;
  }
  m_rejectedSize = 0;
}

void ClipboardReceiveProgress::report(TransferState state, size_t received, size_t total, size_t limit)
{
  constexpr auto updateInterval = std::chrono::milliseconds(100);
  const auto now = std::chrono::steady_clock::now();
  switch (state) {
  case TransferState::Started:
    supersede();
    m_id = ipcNextClipboardTransferId();
    m_nextUpdate = now + updateInterval;
    ipcSendClipboardTransfer(m_id, ClipboardTransferState::Started, 0, total);
    break;
  case TransferState::InProgress:
    if (m_id != 0 && now >= m_nextUpdate) {
      ipcSendClipboardTransfer(m_id, ClipboardTransferState::Progress, received, total);
      m_nextUpdate = now + updateInterval;
    }
    break;
  case TransferState::Finished:
    if (m_id != 0) {
      ipcSendClipboardTransfer(m_id, ClipboardTransferState::Completed, received, total);
      m_id = 0;
    }
    break;
  case TransferState::Oversize:
    if (total != 0 && m_rejectedSize == 0) {
      ipcSendClipboardTransfer(m_id != 0 ? m_id : ipcNextClipboardTransferId(), ClipboardTransferState::Oversize,
                               total, limit);
      m_id = 0;
    }
    m_rejectedSize = total;
    break;
  case TransferState::Error:
    ipcSendClipboardTransfer(m_id != 0 ? m_id : ipcNextClipboardTransferId(), ClipboardTransferState::Failed);
    m_id = 0;
    m_rejectedSize = 0;
    break;
  }
}
