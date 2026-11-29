#include "app/settings/Copies.h"

#include <cctype>

#include "app/Names.h"
#include "app/storage/TextRecord.h"

namespace fvb {
namespace copies {

const char* label(CopyMode mode) {
    switch (mode) {
        case CopyMode::Off: return "Off";
        case CopyMode::SentOnly: return "Sent only";
        case CopyMode::ReceivedOnly: return "Received only";
        case CopyMode::All: return "All";
        case CopyMode::NotChosen: break;
    }
    return "Not chosen yet";
}

bool parse(const std::string& typed, CopyMode& out) {
    std::string w = text::trim(typed);
    for (char& c : w) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    if (w == "off" || w == "none") out = CopyMode::Off;
    else if (w == "sent" || w == "sent only") out = CopyMode::SentOnly;
    else if (w == "received" || w == "received only") out = CopyMode::ReceivedOnly;
    else if (w == "all" || w == "both") out = CopyMode::All;
    else return false;
    return true;
}

std::string question(const std::string& child) {
    return "Which of " + possessive(child) + " voice notes would you like a copy of?\n\nSent only: the ones " + child +
           " sends.\nReceived only: the ones " + child + " receives.\nAll: both.\nOff: none.\n\n"
           "Each admin chooses their own, and you can change it any time with /copies. You never get a copy of a "
           "voice note between " + child + " and you.";
}

std::string confirmation(const std::string& child, CopyMode mode) {
    switch (mode) {
        case CopyMode::Off: return "You won't get copies of " + possessive(child) + " voice notes.";
        case CopyMode::SentOnly: return "You'll now get a copy of each voice note " + child + " sends.";
        case CopyMode::ReceivedOnly: return "You'll now get a copy of each voice note " + child + " receives.";
        case CopyMode::All: return "You'll now get a copy of all of " + possessive(child) + " voice notes.";
        case CopyMode::NotChosen: break;
    }
    return "";
}

}  // namespace copies
}  // namespace fvb
