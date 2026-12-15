#pragma once
#include "pwx/host/save_preview.hpp"

namespace pwx::host {
// Read exactly one raw 512 KiB HGSS image; never opens the file writable.
// Content validation remains the responsibility of previewHgss/transaction staging.
std::optional<std::vector<std::uint8_t>> readHgssSaveFile(
    const std::string& path,std::string& error);

// Explicit backup only, not a save mutation. Read the source afresh, require
// equality with the immutable expected image, create a uniquely named backup
// in the specified directory, flush, reopen and verify all bytes. Returns the
// completed backup path. No backup is required merely to browse/preview.
std::optional<std::string> createVerifiedHgssBackup(
    const std::string& sourcePath,const std::vector<std::uint8_t>& expected,
    const std::string& backupDirectory,std::string& error);
}
