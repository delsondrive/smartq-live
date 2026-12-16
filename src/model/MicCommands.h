#pragma once

#include "model/CommandLayer.h"

namespace sqlive::model {

// The commands on live mics: the band's mic roles, a rig's inputs, and a song's autotune.
//   micRole.add {name}                         -> the new id; names are unique among all the band's roles
//   micRole.set {roleId, name?, colour?}
//   micRole.remove {roleId}                    also drops it from every rig's inputs and mixes and every song's autotune
//   input.add {rigId, roleId, channel}         a role at most once per rig; channel 1 to 1024
//   input.set {rigId, roleId, channel?, gainDb?, levelDb?}     gain -24 to 24 dB
//   input.remove {rigId, roleId}               the role and its songs' autotune stay
//   autotune.add {songId, micRoleId, from?}    the song's own key and scale, the rest as the song `from` has it (else the defaults)
//   autotune.set {songId, micRoleId, autotune}
//   autotune.remove {songId, micRoleId}
//   autotune.applyToAll {songId, micRoleId}    every control but key, scale and notes, into every song that has one for the mic
// A mic's effects are effects.* with rigId and micRoleId (EffectCommands.h); its mix is mix.setLevel / mix.setPan.
// Refused, in plain sentences: "A band can have up to 4 mics.", "A band can have up to 64 roles.", "A rig can have up to 4 mic
// inputs.", "<mic> already has an input in this rig.", "That mic no longer exists.", "That mic input no longer exists.",
// "That song already has autotune for <mic>.", "That autotune no longer exists.".
void registerMicCommands(CommandLayer&);

}  // namespace sqlive::model
