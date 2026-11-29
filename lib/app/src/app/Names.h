#pragma once

#include <string>

namespace fvb {

// A name made possessive, for the box's screens and the bot's messages
// (requirements section 9): "Granny's", but a name ending in s or S gets just
// an apostrophe, "Dennis'" and "JAMES'". Every possessive made from a name
// (the child's or a contact's) goes through this, so the rule is in one place.
std::string possessive(const std::string& name);

}  // namespace fvb
