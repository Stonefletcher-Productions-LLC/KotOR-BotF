/* Copyright (c) 2026 The reone project contributors */

#pragma once

#include <chrono>
#include <filesystem>
#include <functional>
#include <string>

#include "protocol.h"

namespace reone {

namespace net {

/** Byte delta since last callback; false cancels. Zero is a cancellation poll. */
using FingerprintProgress = std::function<bool(uint64_t)>;

/**
 * Called once per successfully checked resource, including cache hits.
 * \p fromCache is true when the digest was reused without reading the bytes.
 */
using FingerprintFileVerified = std::function<void(bool fromCache)>;

/**
 * Fingerprint of a game install, compared in the co-op handshake.
 *
 * Both players bring their own files; nothing is ever transferred. The
 * handshake detects accidental differences in the installed resource content:
 *  - key: FNV-1a 64 over chitin.key (the BIF index, so every BIF entry)
 *  - modules: sorted, lower-cased resource paths and their byte hashes across
 *    data, modules, nwm, override, lips, rims, texturepacks, textures, streammusic,
 *    streamsounds, streamwaves, streamvoice, movies, optional patch.erf, and root players
 *    archives (.nwm/.mod/.sav/.erf/.hak)
 *  - tlk: FNV-1a 64 over dialog.tlk
 *
 * Missing required files, unreadable resources and ambiguous case-colliding
 * paths produce an absent fingerprint, so a join cannot certify partial data.
 * Override backup (.bak), Thumbs.db and .DS_Store files are excluded, as are
 * saves, logs, configuration and executable patches. External
 * configured roots require separate validation. Co-op fingerprints K2 only when
 * its gameplay merge is active and rejects merge/content mismatches; a K2 path
 * used solely for HUD presentation is not gameplay input.
 * FNV is an accidental-mismatch check, not a security/authenticity guarantee.
 *
 * When \p cachePath is non-empty, per-file byte digests may be memoized in that
 * external cache file keyed by normalized install path, relative resource key,
 * file size, write/change timestamps and stable volume/file identity (NTFS or
 * supported POSIX stat metadata). Unsupported filesystems are always hashed.
 * A memoized digest is reused on that metadata alone, without opening the
 * file's contents (which antivirus scans, at seconds per thousand files). A
 * file that has to be hashed is read on Windows through a handle that excludes
 * writers and deletion: an already-open writer makes the fingerprint absent.
 * Recent changes skip reuse, and metadata must remain stable across hashing. Ambiguity checks, case-collision checks, and the
 * final tree digest always run fresh, and \p gamePath is never written to.
 */
Fingerprint fingerprintInstall(const std::filesystem::path &gamePath,
                               const FingerprintProgress &progress = {},
                               const std::filesystem::path &cachePath = {},
                               const FingerprintFileVerified &fileVerified = {});

/**
 * fingerprintInstall with the scan's start time given by the caller instead of
 * read from the system clock. That time decides only whether a file changed
 * recently enough to skip reuse. Tests pass a later time to let a real change
 * age out without waiting; the game always calls fingerprintInstall.
 */
Fingerprint fingerprintInstallAt(std::chrono::system_clock::time_point scanStart,
                                 const std::filesystem::path &gamePath,
                                 const FingerprintProgress &progress = {},
                                 const std::filesystem::path &cachePath = {},
                                 const FingerprintFileVerified &fileVerified = {});

/** Hash one file's bytes; 0 when unreadable or cancelled. Polls between 64 KiB reads. */
uint64_t hashFile(const std::filesystem::path &path, const FingerprintProgress &progress = {});

/** "key=... modules=... tlk=..." in hex, for logs and netstatus. */
std::string describeFingerprint(const Fingerprint &fingerprint);

/**
 * Whether two installs may play together: both present, with matching key and
 * covered-resource fingerprints. dialog.tlk is left out on purpose: its strings
 * differ between the game's languages (French, German, Italian, Spanish, Polish, ...) while
 * the modules, scripts and rules are the same. Callers warn about a tlk difference
 * (see tlkDiffers) instead of refusing the join.
 */
bool installsCompatible(const Fingerprint &a, const Fingerprint &b);

/** Whether dialog.tlk differs between two compatible installs (another language, or a text mod). */
bool tlkDiffers(const Fingerprint &a, const Fingerprint &b);

/** First differing component, an invalid-resource diagnostic, or "" when equal and valid. */
std::string fingerprintDifference(const Fingerprint &a, const Fingerprint &b);

} // namespace net

} // namespace reone
