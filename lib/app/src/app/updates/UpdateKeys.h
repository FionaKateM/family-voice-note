#pragma once

// Names of the update records kept in internal memory (NVS), shared by Updates
// and UpdateTrial. NVS keys are 15 characters at most.

namespace fvb {
namespace updatekeys {

// Written just before restarting into a new version: the version it's going
// to, the version it was on, and who asked (Updates::finish). Read and removed
// by Updates::afterStart once the box has reached Telegram again.
constexpr const char* kInstalling = "upd_installing";
// The version on trial and how many times it has started (UpdateTrial).
constexpr const char* kTrial = "upd_trial";
// Why the box went back to the previous version (UpdateTrial::Reason), for
// the previous version to tell admins.
constexpr const char* kWhyBack = "upd_why";
// A version that was installed and didn't work. It's never offered again.
constexpr const char* kBadVersion = "upd_bad";

}  // namespace updatekeys
}  // namespace fvb
