/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2013 - 2016 Synergy App Ltd
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

#include "deskflow/ClipboardTypes.h"
#include "deskflow/ProtocolTypes.h"

#include <array>
#include <chrono>
#include <optional>
#include <string>

class IEventQueue;

namespace deskflow {
class IStream;
}

class StreamChunker
{
public:
  StreamChunker(IEventQueue *events, deskflow::IStream *stream);
  ~StreamChunker();
  StreamChunker(const StreamChunker &) = delete;
  StreamChunker &operator=(const StreamChunker &) = delete;

  void sendClipboard(std::string data, ClipboardID id, uint32_t sequence);
  void cancelClipboard(ClipboardID id);

private:
  struct Transfer
  {
    std::string data;
    uint32_t sequence;
  };

  void sendNextChunk();

  IEventQueue *m_events;
  deskflow::IStream *m_stream;
  void *m_streamTarget;
  std::array<std::optional<Transfer>, kClipboardEnd> m_pending;
  std::optional<Transfer> m_active;
  ClipboardID m_activeId = 0;
  size_t m_sent = 0;
};

class ClipboardReceiveProgress
{
public:
  ~ClipboardReceiveProgress();
  void report(TransferState state, size_t received, size_t total, size_t limit);
  void supersede();

private:
  uint64_t m_id = 0;
  size_t m_rejectedSize = 0;
  std::chrono::steady_clock::time_point m_nextUpdate;
};
