// A talk's identity: the c3voc `guid`, a 128-bit UUID.
//
// WHY THIS AND NOT THE CODE. The feed carries three identifiers - a deprecated integer
// `id`, a `code` matching ^[A-Z0-9]+$, and a `guid`. The code is shorter and is what the
// app used, but the pattern puts no bound on its length, so the parser truncated it to 12
// characters and two long codes could quietly become one talk. The guid has neither
// problem: it is fixed-width, so there is nothing to truncate and no length rule to get
// wrong, and it is 122 random bits, so two talks colliding is not a thing that happens.
//
// STORED AS 16 BYTES, not as the 36-character text. A UUID in text form spends 8 bits per
// character to carry 4, and the dashes carry nothing at all. The bytes are the number; the
// text is a rendering of it, and only the wire and a human need the rendering.
//
// Deliberately pure: no SDK, no allocation. Comparing two identities is memcmp over a
// fixed size, which is the entire reason a fixed-width identity is worth 128 bits.

#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>

namespace fahrplan {

/// 128 bits. Also the size of the packed form, because they are the same thing.
inline constexpr std::size_t kGuidBytes = 16;

/// The canonical text form, lower-case hex without dashes: 32 characters.
inline constexpr std::size_t kGuidText = kGuidBytes * 2;

struct Guid {
    uint8_t bytes[kGuidBytes] {};

    /// An all-zero guid, which no real talk has. Used to mean "no talk", and never
    /// compared against a parsed identity as though it were one.
    bool isNull() const
    {
        for (std::size_t i = 0; i < kGuidBytes; ++i) {
            if (bytes[i] != 0) {
                return false;
            }
        }
        return true;
    }

    bool operator==(const Guid& other) const
    {
        return std::memcmp(bytes, other.bytes, kGuidBytes) == 0;
    }
    bool operator!=(const Guid& other) const { return !(*this == other); }
};

/// Decodes a UUID from text. Accepts the canonical form with or without dashes, and
/// upper or lower case, because a feed is not ours to constrain and the same identity
/// written two ways is still the same identity.
///
/// Returns false rather than a partial guid on ANY fault: half an identity is a talk that
/// matches nothing, or worse, matches something else. A caller that gets false has no
/// identity and must say so.
bool parseGuid(const char* text, Guid& out);

/// Writes the canonical lower-case hex form plus a NUL. @p out must hold kGuidText + 1.
void formatGuid(const Guid& guid, char* out);

}  // namespace fahrplan
