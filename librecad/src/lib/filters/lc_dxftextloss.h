// SPDX-License-Identifier: GPL-2.0-or-later
#ifndef LC_DXFTEXTLOSS_H
#define LC_DXFTEXTLOSS_H

#include <cstdint>
#include <initializer_list>
#include <utility>

namespace lc::dxftextloss {
// An unavailable snapshot is distinct from observing no loss. Neither latter
// result certifies all text or a compatible code-page mapping as lossless.
enum class Observation { Unavailable, NoLossObserved, LossObserved };

template <class Snapshot, class Issue>
Issue issueType(std::uint64_t (Snapshot::*)(Issue) const noexcept);

template <class Reader,
          class Snapshot = decltype(std::declval<const Reader &>().getTextReadObservations()),
          class Issue = decltype(issueType(&Snapshot::issueCount)),
          class = decltype(Issue::InvalidUtf8, Issue::UndefinedByteSequence,
                           Issue::ReplacedSource, Issue::DiscardedSource,
                           Issue::MalformedEscape, Issue::UnrepresentedEscape,
                           Issue::InvalidUnicodeOutput, Issue::MalformedUtf16)>
Observation observe(const Reader &reader, int) {
  const auto snapshot = reader.getTextReadObservations();
  for (const auto issue : {Issue::InvalidUtf8, Issue::UndefinedByteSequence,
                           Issue::ReplacedSource, Issue::DiscardedSource,
                           Issue::MalformedEscape, Issue::UnrepresentedEscape,
                           Issue::InvalidUnicodeOutput, Issue::MalformedUtf16})
    if (snapshot.issueCount(issue) != 0u) return Observation::LossObserved;
  return Observation::NoLossObserved;
}
template <class Reader>
Observation observe(const Reader &, long) { return Observation::Unavailable; }
} // namespace lc::dxftextloss

#endif
