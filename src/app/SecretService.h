// Puts the archive password vault into the Secret Service (KWallet / GNOME Keyring); read lazily on first use
#pragma once

namespace erabu {

// Idempotent. HX_ERABU_VAULT_FILE set = keep the 0600 file store
void installSecretServiceVault();

} // namespace erabu
