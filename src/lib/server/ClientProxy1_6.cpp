/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2015 - 2016 Synergy App Ltd
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "server/ClientProxy1_6.h"

#include "base/Log.h"
#include "deskflow/ClipboardChunk.h"
#include "deskflow/ProtocolUtil.h"
#include "io/IStream.h"
#include "server/Server.h"

#if defined(Q_OS_WIN)
#include "filetransfer/FileList.h"
#include "filetransfer/FileService.h"
#include "filetransfer/Offers.h"
#endif

//
// ClientProxy1_6
//

ClientProxy1_6::ClientProxy1_6(const std::string &name, deskflow::IStream *stream, Server *server, IEventQueue *events)
    : ClientProxy1_5(name, stream, server, events),
      m_events(events),
      m_clipboardSender(events, stream)
{
}

void ClientProxy1_6::setClipboard(ClipboardID id, const IClipboard *clipboard)
{
  if (m_clipboard[id].m_dirty) {
    setClipboard(id, clipboard, IClipboard::marshall(clipboard));
  }
}

void ClientProxy1_6::setClipboard(ClipboardID id, const IClipboard *clipboard, const std::string &data)
{
  if (!m_clipboard[id].m_dirty) {
    return;
  }
#if defined(Q_OS_WIN)
  if (id == kClipboardSelection && deskflow::filetransfer::FileService::instance().isConnected(getName())) {
    return;
  }
#endif

  m_clipboard[id].m_dirty = false;
  LOG_DEBUG("sending clipboard %d to \"%s\"", id, getName().c_str());
#if defined(Q_OS_WIN)
  if (id == kClipboardClipboard && clipboard->open(0)) {
    const auto files = clipboard->get(IClipboard::Format::FileList);
    clipboard->close();
    if (!files.empty()) {
      using namespace deskflow::filetransfer;
      const auto offer = FileList::fromJson(files);
      if (!offer || !Offers::instance().contains(offer->offerId)) {
        // The Windows data channel connects the server and one client. Preserve non-file formats on other routes.
        Clipboard forwarded;
        if (clipboard->open(0)) {
          if (forwarded.open(0)) {
            forwarded.empty();
            for (auto format : {IClipboard::Format::Text, IClipboard::Format::HTML, IClipboard::Format::Bitmap}) {
              if (clipboard->has(format)) {
                forwarded.add(format, clipboard->get(format));
              }
            }
            forwarded.close();
          }
          clipboard->close();
        }
        m_clipboardSender.sendClipboard(forwarded.marshall(), id, 0);
        return;
      }
    }
  }
#endif
  m_clipboardSender.sendClipboard(data, id, 0);
}

void ClientProxy1_6::grabClipboard(ClipboardID id)
{
  m_clipboardSender.cancelClipboard(id);
#if defined(Q_OS_WIN)
  if (id == kClipboardSelection && deskflow::filetransfer::FileService::instance().isConnected(getName())) {
    return;
  }
#endif
  ClientProxy1_5::grabClipboard(id);
}

bool ClientProxy1_6::recvClipboard()
{
  // parse message
  ClipboardID id;
  uint32_t seq;

  const auto limit = m_server->getMaximumClipboardSizeBytes();
  auto r = ClipboardChunk::assemble(getStream(), m_clipboardDataCached, id, seq, m_clipboardChunkState, limit);
  m_clipboardProgress.report(r, m_clipboardDataCached.size(), m_clipboardChunkState.expectedSize, limit);

  if (r == TransferState::Started) {
    size_t size = ClipboardChunk::getExpectedSize(m_clipboardChunkState);
    LOG_DEBUG("receiving clipboard %d size=%zu", id, size);
  } else if (r == TransferState::Finished) {
    LOG(
        (CLOG_DEBUG "received client \"%s\" clipboard %d seqnum=%d, size=%zu", getName().c_str(), id, seq,
         m_clipboardDataCached.size())
    );
    // save clipboard
    m_clipboard[id].m_clipboard.unmarshall(m_clipboardDataCached, 0);
    m_clipboard[id].m_sequenceNumber = seq;
    m_clipboardDataCached.clear();
    m_clipboardDataCached.shrink_to_fit();

    // notify
    auto *info = new ClipboardInfo;
    info->m_id = id;
    info->m_sequenceNumber = seq;
    m_events->addEvent(Event(EventTypes::ClipboardChanged, getEventTarget(), info));
  } else if (r == TransferState::Error) {
    return false;
  }

  return true;
}
