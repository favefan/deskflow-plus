/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Amr Mohamed
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

#include "deskflow/IClipboard.h"

#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

struct IDataObject;

//! A file or folder in a paste, path relative to the paste target ('\' separated)
struct VirtualEntry
{
  std::wstring path;
  bool isDirectory = false;
  uint64_t size = 0;
  int64_t modified = 0; //!< seconds since the Unix epoch
};

//! Reads one file's content for Explorer
class VirtualReader
{
public:
  virtual ~VirtualReader() = default;
  //! Fills the buffer unless the file ends first; count is 0 at the end. False on failure.
  virtual bool read(char *buffer, size_t size, size_t &count) = 0;
};

//! The source of a file offer. Metadata can be requested before a paste.
class VirtualFileSource
{
public:
  virtual ~VirtualFileSource() = default;
  //! Every file and folder in the paste, parents before their contents
  virtual bool describe(std::vector<VirtualEntry> &entries, std::string &error) = 0;
  //! Opens entry `index` of describe()'s list, from `offset`
  virtual std::unique_ptr<VirtualReader> open(size_t index, uint64_t offset, std::string &error) = 0;
};

//! Puts "virtual files" on the Windows clipboard: files that don't exist on disk and whose
//! content Explorer reads from this process when the user pastes, with its usual progress window.
//!
//! The clipboard object lives on its own OLE thread, so Explorer's calls into it never wait on
//! the thread that injects input.
class MSWindowsVirtualFiles
{
public:
  static MSWindowsVirtualFiles &instance();

  //! Replaces the clipboard with the files from `source`, plus `text` (e.g. their names) if not empty.
  //! Returns at once; the clipboard thread does the rest.
  bool setFiles(std::shared_ptr<VirtualFileSource> source, std::wstring text, uint64_t revision, uint32_t sequence);

  using NativeData = std::array<std::string, static_cast<size_t>(IClipboard::Format::FileList)>;
  bool setData(NativeData data, uint64_t revision, uint32_t sequence);

  //! Give a native clipboard write a revision, invalidating still-pending writes.
  uint64_t nextWrite();

  //! Makes a file or folder name valid on Windows, replacing characters it doesn't allow
  static std::wstring windowsName(const std::wstring &name);

  //! Creates the COM object without publishing it. The caller owns one reference.
  static IDataObject *createDataObject(std::shared_ptr<VirtualFileSource> source, std::wstring text);

  MSWindowsVirtualFiles(MSWindowsVirtualFiles const &) = delete;
  MSWindowsVirtualFiles &operator=(MSWindowsVirtualFiles const &) = delete;

private:
  MSWindowsVirtualFiles() = default;
  ~MSWindowsVirtualFiles();

  struct Write;
  bool start();
  bool post(std::unique_ptr<Write> request);
  bool isCurrent(uint64_t revision, uint32_t sequence) const;
  void run();

  unsigned long m_threadId = 0;
  std::mutex m_pendingMutex;
  std::unique_ptr<Write> m_pending;
  std::atomic<uint64_t> m_revision{0};
};
