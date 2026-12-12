#pragma once
// Several selected ranges at once (M8): the operations that work on all of them, each one undo step.
#include "AudioDocument.h"

namespace wuv
{
// The ranges joined end to end (Copy / Cut with several ranges); one-channel ranges keep both channels
Buffer joinRanges (const Buffer&, const std::vector<Selection>&);
// Runs fn on each range (its own audio, its channel mask), as one edit; the ranges stay selected
bool processRanges (AudioDocument&, const std::string& name, const std::vector<Selection>&,
                    const std::function<void (Buffer&, int mask)>& fn);
// Removes every range, as one edit; markers after each removed part move back by it; the cursor goes to the first
bool deleteRanges (AudioDocument&, const std::string& name, const std::vector<Selection>&);
// A region for each range ("Region 3", "Region 4"...), as one marker edit
void regionsFromRanges (AudioDocument&, const std::vector<Selection>&);
} // namespace wuv
