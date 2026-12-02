/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Amr Mohamed
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "filetransfer/Integration.h"

#include "base/Log.h"
#include "common/Settings.h"
#include "deskflow/OptionTypes.h"
#include "filetransfer/FileService.h"

#include <bitset>

namespace deskflow::filetransfer {

namespace {

// option ids are 4 characters packed into an integer, like the ones in OptionTypes.h
constexpr OptionID optionCode(const char (&code)[5])
{
  return (static_cast<OptionID>(static_cast<unsigned char>(code[0])) << 24) |
         (static_cast<OptionID>(static_cast<unsigned char>(code[1])) << 16) |
         (static_cast<OptionID>(static_cast<unsigned char>(code[2])) << 8) |
         static_cast<OptionID>(static_cast<unsigned char>(code[3]));
}

constexpr OptionID kOptionFilePort = optionCode("FXPT");
constexpr OptionID kOptionFileToken[wire::kTokenWords] = {
    optionCode("FXT0"), optionCode("FXT1"), optionCode("FXT2"), optionCode("FXT3")
};

TlsSettings tlsSettings(bool server)
{
  TlsSettings tls;
  tls.certificatePath = Settings::value(Settings::Security::Certificate).toString().toStdString();
  tls.trustedPeersPath =
      (server ? Settings::tlsTrustedClientsDb() : Settings::tlsTrustedServersDb()).toStdString();
  tls.checkPeers = true;
  return tls;
}

} // namespace

void startServer(int inputPort)
{
  if (!Settings::value(Settings::Security::TlsEnabled).toBool() ||
      !Settings::value(Settings::Security::CheckPeers).toBool()) {
    LOG_INFO("file clipboard requires verified TLS peers");
    return;
  }

  const auto port = static_cast<uint16_t>(inputPort > 0 && inputPort < 65535 ? inputPort + 1 : 0);
  std::string error;
  if (!FileService::instance().startServer(tlsSettings(true), port, error)) {
    LOG_WARN("file copying is off: %s", error.c_str());
  }
}

void appendOptions(std::vector<uint32_t> &options, const std::string &peer)
{
  auto &service = FileService::instance();
  if (!service.isServer()) {
    return;
  }
  for (size_t i = 0; i + 1 < options.size(); i += 2) {
    if ((options[i] == kOptionClipboardSharing || options[i] == kOptionClipboardSharingSize) && options[i + 1] == 0) {
      service.forgetPeer(peer);
      return;
    }
  }
  options.push_back(kOptionFilePort);
  options.push_back(service.port());
  const auto token = service.tokenForPeer(peer);
  for (size_t i = 0; i < wire::kTokenWords; ++i) {
    options.push_back(kOptionFileToken[i]);
    options.push_back(token[i]);
  }
}

void handleOptions(const std::vector<uint32_t> &options, const std::string &serverHost, const std::string &name)
{
  uint32_t port = 0;
  wire::Token token{};
  std::bitset<wire::kTokenWords> tokenWords;
  for (size_t i = 0; i + 1 < options.size(); i += 2) {
    if (options[i] == kOptionFilePort) {
      port = options[i + 1];
      continue;
    }
    if ((options[i] == kOptionClipboardSharing || options[i] == kOptionClipboardSharingSize) && options[i + 1] == 0) {
      stop();
      return;
    }
    for (size_t word = 0; word < wire::kTokenWords; ++word) {
      if (options[i] == kOptionFileToken[word]) {
        token[word] = options[i + 1];
        tokenWords.set(word);
      }
    }
  }

  if (port == 0 || port > 65535 || !tokenWords.all() || !Settings::value(Settings::Security::TlsEnabled).toBool()) {
    stop();
    return;
  }
  FileService::instance().startClient(tlsSettings(false), serverHost, static_cast<uint16_t>(port), token, name);
}

void stop()
{
  FileService::instance().stop();
}

} // namespace deskflow::filetransfer
