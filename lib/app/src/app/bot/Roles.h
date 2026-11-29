#pragma once

#include <cstdint>

#include "app/storage/People.h"

namespace fvb {

// What someone is to this box. One person can be both (a parent could be an
// admin and a contact). Nobody is "unknown": that's just having neither.
struct Roles {
    static constexpr uint8_t kAdmin = 1;
    static constexpr uint8_t kContact = 2;
    // 4 was monitors, which are no longer a role.
    static constexpr uint8_t kAnyKnown = kAdmin | kContact;

    uint8_t bits = 0;

    bool isAdmin() const { return (bits & kAdmin) != 0; }
    bool isContact() const { return (bits & kContact) != 0; }
    bool isKnown() const { return bits != 0; }
    // True if they have at least one of the roles in `mask`.
    bool any(uint8_t mask) const { return (bits & mask) != 0; }

    // Looks the person up in the admin and contact lists.
    static Roles of(const People& people, int64_t telegramId) {
        Roles r;
        if (telegramId == 0) return r;
        if (people.isAdmin(telegramId)) r.bits |= kAdmin;
        if (people.isContact(telegramId)) r.bits |= kContact;
        return r;
    }
};

}  // namespace fvb
