/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Amr Mohamed
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Plus Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "platform/MSWindowsFileClipboard.h"

#include "base/Log.h"
#include "common/Settings.h"
#include "filetransfer/FileService.h"
#include "filetransfer/Offers.h"
#include "platform/MSWindowsVirtualFiles.h"

#include <Windows.h>
#include <shellapi.h>
#include <wtsapi32.h>

#include <limits>
#include <set>

namespace fs = std::filesystem;
using namespace deskflow::filetransfer;

namespace {

std::wstring widen(const std::string &text)
{
  if (text.empty() || text.size() > static_cast<size_t>((std::numeric_limits<int>::max)())) {
    return {};
  }
  const auto length = static_cast<int>(text.size());
  const int size = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), length, nullptr, 0);
  if (size == 0) {
    return {};
  }
  std::wstring result(size, L'\0');
  MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), length, result.data(), size);
  return result;
}

std::shared_ptr<void> actAsInteractiveUser()
{
  DWORD sessionId = 0;
  HANDLE token = nullptr;
  if (!ProcessIdToSessionId(GetCurrentProcessId(), &sessionId) || sessionId == 0 ||
      !WTSQueryUserToken(sessionId, &token)) {
    return {};
  }
  if (!ImpersonateLoggedOnUser(token)) {
    CloseHandle(token);
    return {};
  }
  return std::shared_ptr<void>(token, [](void *handle) {
    RevertToSelf();
    CloseHandle(handle);
  });
}

bool needsInteractiveUserAccess()
{
  static const bool needsGuard = [] {
    BYTE systemSid[SECURITY_MAX_SID_SIZE];
    DWORD size = sizeof(systemSid);
    BOOL isSystem = FALSE;
    return !CreateWellKnownSid(WinLocalSystemSid, nullptr, systemSid, &size) ||
           !CheckTokenMembership(nullptr, systemSid, &isSystem) || isSystem;
  }();
  return needsGuard;
}

struct CaseInsensitivePath
{
  bool operator()(const std::wstring &left, const std::wstring &right) const
  {
    return CompareStringOrdinal(left.c_str(), -1, right.c_str(), -1, TRUE) == CSTR_LESS_THAN;
  }
};

class RemoteReader : public VirtualReader
{
public:
  explicit RemoteReader(std::unique_ptr<RemoteFile> file) : m_file(std::move(file))
  {
  }

  bool read(char *buffer, size_t size, size_t &count) override
  {
    if (!m_file->read(buffer, size, count)) {
      LOG_WARN("files: %s", m_file->error().c_str());
      return false;
    }
    return true;
  }

private:
  std::unique_ptr<RemoteFile> m_file;
};

class RemoteSource : public VirtualFileSource
{
public:
  explicit RemoteSource(FileList list) : m_list(std::move(list))
  {
  }

  bool describe(std::vector<VirtualEntry> &entries, std::string &error) override
  {
    std::vector<Ref> refs;
    std::set<std::wstring, CaseInsensitivePath> paths;
    for (size_t item = 0; item < m_list.items.size(); ++item) {
      std::vector<Entry> remote;
      if (!FileService::instance().list(m_list, item, remote, error)) {
        return false;
      }
      const auto root = MSWindowsVirtualFiles::windowsName(widen(m_list.items[item].name));
      for (const auto &entry : remote) {
        std::wstring path = root;
        if (!entry.relativePath.empty()) {
          if (!FileList::isSafeRelativePath(entry.relativePath)) {
            error = "Invalid file name in the copied folder";
            return false;
          }
          const auto relative = fs::path(widen(entry.relativePath));
          for (const auto &part : relative) {
            path += L'\\' + MSWindowsVirtualFiles::windowsName(part.native());
          }
        }
        // FILEDESCRIPTORW only has room for MAX_PATH UTF-16 code units including NUL.
        if (path.size() >= MAX_PATH || !paths.insert(path).second || entries.size() >= 10000) {
          error = "The copied files contain a path too long for Explorer, conflicting names, or too many items";
          return false;
        }
        entries.push_back({path, entry.isDirectory, entry.size, entry.modified});
        refs.push_back({item, entry.relativePath});
      }
    }
    m_refs = std::move(refs);
    return !m_refs.empty();
  }

  std::unique_ptr<VirtualReader> open(size_t index, uint64_t offset, std::string &error) override
  {
    if (index >= m_refs.size()) {
      error = "no such file";
      return nullptr;
    }
    auto file = FileService::instance().open(m_list, m_refs[index].item, m_refs[index].relativePath, offset, error);
    return file ? std::make_unique<RemoteReader>(std::move(file)) : nullptr;
  }

private:
  struct Ref
  {
    size_t item;
    std::string relativePath;
  };

  FileList m_list;
  std::vector<Ref> m_refs;
};

} // namespace

namespace MSWindowsFileClipboard {

void installAccessGuard()
{
  if (needsInteractiveUserAccess()) {
    FileService::instance().setAccessGuard(actAsInteractiveUser);
  }
}

std::vector<fs::path> copiedPaths()
{
  std::vector<fs::path> files;
  if (!IsClipboardFormatAvailable(CF_HDROP)) {
    return files;
  }
  const auto drop = static_cast<HDROP>(GetClipboardData(CF_HDROP));
  if (drop == nullptr) {
    return files;
  }
  const UINT count = DragQueryFileW(drop, 0xFFFFFFFF, nullptr, 0);
  if (count > 10000) {
    LOG_WARN("files: too many clipboard paths to share");
    return files;
  }
  for (UINT i = 0; i < count; ++i) {
    const UINT length = DragQueryFileW(drop, i, nullptr, 0);
    if (length == 0 || length > 32767) {
      continue;
    }
    std::wstring path(length + 1, L'\0');
    if (DragQueryFileW(drop, i, path.data(), length + 1) == length) {
      path.resize(length);
      files.emplace_back(std::move(path));
    }
  }
  return files;
}

std::string makeOffer(const std::vector<fs::path> &files)
{
  if (files.empty()) {
    return {};
  }
  const auto host = Settings::value(Settings::Core::ComputerName).toString().toStdString();
  const bool needsGuard = needsInteractiveUserAccess();
  const auto access = needsGuard ? actAsInteractiveUser() : std::shared_ptr<void>{};
  if (needsGuard && !access) {
    LOG_WARN("files: cannot register clipboard files without the signed-in user's permissions");
    return {};
  }
  std::vector<fs::path> localFiles;
  localFiles.reserve(files.size());
  for (const auto &file : files) {
    const auto root = file.root_path();
    if (const auto name = root.native(); name.size() == 3 && name[1] == L':' &&
                                        GetDriveTypeW(name.c_str()) != DRIVE_REMOTE) {
      localFiles.push_back(file);
    }
  }
  if (localFiles.empty()) {
    return {};
  }
  const auto list = Offers::instance().publish(localFiles, "windows", host);
  return list.items.empty() ? std::string() : list.toJson();
}

bool offerRemoteFiles(const std::string &fileListJson, const std::string &text, uint64_t revision, uint32_t sequence)
{
  auto list = FileList::fromJson(fileListJson);
  if (!list || list->items.empty() || list->sourceOs != "windows") {
    LOG_WARN("files: invalid remote clipboard file list");
    return false;
  }
  return MSWindowsVirtualFiles::instance().setFiles(
      std::make_shared<RemoteSource>(std::move(*list)), widen(text), revision, sequence
  );
}

} // namespace MSWindowsFileClipboard
