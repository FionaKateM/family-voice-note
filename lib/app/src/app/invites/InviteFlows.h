#pragma once

#include <cstdint>
#include <memory>
#include <string>

#include "app/bot/Bot.h"
#include "app/invites/InviteStore.h"
#include "app/invites/PendingStore.h"
#include "hal/Random.h"

namespace fvb {

// Adding people to the box (section 10 of the requirements):
//
//   /addcontact, /addmonitor, /addadmin   an admin gets an invite link to pass on
//   the invite link                       starts that person's setup conversation
//   approval                              every admin gets "Approve? [Yes] [No]"
//   /me                                   contacts change their own details
//   name and photo changes                every admin gets "Approve? [Yes] [No]"
//
// A new contact's photo is downloaded when they finish setup, so admins see it
// in the "Approve?" message. A new name or photo from /me is kept separately
// (the photo in /pending on the card) until an admin answers; the box keeps
// showing the old ones until then. Both kinds of approval send every admin a
// reminder after 6 days with no answer, and run out after 7: anything new is
// deleted and the contact is told.
//
// An admin can add themselves as a contact from /addcontact, with no invite
// link and no approval, and their own name and photo changes save straight
// away. The other admins are told, with no buttons.
//
// Contact setup asks what the child calls them, their country and time zone,
// their sleep hours and their photo, then shows the notice that parents may hear
// their voice notes. Monitor and admin setup explain what the role means and
// ask them to join.
//
// Someone whose setup was stopped, or forgotten after a week with no reply,
// isn't ignored if they come back: they're told to tap their link again or to
// ask for a new one. Someone waiting for approval is told so. A contact an
// admin removed is told "This box isn't taking voice notes from you at the
// moment", at most once a day.
//
// Create one after the Bot; it registers its commands, buttons and
// conversations with it. Both must stay alive together.
class InviteFlows {
public:
    // Letters and digits; 20 of them is about 119 bits, far too many to guess.
    static constexpr size_t kCodeLength = 20;
    // Longest name a contact can choose, in characters.
    // What fits at full size on the contacts list (tried on the device, 29 Nov:
    // 14 characters fit, 17 didn't). Longer names already saved still show,
    // just smaller or cut short.
    static constexpr size_t kMaxNameLength = 14;
    // How wide a photo to ask Telegram for (the Core2 screen is 320 pixels wide).
    static constexpr int kPhotoWidth = 320;

    InviteFlows(Bot& bot, Storage& storage, SettingsStore& store, Random& random);
    ~InviteFlows();

    InviteStore& invites() { return invites_; }
    // Sends the admin an invite link for the role, as /addmonitor and /addadmin
    // do. Also used by the /settings menu.
    void makeInvite(Context& ctx, InviteRole role);
    // /addcontact, and Add in the /settings Contacts menu: an admin who isn't a
    // contact yet is asked "Me or Someone else?", anyone else gets an invite link.
    void addContact(Context& ctx);

    // How long a new contact, or a name or photo change, waits for an answer
    // before every admin is reminded, and before it runs out.
    static constexpr int64_t kRemindAfterSeconds = 6 * 24 * 60 * 60;
    static constexpr int64_t kExpireAfterSeconds = 7 * 24 * 60 * 60;
    // How often the timer looks for requests to remind about or run out.
    static constexpr int64_t kCheckEverySeconds = 60;
    // Sends reminders and runs out requests that are due, and deletes photos in
    // /pending that no request needs. Runs from the bot's timer; public for tests.
    void checkWaiting(Context& ctx);
    PendingStore& pending() { return pending_; }

    // Conversation names. Saved with conversations, so never change them.
    static constexpr const char* kContactSetup = "contact_setup";
    static constexpr const char* kMonitorSetup = "monitor_setup";
    static constexpr const char* kAdminSetup = "admin_setup";
    static constexpr const char* kMe = "me";

private:
    class ContactDetails;
    class JoinRole;
    friend class ContactDetails;
    friend class JoinRole;

    std::string newCode();
    bool onStartLink(Context& ctx, const std::string& code);
    bool onStranger(Context& ctx);
    void onApproveButton(Context& ctx, const std::string& data);
    void onAddContactButton(Context& ctx, const std::string& data);
    // True (and tells the admin) if the box has no room for another contact.
    bool contactsFull(Context& ctx);

    // The pieces of approval (Approvals.cpp).
    void decideJoin(Context& ctx, PendingApproval& request, bool yes);
    void decideChange(Context& ctx, PendingApproval& request, bool yes);
    // Sends every admin the "Approve?" message for a request, with Yes and No
    // buttons, and adds the messages to request.adminMessages. `intro` goes
    // before the usual text (used for the reminder).
    void askAdmins(Context& ctx, PendingApproval& request, const std::string& intro = "");
    std::string askText(const PendingApproval& request) const;
    // Changes every admin's message for the request and removes its buttons.
    // `you` is who answered, if anyone: their message says `byYou` instead.
    void closeAdminMessages(Context& ctx, const PendingApproval& request, const std::string& text,
                            int64_t you = 0, const std::string& byYou = "");
    // Removes the request and its photo on the card.
    void forget(const PendingApproval& request);
    void remind(Context& ctx, PendingApproval& request, int64_t now);
    void expire(Context& ctx, const PendingApproval& request);
    // Sends a photo from the card to every admin except `except`, uploading it
    // once and then sending Telegram's copy. If a photo can't be sent and
    // `textIfFails`, the caption goes as text instead. Returns what each admin
    // was sent.
    std::vector<PendingApproval::AdminMessage> photoToAdmins(Context& ctx, const std::string& path,
                                                             const std::string& caption,
                                                             const telegram::InlineKeyboard* keyboard,
                                                             int64_t except, bool textIfFails);
    void tellOtherAdmins(Context& ctx, const std::string& text, const std::string& photoPath = "");

    // A contact's name or photo from /me. Saved straight away for an admin,
    // otherwise kept waiting for approval.
    enum class ChangeResult { Saved, Waiting, Failed };
    ChangeResult changeName(Context& ctx, const Contact& contact, const std::string& name);
    ChangeResult changePhoto(Context& ctx, const Contact& contact, const std::string& fileId);
    ChangeResult submitChange(Context& ctx, const Contact& contact, PendingApproval request);
    // An admin finished setting themselves up as a contact.
    bool addSelf(Context& ctx, Contact contact, const std::string& photoFileId);

    // Setup finished: saves the request and asks every admin to approve it.
    // Returns false if it couldn't be saved.
    bool submit(Context& ctx, PendingApproval request, const std::string& inviteCode);
    // A setup conversation was forgotten after a week: remember to tell them.
    void setupTimedOut(const ConversationState& state, int64_t now);
    void tidy(int64_t now);

    std::string childName() const;

    Bot& bot_;
    Storage& storage_;
    Random& random_;
    InviteStore invites_;
    PendingStore pending_;
    std::unique_ptr<ContactDetails> contactSetup_;
    std::unique_ptr<ContactDetails> me_;
    std::unique_ptr<JoinRole> monitorSetup_;
    std::unique_ptr<JoinRole> adminSetup_;
    int64_t lastCheck_ = 0;
};

}  // namespace fvb
