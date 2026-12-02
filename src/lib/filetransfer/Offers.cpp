/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Amr Mohamed
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "filetransfer/Offers.h"

#include <QCryptographicHash>
#include <QRandomGenerator>

#include <sys/stat.h>

#ifdef _WIN32
#include <Windows.h>
#endif

namespace fs = std::filesystem;

namespace deskflow::filetransfer {

std::string toUtf8(const fs::path &path)
{
  const auto text = path.generic_u8string();
  return std::string(reinterpret_cast<const char *>(text.data()), text.size());
}

fs::path fromUtf8(const std::string &text)
{
  return fs::path(std::u8string(reinterpret_cast<const char8_t *>(text.data()), text.size()));
}

std::optional<Entry> statEntry(const fs::path &path)
{
  Entry entry;
#if defined(_WIN32)
  struct _stat64 info{};
  if (_wstat64(path.c_str(), &info) != 0) {
    return std::nullopt;
  }
  entry.isDirectory = (info.st_mode & _S_IFDIR) != 0;
#else
  struct stat info{};
  if (::stat(path.c_str(), &info) != 0) {
    return std::nullopt;
  }
  entry.isDirectory = S_ISDIR(info.st_mode);
#endif
  entry.size = entry.isDirectory ? 0 : static_cast<uint64_t>(info.st_size);
  entry.modified = static_cast<int64_t>(info.st_mtime);
  return entry;
}

namespace {

std::shared_ptr<void> pinPlainComponent(const fs::path &path)
{
#ifdef _WIN32
  const auto handle = CreateFileW(
      path.c_str(), FILE_READ_ATTRIBUTES | FILE_READ_DATA, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
      FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_BACKUP_SEMANTICS, nullptr
  );
  if (handle == INVALID_HANDLE_VALUE) {
    return {};
  }
  const auto pin = std::shared_ptr<void>(handle, [](void *value) { CloseHandle(value); });
  BY_HANDLE_FILE_INFORMATION info{};
  if (GetFileType(handle) != FILE_TYPE_DISK || !GetFileInformationByHandle(handle, &info) ||
      (info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0) {
    return {};
  }
  return pin;
#else
  std::error_code error;
  const auto type = fs::symlink_status(path, error).type();
  if (error || (type != fs::file_type::directory && type != fs::file_type::regular)) {
    return {};
  }
  static const auto plain = std::make_shared<int>(0);
  return plain;
#endif
}

} // namespace

std::shared_ptr<void> pinPlainPath(const fs::path &path)
{
  if (!path.is_absolute() || path.relative_path().empty()) {
    return {};
  }
  auto pins = std::make_shared<std::vector<std::shared_ptr<void>>>();
  auto current = path.root_path();
  for (const auto &part : path.relative_path()) {
    if (part == "." || part == "..") {
      return {};
    }
    current /= part;
    auto pin = pinPlainComponent(current);
    if (!pin) {
      return {};
    }
    pins->push_back(std::move(pin));
  }
  return pins;
}

Offers &Offers::instance()
{
  // File workers can still inspect published offers while the process is exiting.
  static auto *instance = new Offers();
  return *instance;
}

FileList Offers::publish(
    const std::vector<fs::path> &paths, const std::string &sourceOs, const std::string &sourceHost,
    const Annotate &annotate
)
{
  // per run, so offer ids can't be predicted
  static const auto salt = QByteArray::number(QRandomGenerator::system()->generate64());

  FileList list;
  list.sourceOs = sourceOs;
  list.sourceHost = sourceHost;

  QCryptographicHash hash(QCryptographicHash::Sha256);
  hash.addData(salt);
  std::vector<fs::path> kept;
  for (const auto &copied : paths) {
    std::error_code error;
    auto path = fs::absolute(copied, error).lexically_normal();
    if (error) {
      continue;
    }
#ifndef _WIN32
    // Resolve trusted native ancestor names such as /var on macOS, while rejecting an offered link itself.
    if (!pinPlainComponent(path)) {
      continue;
    }
    path = fs::canonical(path, error);
#endif
    const auto pin = error ? nullptr : pinPlainPath(path);
    if (!pin) {
      continue;
    }
    const auto entry = statEntry(path);
    const auto name = toUtf8(path.filename());
    if (!entry || !FileList::isSafeName(name) || list.items.size() >= FileList::kMaxItems) {
      continue;
    }
    FileItem item;
    item.name = name;
    item.isDirectory = entry->isDirectory;
    item.size = entry->size;
    item.modified = entry->modified;
    if (annotate) {
      annotate(path, item);
    }
    list.items.push_back(item);
    kept.push_back(path);

    hash.addData(QByteArray::fromStdString(toUtf8(path)));
    hash.addData(QByteArray::number(static_cast<qulonglong>(entry->size)));
    hash.addData(QByteArray::number(static_cast<qlonglong>(entry->modified)));
  }
  list.offerId = hash.result().toHex().left(24).toStdString();

  if (kept.empty()) {
    return list;
  }

  std::scoped_lock lock(m_mutex);
  if (m_offers.empty() || m_offers.back().id != list.offerId) {
    m_offers.push_back({list.offerId, std::move(kept)});
    while (m_offers.size() > kKept) {
      m_offers.pop_front();
    }
  }
  return list;
}

std::optional<fs::path> Offers::itemPath(const std::string &offerId, size_t item) const
{
  std::scoped_lock lock(m_mutex);
  for (const auto &offer : m_offers) {
    if (offer.id == offerId) {
      if (item < offer.paths.size()) {
        return offer.paths[item];
      }
      return std::nullopt;
    }
  }
  return std::nullopt;
}

bool Offers::contains(const std::string &offerId) const
{
  return itemPath(offerId, 0).has_value();
}

std::optional<fs::path>
Offers::resolve(const std::string &offerId, size_t item, const std::string &relativePath) const
{
  auto path = itemPath(offerId, item);
  if (!path || (!relativePath.empty() && !FileList::isSafeRelativePath(relativePath))) {
    return std::nullopt;
  }
  if (!relativePath.empty()) {
    try {
      *path /= fromUtf8(relativePath);
    } catch (const std::system_error &) {
      return std::nullopt; // malformed UTF-8 on platforms that convert paths
    }
  }
  return pinPlainPath(*path) ? path : std::nullopt;
}

bool Offers::list(
    const std::string &offerId, size_t item, const std::function<bool(const Entry &)> &emitEntry, std::string &error
) const
{
  const auto path = itemPath(offerId, item);
  if (!path) {
    error = "not offered";
    return false;
  }
  const auto rootPin = pinPlainPath(*path);
  if (!rootPin) {
    error = "no longer available";
    return false;
  }
  auto root = statEntry(*path);
  if (!root) {
    error = "no longer exists";
    return false;
  }
  if (!emitEntry(*root) || !root->isDirectory) {
    return true;
  }

  std::error_code code;
  fs::recursive_directory_iterator it(*path, fs::directory_options::skip_permission_denied, code);
  if (code) {
    error = "can't read the folder: " + code.message();
    return false;
  }
  std::vector<std::shared_ptr<void>> directoryPins;
  for (const fs::recursive_directory_iterator end; it != end; it.increment(code)) {
    if (code) {
      error = "can't read the folder: " + code.message();
      return false;
    }
    directoryPins.resize(static_cast<size_t>(it.depth()));
    auto pin = pinPlainComponent(it->path());
    if (!pin) {
      it.disable_recursion_pending();
      continue;
    }
    auto entry = statEntry(it->path());
    if (!entry) {
      it.disable_recursion_pending();
      continue;
    }
    entry->relativePath = toUtf8(it->path().lexically_relative(*path));
    if (!FileList::isSafeRelativePath(entry->relativePath)) {
      it.disable_recursion_pending();
      continue;
    }
    if (entry->isDirectory) {
      directoryPins.push_back(std::move(pin));
    }
    if (!emitEntry(*entry)) {
      return true;
    }
  }
  if (code) {
    error = "can't read the folder: " + code.message();
    return false;
  }
  return true;
}

void Offers::clear()
{
  std::scoped_lock lock(m_mutex);
  m_offers.clear();
}

} // namespace deskflow::filetransfer
