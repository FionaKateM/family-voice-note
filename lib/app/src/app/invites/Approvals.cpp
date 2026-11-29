// Approval: every admin is asked "Approve? [Yes] [No]" and the first to answer
// decides (section 10 of the requirements). Used for people who have finished
// invite setup, and for a contact's new name or photo from /me (ticket 2.9).
//
// The setup conversations are in InviteFlows.cpp.

#include <cctype>
#include <set>

#include "app/bot/Pickers.h"
#include "app/invites/InviteFlows.h"
#include "app/storage/Paths.h"
#include "app/storage/TextRecord.h"

namespace fvb {

using telegram::InlineButton;
using telegram::InlineKeyboard;
using telegram::Message;
using Kind = PendingApproval::Kind;

namespace {
constexpr const char* kApprovePrefix = "approve";
const char* kAlreadyAnswered = "This has already been answered.";

std::string sleepHours(uint16_t start, uint16_t end) {
    if (start == end) return "none";
    return formatTimeOfDay(start) + " to " + formatTimeOfDay(end);
}

std::string lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

std::string firstNameOf(const Sender& sender) { return sender.firstName.empty() ? "An admin" : sender.firstName; }

// Expiring applies to new contacts and to name and photo changes. Monitors and
// admins waiting to join wait until someone answers, as before.
bool canExpire(const PendingApproval& p) { return p.isChange() || p.role == InviteRole::Contact; }

// "new name (Nana)" or "new photo".
std::string whatChanged(const PendingApproval& p) {
    return p.kind == Kind::Name ? "new name (" + p.details.name + ")" : "new photo";
}
}  // namespace

// ---------------------------------------------------------------------------
// Who a request is about

namespace {
// What to call the person in messages to admins: what the child calls a
// contact (their current name, for a change), or the Telegram name of a
// monitor or admin.
std::string labelFor(const PendingApproval& p, const People& people) {
    if (p.isChange()) {
        Contact c;
        if (people.findContact(p.contactNumber, c) && c.telegramId == p.userId) return c.name;
        return "A contact";
    }
    return p.role == InviteRole::Contact ? p.details.name : p.telegramName;
}
}  // namespace

// ---------------------------------------------------------------------------
// Sending to admins

std::vector<PendingApproval::AdminMessage> InviteFlows::photoToAdmins(Context& ctx, const std::string& path,
                                                                      const std::string& caption,
                                                                      const InlineKeyboard* keyboard, int64_t except,
                                                                      bool textIfFails) {
    std::vector<PendingApproval::AdminMessage> out;
    std::string fileId;  // once uploaded, the rest are sent Telegram's copy
    for (const auto& admin : storage_.people.admins()) {
        if (admin.telegramId == except) continue;
        Message sent;
        bool ok;
        if (fileId.empty()) {
            ok = ctx.telegram().sendPhotoFile(admin.telegramId, path, caption, keyboard, &sent);
            if (ok && !sent.photos.empty()) fileId = sent.photos.back().fileId;
        } else {
            ok = ctx.telegram().sendPhotoById(admin.telegramId, fileId, caption, keyboard, &sent);
        }
        if (ok) {
            out.push_back({admin.telegramId, sent.messageId, true});
            continue;
        }
        ctx.log().warning("Couldn't send an admin a photo");
        if (textIfFails && ctx.telegram().sendMessage(admin.telegramId, caption, keyboard, &sent)) {
            out.push_back({admin.telegramId, sent.messageId, false});
        }
    }
    return out;
}

void InviteFlows::tellOtherAdmins(Context& ctx, const std::string& text, const std::string& photoPath) {
    const int64_t me = ctx.sender().userId;
    if (!photoPath.empty()) {
        photoToAdmins(ctx, photoPath, text, nullptr, me, true);
        return;
    }
    for (const auto& admin : storage_.people.admins()) {
        if (admin.telegramId == me) continue;
        if (!ctx.telegram().sendMessage(admin.telegramId, text)) ctx.log().warning("Couldn't tell an admin about a change");
    }
}

std::string InviteFlows::askText(const PendingApproval& request) const {
    const std::string child = childName();
    const std::string who = labelFor(request, storage_.people);
    switch (request.kind) {
        case Kind::Name:
            return who + " wants to change their name from " + who + " to " + request.details.name + ". Approve?";
        case Kind::Photo:
            return storage_.hasContactPhoto(request.contactNumber)
                       ? "After: " + who + " wants to change their photo to this one. Approve?"
                       : who + " wants to add this photo. Approve?";
        case Kind::Join:
            break;
    }
    switch (request.role) {
        case InviteRole::Contact: {
            std::string text = who + " has finished setting up. Approve?\n\nWhat " + child + " calls them: " + who +
                               "\nTelegram name: " + request.telegramName +
                               "\nTime zone: " + timezonePicker::describe(request.details.timezone) +
                               "\nSleep hours: " + sleepHours(request.details.sleepStart, request.details.sleepEnd);
            if (!request.hasPhoto) text += "\nPhoto: I couldn't download it. They can send it again with /me.";
            return text;
        }
        case InviteRole::Monitor:
            return who + " wants to be a monitor and get copies of " + child + "'s voice notes. Approve?";
        case InviteRole::Admin:
            return who + " wants to be an admin of " + child + "'s box. Approve?";
    }
    return who + ". Approve?";
}

void InviteFlows::askAdmins(Context& ctx, PendingApproval& request, const std::string& intro) {
    const std::string base = std::string(kApprovePrefix) + ":" + std::to_string(request.id) + ":";
    const InlineKeyboard keyboard = {{InlineButton{"Yes", base + "y"}, InlineButton{"No", base + "n"}}};
    std::string text = intro + askText(request);

    std::string photo;
    if (request.kind == Kind::Photo || (request.kind == Kind::Join && request.hasPhoto)) {
        photo = paths::pendingPhoto(request.id);
    }
    if (request.kind == Kind::Photo && storage_.hasContactPhoto(request.contactNumber)) {
        // The old photo first, then the new one with the question and buttons.
        photoToAdmins(ctx, paths::contactPhoto(request.contactNumber),
                      intro + "Before: " + labelFor(request, storage_.people) + "'s photo now.", nullptr, 0, false);
        text = askText(request);
    }

    if (!photo.empty()) {
        for (const auto& m : photoToAdmins(ctx, photo, text, &keyboard, 0, true)) request.adminMessages.push_back(m);
        return;
    }
    for (const auto& admin : storage_.people.admins()) {
        Message sent;
        if (ctx.telegram().sendMessage(admin.telegramId, text, &keyboard, &sent)) {
            request.adminMessages.push_back({admin.telegramId, sent.messageId, false});
        } else {
            ctx.log().warning("Couldn't ask an admin to approve something");
        }
    }
}

void InviteFlows::closeAdminMessages(Context& ctx, const PendingApproval& request, const std::string& text,
                                     int64_t you, const std::string& byYou) {
    // The admin who answered sees theirs change first.
    for (int pass = 0; pass < 2; ++pass) {
        for (const auto& m : request.adminMessages) {
            const bool theirs = you != 0 && m.chatId == you;
            if (theirs != (pass == 0)) continue;
            const std::string& t = theirs && !byYou.empty() ? byYou : text;
            const bool ok = m.isPhoto ? ctx.telegram().editMessageCaption(m.chatId, m.messageId, t)
                                      : ctx.telegram().editMessageText(m.chatId, m.messageId, t);
            if (!ok) ctx.log().warning("Couldn't update an admin's approval message");
        }
    }
}

void InviteFlows::forget(const PendingApproval& request) {
    if (request.hasPhoto) storage_.files().removeFile(paths::pendingPhoto(request.id));
    pending_.remove(request.id);
}

// ---------------------------------------------------------------------------
// New people

bool InviteFlows::submit(Context& ctx, PendingApproval request, const std::string& inviteCode) {
    const uint32_t id = pending_.save(request);
    if (id == 0) {
        ctx.log().warning("Couldn't save a request for approval");
        return false;
    }
    request.id = id;
    invites_.remove(inviteCode);

    // Downloaded now, so admins see the photo the box will show.
    if (request.role == InviteRole::Contact && !request.photoFileId.empty()) {
        request.hasPhoto = ctx.telegram().downloadFile(request.photoFileId, paths::pendingPhoto(id));
        if (!request.hasPhoto) ctx.log().warning("Couldn't download a new contact's photo");
    }

    const std::string child = childName();
    const std::string who = labelFor(request, storage_.people);
    ctx.reply("Thanks" + (request.role == InviteRole::Contact ? ", " + who : std::string()) + "! " + child +
              "'s parents now need to approve you. I'll message you as soon as they have.");

    askAdmins(ctx, request);
    pending_.save(request);
    ctx.log().info(std::string("A new ") + toString(request.role) + " finished setting up and is waiting for approval");
    return true;
}

bool InviteFlows::addSelf(Context& ctx, Contact contact, const std::string& photoFileId) {
    const std::string child = childName();
    People& people = storage_.people;
    if (!ctx.sender().roles.isAdmin()) {
        ctx.reply("Only admins can add themselves without an invite link.");
        return true;
    }
    if (people.isContact(contact.telegramId)) {
        ctx.reply("You're already a contact on " + child + "'s box. Send /me to change your details.");
        return true;
    }
    if (contactsFull(ctx)) return true;
    const uint32_t number = people.addContact(contact);
    if (number == 0) {
        ctx.reply("Sorry, I couldn't save your details. Please send your photo again in a minute.");
        return false;
    }
    std::string photo;
    if (!photoFileId.empty() && ctx.telegram().downloadFile(photoFileId, paths::contactPhoto(number))) {
        photo = paths::contactPhoto(number);
    } else {
        ctx.log().warning("Couldn't download an admin's photo");
        ctx.reply("I couldn't download your photo. You can send it again with /me.");
    }
    ctx.reply("You're on " + child + "'s box now, as " + contact.name + ". " + child +
              " can send you voice notes any time.\n\nTo change your name, time zone, sleep hours or photo, send /me.");
    tellOtherAdmins(ctx, firstNameOf(ctx.sender()) + " added themselves to " + child + "'s box as " + contact.name + ".",
                    photo);
    ctx.log().info("An admin added themselves as contact " + std::to_string(number));
    return true;
}

void InviteFlows::decideJoin(Context& ctx, PendingApproval& request, bool yes) {
    const std::string child = childName();
    const std::string who = labelFor(request, storage_.people);
    People& people = storage_.people;

    if (yes) {
        bool added = false;
        std::string welcome;
        switch (request.role) {
            case InviteRole::Contact: {
                Contact existing;
                if (people.findContactByTelegramId(request.userId, existing)) {
                    added = true;  // already approved some other way
                    break;
                }
                if (people.contacts().size() >= People::kMaxContacts) {
                    ctx.popup("The box already has the most contacts it can hold. Remove one first.");
                    return;
                }
                Contact c = request.details;
                c.telegramId = request.userId;
                const uint32_t number = people.addContact(c);
                added = number != 0;
                if (added && !(request.hasPhoto && storage_.files().renameFile(paths::pendingPhoto(request.id),
                                                                              paths::contactPhoto(number)))) {
                    ctx.log().warning("A new contact was approved without a photo");
                    ctx.reply("I couldn't get " + who + "'s photo. They can send it again with /me.");
                }
                welcome = "You're all set. Send " + child +
                          " a voice note any time.\n\nTo change your name, time zone, sleep hours or photo, send /me.";
                break;
            }
            case InviteRole::Monitor:
                if (!people.isMonitor(request.userId) && people.monitors().size() >= People::kMaxMonitors) {
                    ctx.popup("The box already has the most monitors it can hold. Remove one first.");
                    return;
                }
                added = people.addMonitor(Person{request.userId, request.details.name});
                welcome = "You're all set. While monitoring is switched on, you'll get copies of " + child +
                          "'s voice notes.";
                if (storage_.settings.monitorMode() == MonitorMode::Off) welcome += " It's switched off at the moment.";
                break;
            case InviteRole::Admin:
                if (!people.isAdmin(request.userId) && people.admins().size() >= People::kMaxAdmins) {
                    ctx.popup("The box already has the most admins it can hold. Remove one first.");
                    return;
                }
                added = people.addAdmin(Person{request.userId, request.details.name});
                welcome = "You're now an admin of " + child + "'s box. Send /help to see what you can do.";
                break;
        }
        if (!added) {
            ctx.popup("Sorry, I couldn't save that. Try again in a minute.");
            return;
        }
        if (!ctx.telegram().sendMessage(request.userId, welcome)) {
            ctx.log().warning("Couldn't tell someone they'd been approved");
        }
    } else if (!ctx.telegram().sendMessage(request.userId, "Sorry, " + child + "'s parents didn't approve this.")) {
        ctx.log().warning("Couldn't tell someone they weren't approved");
    }

    // Turned down: their photo and everything else kept for them goes.
    forget(request);
    ctx.log().info(std::string(yes ? "Approved" : "Turned down") + " a new " + toString(request.role));

    // For a new admin this is also how the other admins are told.
    std::string outcome;
    if (yes && request.role == InviteRole::Admin) {
        outcome = who + " is now an admin, approved by ";
    } else {
        outcome = who + (yes ? " was approved by " : " was turned down by ");
    }
    closeAdminMessages(ctx, request, outcome + firstNameOf(ctx.sender()) + ".", ctx.sender().userId, outcome + "you.");
    ctx.popup(yes ? "Approved" : "Turned down");
}

// ---------------------------------------------------------------------------
// Name and photo changes

InviteFlows::ChangeResult InviteFlows::changeName(Context& ctx, const Contact& contact, const std::string& name) {
    PendingApproval waiting;
    const bool hasWaiting = pending_.findChange(contact.telegramId, Kind::Name, waiting);
    if (name == contact.name) {
        // Back to the name they have: anything waiting is no longer wanted.
        if (hasWaiting) {
            closeAdminMessages(ctx, waiting, contact.name + " changed their mind, so this has been withdrawn.");
            forget(waiting);
        }
        return ChangeResult::Saved;
    }
    if (ctx.sender().roles.isAdmin()) {
        Contact c = contact;
        c.name = name;
        if (!storage_.people.updateContact(c)) return ChangeResult::Failed;
        if (hasWaiting) forget(waiting);
        tellOtherAdmins(ctx, firstNameOf(ctx.sender()) + " changed their name on " + childName() + "'s box from " +
                                 contact.name + " to " + name + ".");
        ctx.log().info("Admin contact " + std::to_string(contact.number) + " changed their name");
        return ChangeResult::Saved;
    }
    PendingApproval request;
    request.kind = Kind::Name;
    request.details.name = name;
    return submitChange(ctx, contact, request);
}

InviteFlows::ChangeResult InviteFlows::changePhoto(Context& ctx, const Contact& contact, const std::string& fileId) {
    if (ctx.sender().roles.isAdmin()) {
        const std::string path = paths::contactPhoto(contact.number);
        if (!ctx.telegram().downloadFile(fileId, path)) {
            ctx.log().warning("Couldn't download a contact's new photo");
            return ChangeResult::Failed;
        }
        PendingApproval waiting;
        if (pending_.findChange(contact.telegramId, Kind::Photo, waiting)) forget(waiting);
        tellOtherAdmins(ctx, firstNameOf(ctx.sender()) + " changed their photo on " + childName() + "'s box.", path);
        ctx.log().info("Admin contact " + std::to_string(contact.number) + " changed their photo");
        return ChangeResult::Saved;
    }
    PendingApproval request;
    request.kind = Kind::Photo;
    request.photoFileId = fileId;
    return submitChange(ctx, contact, request);
}

InviteFlows::ChangeResult InviteFlows::submitChange(Context& ctx, const Contact& contact, PendingApproval request) {
    request.role = InviteRole::Contact;
    request.userId = contact.telegramId;
    request.contactNumber = contact.number;
    request.createdAt = ctx.now();

    // A newer change to the same thing replaces one that's still waiting.
    PendingApproval old;
    const bool hadOld = pending_.findChange(contact.telegramId, request.kind, old);

    const uint32_t id = pending_.save(request);
    if (id == 0) {
        ctx.log().warning("Couldn't save a change for approval");
        return ChangeResult::Failed;
    }
    request.id = id;
    if (request.kind == Kind::Photo) {
        if (!ctx.telegram().downloadFile(request.photoFileId, paths::pendingPhoto(id))) {
            ctx.log().warning("Couldn't download a contact's new photo");
            pending_.remove(id);
            if (hadOld) pending_.save(old);  // the one that was waiting still stands
            return ChangeResult::Failed;
        }
        request.hasPhoto = true;
    }
    if (hadOld) {
        closeAdminMessages(ctx, old, contact.name + " sent a newer " + (request.kind == Kind::Name ? "name" : "photo") +
                                         ", so this one has been replaced.");
        if (old.hasPhoto) storage_.files().removeFile(paths::pendingPhoto(old.id));
    }

    askAdmins(ctx, request);
    pending_.save(request);
    ctx.log().info("Contact " + std::to_string(contact.number) + "'s new " +
                   (request.kind == Kind::Name ? "name" : "photo") + " is waiting for approval");
    return ChangeResult::Waiting;
}

void InviteFlows::decideChange(Context& ctx, PendingApproval& request, bool yes) {
    const std::string child = childName();
    People& people = storage_.people;
    Contact c;
    if (!people.findContact(request.contactNumber, c) || c.telegramId != request.userId) {
        closeAdminMessages(ctx, request, "This contact is no longer on " + child + "'s box.");
        forget(request);
        ctx.popup("They're no longer on the box.");
        return;
    }
    const std::string who = c.name;
    const std::string what = whatChanged(request);

    if (yes) {
        if (request.kind == Kind::Name) {
            for (const auto& other : people.contacts()) {
                if (other.number != c.number && lower(other.name) == lower(request.details.name)) {
                    ctx.popup("Someone else on the box is already called " + other.name + ".");
                    return;
                }
            }
            c.name = request.details.name;
            if (!people.updateContact(c)) {
                ctx.popup("Sorry, I couldn't save that. Try again in a minute.");
                return;
            }
        } else if (!request.hasPhoto ||
                   !storage_.files().renameFile(paths::pendingPhoto(request.id), paths::contactPhoto(c.number))) {
            ctx.popup("Sorry, I couldn't save that. Try again in a minute.");
            return;
        }
        const std::string text = child + "'s parents have approved your new " +
                                 (request.kind == Kind::Name ? "name" : "photo") + ".";
        if (!ctx.telegram().sendMessage(request.userId, text)) ctx.log().warning("Couldn't tell a contact their change was approved");
    } else if (!ctx.telegram().sendMessage(request.userId, child + "'s parents didn't approve your change.")) {
        ctx.log().warning("Couldn't tell a contact their change wasn't approved");
    }

    // Approved: the new photo has been moved into place. Turned down: it's deleted.
    forget(request);
    ctx.log().info(std::string(yes ? "Approved" : "Turned down") + " contact " + std::to_string(c.number) + "'s new " +
                   (request.kind == Kind::Name ? "name" : "photo"));
    const std::string outcome = who + "'s " + what + (yes ? " was approved by " : " was turned down by ");
    closeAdminMessages(ctx, request, outcome + firstNameOf(ctx.sender()) + ".", ctx.sender().userId, outcome + "you.");
    ctx.popup(yes ? "Approved" : "Turned down");
}

// ---------------------------------------------------------------------------
// Answers

void InviteFlows::onApproveButton(Context& ctx, const std::string& data) {
    // data is "<id>:y" or "<id>:n"
    const size_t colon = data.find(':');
    uint64_t id = 0;
    const std::string answer = colon == std::string::npos ? "" : data.substr(colon + 1);
    PendingApproval request;
    if (colon == std::string::npos || !text::parseUint(data.substr(0, colon), id) || (answer != "y" && answer != "n") ||
        !pending_.find(static_cast<uint32_t>(id), request)) {
        ctx.popup(kAlreadyAnswered);
        // A photo has a caption rather than text.
        if (!ctx.editButtonMessage(kAlreadyAnswered)) {
            ctx.telegram().editMessageCaption(ctx.sender().chatId, ctx.buttonMessageId(), kAlreadyAnswered);
        }
        return;
    }
    if (request.isChange()) {
        decideChange(ctx, request, answer == "y");
    } else {
        decideJoin(ctx, request, answer == "y");
    }
}

// ---------------------------------------------------------------------------
// Reminders, running out, and tidying

void InviteFlows::remind(Context& ctx, PendingApproval& request, int64_t now) {
    askAdmins(ctx, request, "Reminder: nobody has answered this yet. If nobody does by tomorrow, it runs out.\n\n");
    request.remindedAt = now;
    pending_.save(request);
    ctx.log().info("Reminded admins about a request waiting for approval");
}

void InviteFlows::expire(Context& ctx, const PendingApproval& request) {
    const std::string child = childName();
    const std::string who = labelFor(request, storage_.people);
    std::string forAdmins, forThem;
    if (request.isChange()) {
        forAdmins = "Nobody answered within 7 days, so " + who + "'s " + whatChanged(request) +
                    " wasn't used. They've been told they can try again.";
        forThem = child + "'s parents didn't approve your new " + (request.kind == Kind::Name ? "name" : "photo") +
                  ", so it hasn't changed. You can try again with /me.";
    } else {
        forAdmins = "Nobody answered within 7 days, so " + who +
                    "'s request ran out. They've been told to ask for a new invite link.";
        forThem = child + "'s parents didn't approve or turn down your request within a week, so it has run out. "
                  "If you'd still like to send voice notes to " + child + ", ask the family for a new invite link.";
    }
    closeAdminMessages(ctx, request, forAdmins);
    if (!ctx.telegram().sendMessage(request.userId, forThem)) ctx.log().warning("Couldn't tell someone their request ran out");
    forget(request);
    ctx.log().info(std::string("A ") + (request.isChange() ? "change" : "new contact") +
                   " ran out after 7 days with no answer");
}

void InviteFlows::checkWaiting(Context& ctx) {
    const int64_t now = ctx.now();
    if (now == 0) return;  // nothing runs out until the clock is set
    if (lastCheck_ != 0 && now >= lastCheck_ && now - lastCheck_ < kCheckEverySeconds) return;
    lastCheck_ = now;

    std::set<std::string> keep;
    for (PendingApproval request : pending_.all()) {
        if (canExpire(request)) {
            if (request.createdAt == 0) {
                // Sent before the clock was set: count from now.
                request.createdAt = now;
                pending_.save(request);
            } else if (now - request.createdAt >= kExpireAfterSeconds) {
                expire(ctx, request);
                continue;
            } else if (now - request.createdAt >= kRemindAfterSeconds && request.remindedAt == 0) {
                remind(ctx, request, now);
            }
        }
        if (request.hasPhoto) keep.insert(std::to_string(request.id) + ".jpg");
    }

    // Photos no request needs any more (one dropped because the list was full,
    // or a download cut off by a restart).
    for (const auto& name : storage_.files().listDir(paths::kPendingDir)) {
        if (!keep.count(name)) storage_.files().removeFile(std::string(paths::kPendingDir) + "/" + name);
    }
}

}  // namespace fvb
