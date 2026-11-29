#pragma once

#include <string>

#include "app/storage/People.h"

namespace fvb {

// The words for an admin's copies setting (section 11 of the requirements),
// shared by admin setup, the /settings menu, /copies and the question sent to
// admins who haven't chosen.
namespace copies {

// "Off", "Sent only", "Received only", "All" or "Not chosen yet".
const char* label(CopyMode mode);
// Reads "off", "sent", "received" or "all" (and a few other ways of saying
// them). False for anything else.
bool parse(const std::string& typed, CopyMode& out);
// "Which of Child's voice notes would you like a copy of? ..." with what each
// choice means.
std::string question(const std::string& child);
// What an admin is told once they've chosen, e.g. "You'll now get a copy of
// each voice note Child sends."
std::string confirmation(const std::string& child, CopyMode mode);

}  // namespace copies
}  // namespace fvb
