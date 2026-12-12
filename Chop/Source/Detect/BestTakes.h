// Repeated takes (2.17.0, the owner: "when two identical-pitch notes of the same type are found, Chop will select one
// of them to use: preferably the longer one and the more stable one. Basic assumption: someone sang/played the same
// note again because the first time wasn't good enough, so if there's doubt - choose the later-recorded note").
//
// Among the long takes of one kind at one pitch (a chord: the same notes; a slide: the same target), one is kept and
// the others are left out, with a reason naming the kept one ("another take of E3 long is kept (at 12.3 s)"). They stay in
// the list's LEFT OUT part, so one can be taken back (X). Short notes are never weeded (the owner: a bass's repeated
// short plucks are played in turn), nor Drums, nor a zone file's notes (Chop chose those already), nor generated ones.
//
// Which one: the later take, unless an earlier one is clearly better - 25 % longer and no less steady (its pitch
// spread at most 3 c wider), or clearly steadier (5 c narrower) and at least 80 % as long. Steadiness = the spread
// (standard deviation, cents) of the pitch readings after the note's first 20 %, up to where it leaves its pitch;
// a vibrato, chord, slide... is compared by length only.

#pragma once

#include "../Core.h"

namespace sc
{
// Leaves out the weaker repeats in `a` (notes already left out are not weighed). Returns how many were left out.
int leaveOutRepeats (Analysis& a);

// The pitch spread used above (cents; -1 = too few readings).
double pitchSpreadCents (const Note&, double rate);

inline constexpr const char* repeatReasonPrefix = "another take of ";
} // namespace sc
