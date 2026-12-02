# Deskflow plus Changelog

## 1.27.0.30-plus001 (2026-12-02)

Initial Windows x64 release of Deskflow plus, based on upstream Deskflow `v1.27.0` plus 30 commits, through `554230c8f`.

### Clipboard and input

- Keep keyboard and mouse input responsive while capturing and sending clipboard content such as text and large screenshots.
- Show progress for slow clipboard synchronization and report failures or content that exceeds the configured sharing limit.
- Copy files and folders between Windows computers on paste. File contents are transferred when the destination requests them, and File Explorer shows its native copy progress.

### Windows packaging

- Provide a Windows x64 MSI with the Deskflow plus name, a distinct icon, its own installation identity, and a dedicated background service. The service starts automatically after installation.
- Start portable builds in desktop mode. Activate the existing window when a second GUI instance is launched.
- Hide the startup update setting and disable automatic checks and the manual link to upstream downloads.
