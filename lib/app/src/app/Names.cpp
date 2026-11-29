#include "app/Names.h"

namespace fvb {

std::string possessive(const std::string& name) {
    if (!name.empty() && (name.back() == 's' || name.back() == 'S')) return name + "'";
    return name + "'s";
}

}  // namespace fvb
