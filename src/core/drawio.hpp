// SPDX-License-Identifier: MIT
// The blast radius as a draw.io diagram: the changed nodes red, then orange and yellow by distance.
#pragma once

#include <string>

#include "impact.hpp"

namespace imp {

struct ZoneColor {
    const char* fill;
    const char* stroke;
    const char* font;
};

// Colors of a node: changed (by level), 1 hop, 2+ hops, not affected.
ZoneColor zoneColor(const Impacted* im);

// One page with only the affected tables and DAGs, from the changes down to the final marts.
d2d::Graph impactGraph(const Analysis& a, const std::string& lang);

// draw.io file: the blast radius page, then the dag2drawio pages of head with the
// affected nodes colored and the rest grey. impactOnly: the pages keep only affected nodes.
std::string renderImpactDrawio(const Analysis& a, bool impactOnly, const std::string& lang, bool leftToRight = true);

}  // namespace imp
