/*  Copyright (C) 2026 The Community Kingpin contributors

    This program is free software; you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation; either version 2 of the License, or
    (at your option) any later version.

    This program is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License
    along with this program; if not, write to the Free Software
    Foundation, Inc., 59 Temple Place, Suite 330, Boston, MA 02111-1307 USA

    See file, 'COPYING', for details.
*/

// Kingpin's QBSP and the choice between IBSP and QBSP.

#include "kingpin_test.hh"

#include <common/gamedef_kingpin.hh>
#include <common/openlevel.hh>

class kingpinOpenLevel : public kingpin_test
{
};

TEST_F(kingpinOpenLevel, qbspVersion)
{
    EXPECT_EQ(bspver_kp_qbsp.ident, 0x50534251); // "QBSP"
    EXPECT_EQ(bspver_kp_qbsp.version, 38);
    EXPECT_EQ(bspver_kp_qbsp.game, &gamedef_kingpin);
    EXPECT_EQ(bspver_kp_qbsp.extended_limits, nullptr);
    EXPECT_EQ(bspver_kp.extended_limits, &bspver_kp_qbsp);
    ASSERT_EQ(bspver_kp_qbsp.lumps.size(), 19);
    ASSERT_EQ(bspver_qbism.lumps.size(), 19);
    for (size_t i = 0; i < 19; i++) {
        EXPECT_STREQ(bspver_kp_qbsp.lumps.begin()[i].name, bspver_qbism.lumps.begin()[i].name) << i;
        EXPECT_EQ(bspver_kp_qbsp.lumps.begin()[i].size, bspver_qbism.lumps.begin()[i].size) << i;
    }
}
