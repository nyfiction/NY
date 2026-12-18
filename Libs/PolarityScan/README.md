# PolarityScan

Which tracks of a multi-mic recording (a drum kit's kick, snare, toms, overheads) to turn upside down so they add up in
the low end instead of cancelling. Pure analysis: no threads, no files, no allocation after `start()`.

Feed it every track's samples lined up in time. It band-limits each one to the drums' body (about 50-800 Hz), weights
up the frames where the kit hits, gathers the covariance of every pair, and picks the signs that make the band's sum
loudest (all combinations up to 16 tracks; one track at a time beyond). The reference track stays as it is. Per track
it proposes Normal or Inverted, for a stereo track whose two sides are clearly opposite which one side to flip, how
sure it is (correlation with the rest of the kit), how much low end the proposal gains, and whether there was enough
signal.

1.1.0 level-matches every track; 1.2.0 reads each track's time offset from the reference; 1.3.0 ("two levels"):
with a reference, short-time spectra find how much of each track is the same sound as the reference, its own offset
from the shared attacks, and its polarity there. 1.4.0: every stereo track's two sides are judged against each other
by the same two levels (their own offset first, so a spaced pair is fine), the reference's too: a reference whose
sides are upside down against each other gets a one-side flip of its own (its side that disagrees with most of the
other tracks), and the others are judged as if it were fixed. `PairWatch` does the sides check for one stereo track
on its own, live (no reference, no other tracks; it remembers about 8 s of sound). 1.5.0: a track's own hits (moments
it suddenly gets much louder against the reference than usual, ended by another drum's hit) are summed apart; with
four of them they alone decide its polarity (`TrackResult::ownHits`, `fromOwnHits`), so a tom mic that is mostly
other drums' spill is judged by its tom.

Plain C++20; its FFT is Signalsmith Linear's (MIT). Tests (a synthetic kit): build this folder on its own and run `PolarityScanTests`. MIT.
