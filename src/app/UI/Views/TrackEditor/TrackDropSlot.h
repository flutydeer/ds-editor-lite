#pragma once

struct TrackDropSlot {
    enum class Kind { ExistingTrack, Append };
    Kind kind = Kind::ExistingTrack;
    // The append row sits immediately after the last track.
    int trackIndex = -1;
    int snappedTick = 0;
};
