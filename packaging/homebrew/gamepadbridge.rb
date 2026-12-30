# Homebrew cask for GamepadBridge.
#
# The copy under review. The release pipeline keeps it and the tap
# (mac/homebrew-tap, Casks/gamepadbridge.rb) in step: release:publish writes
# version and sha256 here and pushes the result to the tap. Edit anything else
# here, and the next release carries it across.
#
# A cask rather than a formula on purpose: the virtual HID entitlement is
# authorized by a provisioning profile embedded at signing time, so an app
# built from source on someone else's machine would not have it and would
# fail silently. Only the signed build works, so the signed build is what
# gets shipped.
cask "gamepadbridge" do
  version "1.2.3"
  sha256 "1c521cf435d9ca9c46526155a5711e47faee60299e3a8f4d6a198ff19dcb6118"

  # The GitHub mirror, not GitLab: GitLab runs at home, and an install must work
  # when home is down. It is the same file, the sha256 above proves it.
  url "https://github.com/DerGeorg/GamepadBridge-xbox-mac/releases/download/v#{version}/GamepadBridge.dmg"
  name "GamepadBridge"
  desc "Use Xbox wireless controllers through the Xbox Wireless Adapter"
  homepage "https://gitlab.dergeorg.at/mac/gamepadbridge"

  livecheck do
    url :url
    strategy :github_latest
  end

  # CoreHID's HIDVirtualDevice needs macOS 15.
  depends_on macos: :sequoia

  app "GamepadBridge.app"

  uninstall quit: "at.dergeorg.gamepadbridge"

  # The firmware is Microsoft's and was downloaded on first run, not shipped.
  zap trash: [
    "~/Library/Application Support/GamepadBridge",
  ]

  caveats <<~EOS
    GamepadBridge runs as a menu bar item. On first launch it offers to
    download the adapter's firmware from Microsoft (about 200 KB), which
    cannot be bundled with the app.

    macOS attributes device permissions to whichever app starts the driver,
    so launch GamepadBridge.app itself rather than its binary from a
    terminal, and allow it under System Settings > Privacy & Security >
    Input Monitoring when asked.
  EOS
end
