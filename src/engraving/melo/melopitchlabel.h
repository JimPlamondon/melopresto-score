/*
 * SPDX-License-Identifier: GPL-3.0-only
 * MuseScore-Studio-CLA-applies
 *
 * MuseScore Studio
 * Music Composition & Notation
 *
 * Copyright (C) 2026 MuseScore Limited and others
 */
#ifndef MU_ENGRAVING_MELOPITCHLABEL_H
#define MU_ENGRAVING_MELOPITCHLABEL_H

#include <vector>

#include "draw/types/font.h"
#include "draw/types/geometry.h"
#include "types/string.h"
#include "engraving/types/symid.h"

#include "engraving/iengravingfont.h"

namespace muse::draw {
class Painter;
}

namespace mu::engraving::melo {
struct PitchLabelParts {
    muse::String beforeAccidental;
    muse::String afterAccidental;
    SymId accidental = SymId::noSym;
};

struct PitchLabelLayout {
    PitchLabelParts parts;
    muse::RectF bounds;
    muse::RectF inkBounds;
    double advance = 0.0;
    double accidentalX = 0.0;
    double accidentalY = 0.0;
    double afterX = 0.0;
    double accidentalMag = 0.0;
};

// Typography only: keep each note's vertical alignment and chosen side,
// placing colliding ink farther outward at unchanged font size.
class StaffLabelColumn
{
public:
    StaffLabelColumn(bool left, double clearance)
        : m_left(left), m_clearance(clearance) {}
    muse::PointF place(const PitchLabelLayout& layout, double centroidY);
    double width() const;
private:
    bool m_left;
    double m_clearance;
    std::vector<muse::RectF> m_ink;
};

PitchLabelParts pitchLabelParts(const muse::String& text);
PitchLabelLayout pitchLabelLayout(const muse::String& text, const muse::draw::Font& textFont, const IEngravingFontPtr& engravingFont);
void drawPitchLabel(muse::draw::Painter* painter, const muse::PointF& baselineOrigin, const muse::draw::Font& textFont,
                    const IEngravingFontPtr& engravingFont, const PitchLabelLayout& layout);
}

#endif
