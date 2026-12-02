/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Amr Mohamed
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

//! Files on the Windows clipboard, in both directions
namespace MSWindowsFileClipboard {

//! Copy path strings without opening files. The native clipboard must be open.
std::vector<std::filesystem::path> copiedPaths();

//! Registers the copied paths after releasing the native clipboard.
std::string makeOffer(const std::vector<std::filesystem::path> &paths);

//! Runs file service reads with the interactive user's permissions when the core is LocalSystem.
void installAccessGuard();

//! Puts files from the other computer on the clipboard as virtual files, which Explorer fetches
//! when the user pastes; `text` (e.g. their names) goes along for pasting into text fields
bool offerRemoteFiles(const std::string &fileListJson, const std::string &text, uint64_t revision, uint32_t sequence);

} // namespace MSWindowsFileClipboard
