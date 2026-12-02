/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2012 - 2016 Synergy App Ltd
 * SPDX-FileCopyrightText: (C) 2002 Chris Schoeneman
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "deskflow/Clipboard.h"
#include "base/Log.h"

#include <limits>

//
// Clipboard
//

Clipboard::Clipboard()
{
  open(0);
  empty();
  close();
}

bool Clipboard::empty()
{
  std::scoped_lock lock{m_mutex};
  if (!m_open) {
    LOG_WARN("cannot empty clipboard, not open");
    return false;
  }

  // clear all data
  for (int32_t index = 0; index < static_cast<int>(Format::TotalFormats); ++index) {
    m_data[index] = "";
    m_added[index] = false;
  }

  // save time
  m_timeOwned = m_time;

  // we're the owner now
  m_owner = true;

  return true;
}

void Clipboard::add(Format format, const std::string &data)
{
  std::scoped_lock lock{m_mutex};
  if (!m_open) {
    LOG_WARN("cannot add to clipboard, not open");
    return;
  }

  if (!m_owner) {
    LOG_WARN("cannot add to clipboard, no owner");
    return;
  }

  const auto formatID = static_cast<int>(format);
  m_data[formatID] = data;
  m_added[formatID] = true;
}

bool Clipboard::open(Time time) const
{
  std::scoped_lock lock{m_mutex};
  if (m_open) {
    LOG_DEBUG("skipping clipboard open, already open");
    return true;
  }

  m_open = true;
  m_time = time;

  return true;
}

void Clipboard::close() const
{
  std::scoped_lock lock{m_mutex};
  if (!m_open) {
    LOG_WARN("clipboard is not open");
  }
  m_open = false;
}

Clipboard::Time Clipboard::getTime() const
{
  return m_timeOwned;
}

bool Clipboard::has(Format format) const
{
  std::scoped_lock lock{m_mutex};
  if (!m_open) {
    LOG_WARN("cannot check for clipboard format, not open");
    return false;
  }
  return m_added[static_cast<int>(format)];
}

std::string Clipboard::get(Format format) const
{
  std::scoped_lock lock{m_mutex};
  if (!m_open) {
    LOG_WARN("cannot get clipboard format, not open");
    return "";
  }
  return m_data[static_cast<int>(format)];
}

void Clipboard::unmarshall(const std::string &data, Time time)
{
  IClipboard::unmarshall(this, data, time);
}

std::string Clipboard::marshall() const
{
  return IClipboard::marshall(this);
}

std::string Clipboard::marshall(size_t maxBytes) const
{
  constexpr auto headerSize = sizeof(uint32_t);
  constexpr auto formatHeaderSize = 2 * headerSize;
  std::scoped_lock lock{m_mutex};

  auto remaining = maxBytes;
  if (remaining < headerSize) {
    return {};
  }
  remaining -= headerSize;

  uint32_t numFormats = 0;
  for (size_t index = 0; index < static_cast<size_t>(Format::TotalFormats); ++index) {
    if (!m_added[index]) {
      continue;
    }
    const auto size = m_data[index].size();
    if (remaining < formatHeaderSize || size > remaining - formatHeaderSize ||
        size > std::numeric_limits<uint32_t>::max()) {
      return {};
    }
    remaining -= formatHeaderSize + size;
    ++numFormats;
  }

  std::string data;
  data.reserve(maxBytes - remaining);
  writeUInt32(&data, numFormats);
  for (size_t index = 0; index < static_cast<size_t>(Format::TotalFormats); ++index) {
    if (m_added[index]) {
      writeUInt32(&data, getWireFormat(static_cast<Format>(index)));
      writeUInt32(&data, static_cast<uint32_t>(m_data[index].size()));
      data.append(m_data[index]);
    }
  }
  return data;
}
