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

#include "kingpin_test.hh"

#include <testmaps.hh>

#include <qbsp/kpc_qbsp.hh>
#include <qbsp/qbsp.hh>
#include <common/gamedef_kingpin.hh>

#include <gmock/gmock.h>

#include <cstring>
#include <fstream>
#include <regex>
#include <set>
#include <sstream>

class kingpinGamedef : public kingpin_test
{
};

class kingpinFormat : public kingpin_test
{
};

// a file of the source tree (the parent of testmaps/)
static std::string source_text(const fs::path &relative)
{
    std::ifstream f(fs::path(testmaps_dir).parent_path() / relative);
    std::stringstream text;
    text << f.rdbuf();
    return text.str();
}

// the declarations of a struct in a header, comments and line breaks removed, one per element
static std::vector<std::string> declarations(const std::string &header, const std::string &name)
{
    std::smatch m;
    EXPECT_TRUE(std::regex_search(header, m, std::regex("struct " + name + R"(\b[^;{]*\{)"))) << name;
    const size_t open = m.position(0) + m.length(0) - 1;
    const size_t close = header.find("\n};", open);
    std::string body = header.substr(open + 1, close - open - 1);
    body = std::regex_replace(body, std::regex(R"(//[^\n]*|/\*[\s\S]*?\*/)"), " ");
    body = std::regex_replace(body, std::regex(R"(enum\s+class\s+\w+\s*\{[^}]*\})"), " ");
    body = std::regex_replace(body, std::regex(R"(\s+)"), " ");
    std::vector<std::string> result;
    std::stringstream parts(body);
    for (std::string part; std::getline(parts, part, ';');) {
        if (part.find_first_not_of(' ') != std::string::npos) {
            result.push_back(part);
        }
    }
    return result;
}

// the name before the first "(" of a declaration
static std::string function_name(const std::string &declaration)
{
    std::smatch m;
    std::regex_search(declaration, m, std::regex(R"((~?\w+)\s*\()"));
    return m[1];
}

// The compiler already refuses a gamedef_t pure virtual that gamedef_kingpin_t does not override (gamedef_kingpin is
// an instance). This guards a virtual upstream adds with a default body, which Kingpin would not forward.
TEST_F(kingpinGamedef, forwardsEveryVirtual)
{
    std::set<std::string> virtuals;
    for (const std::string &d : declarations(source_text("include/common/bspfile_common.hh"), "gamedef_t")) {
        if (d.find("virtual") != std::string::npos && d.find('~') == std::string::npos) {
            virtuals.insert(function_name(d));
        }
    }
    EXPECT_EQ(virtuals.size(), 15);

    std::set<std::string> overrides;
    for (const std::string &d : declarations(source_text("include/common/gamedef_kingpin.hh"), "gamedef_kingpin_t")) {
        if (d.find("override") != std::string::npos) {
            overrides.insert(function_name(d));
        }
    }
    EXPECT_EQ(virtuals, overrides);

    const std::string definitions = source_text("common/gamedef_kingpin.cc");
    for (const std::string &name : virtuals) {
        EXPECT_NE(definitions.find("gamedef_kingpin_t::" + name + "("), std::string::npos) << name;
    }
}

TEST_F(kingpinGamedef, propertiesAsQuakeII)
{
    // every data member of gamedef_t: a member upstream adds fails here until it is compared below
    std::set<std::string> members;
    for (const std::string &d : declarations(source_text("include/common/bspfile_common.hh"), "gamedef_t")) {
        if (d.find('(') == std::string::npos) {
            std::smatch m;
            std::regex_search(d, m, std::regex(R"((\w+)\s*(=.*)?$)"));
            members.insert(m[1]);
        }
    }
    EXPECT_EQ(members, (std::set<std::string>{"friendly_name", "id", "has_rgb_lightmap", "uses_shrunk_model_bounds",
                           "has_ambient_sounds", "has_shared_solid_leaf", "has_phs", "has_cluster_support",
                           "has_brushes", "allow_contented_bmodels", "allows_hl_contents", "default_base_dir",
                           "max_entity_key", "max_entity_value"}));

    const gamedef_t &q2 = *bspver_q2.game;
    const gamedef_t &kp = gamedef_kingpin;
    EXPECT_STREQ(kp.friendly_name, "kingpin");
    EXPECT_EQ(kp.default_base_dir, "main");
    EXPECT_EQ(kp.id, q2.id);
    EXPECT_EQ(kp.has_rgb_lightmap, q2.has_rgb_lightmap);
    EXPECT_EQ(kp.uses_shrunk_model_bounds, q2.uses_shrunk_model_bounds);
    EXPECT_EQ(kp.has_ambient_sounds, q2.has_ambient_sounds);
    EXPECT_EQ(kp.has_shared_solid_leaf, q2.has_shared_solid_leaf);
    EXPECT_EQ(kp.has_phs, q2.has_phs);
    EXPECT_EQ(kp.has_cluster_support, q2.has_cluster_support);
    EXPECT_EQ(kp.has_brushes, q2.has_brushes);
    EXPECT_EQ(kp.allow_contented_bmodels, q2.allow_contented_bmodels);
    EXPECT_EQ(kp.allows_hl_contents, q2.allows_hl_contents);
    EXPECT_EQ(kp.max_entity_key, q2.max_entity_key);
    EXPECT_EQ(kp.max_entity_value, q2.max_entity_value);
}

// Kingpin keeps its contents bits 13 and 14 in internal bits 38 and 39, which upstream leaves unnamed
TEST_F(kingpinGamedef, contentsBitsFree)
{
    EXPECT_EQ(KP_CFLAG_CONTENTS_13, 0x4000000000u);
    EXPECT_EQ(KP_CFLAG_CONTENTS_14, 0x8000000000u);
    EXPECT_EQ(get_contents_display(static_cast<contents_t>(KP_CFLAG_CONTENTS_13)), "INVALID_BIT_38");
    EXPECT_EQ(get_contents_display(static_cast<contents_t>(KP_CFLAG_CONTENTS_14)), "INVALID_BIT_39");

    const std::string header = source_text("include/common/bspfile_common.hh");
    const size_t start = header.find("enum contents_t");
    ASSERT_NE(start, std::string::npos);
    const std::string contents = header.substr(start, header.find("\n};", start) - start);
    EXPECT_EQ(contents.find("(38)"), std::string::npos);
    EXPECT_EQ(contents.find("(39)"), std::string::npos);
}

TEST_F(kingpinFormat, bspverKp)
{
    EXPECT_EQ(bspver_kp.ident, 0x50534249); // "IBSP"
    EXPECT_EQ(bspver_kp.version, 38);
    EXPECT_EQ(bspver_kp.game, &gamedef_kingpin);
    EXPECT_EQ(bspver_kp.extended_limits, &bspver_kp_qbsp);
    ASSERT_EQ(bspver_kp.lumps.size(), 19);
    ASSERT_EQ(bspver_q2.lumps.size(), 19);
    for (size_t i = 0; i < 19; i++) {
        EXPECT_STREQ(bspver_kp.lumps.begin()[i].name, bspver_q2.lumps.begin()[i].name) << i;
        EXPECT_EQ(bspver_kp.lumps.begin()[i].size, bspver_q2.lumps.begin()[i].size) << i;
    }
}

TEST_F(kingpinFormat, targetIsKingpin)
{
    const auto [bsp, data] = KingpinCompile("kp_trans.map");

    EXPECT_EQ(qbsp_options.target_version, &bspver_kp);
    EXPECT_EQ(qbsp_options.target_game, &gamedef_kingpin);
    EXPECT_EQ(data.loadversion, &bspver_kp);
    EXPECT_EQ(KingpinRawLumps(bsp).size(), 19);
}

TEST_F(kingpinFormat, defaultArguments)
{
    EXPECT_EQ(kingpin::default_args("kpc-bsp"), (std::vector<std::string>{"-q2bsp", "-basedir", "main", "-includeskip",
                                                    "-tjunc", "rotate", "-maxedges", "20"}));
    EXPECT_EQ(kingpin::default_args("kpc-vis"), (std::vector<std::string>{"-basedir", "main"}));
    EXPECT_EQ(kingpin::default_args("kpc-light"), (std::vector<std::string>{"-basedir", "main"}));

    KingpinCompile("kp_trans.map");
    EXPECT_EQ(qbsp_options.basedir.value(), "main");
    EXPECT_TRUE(qbsp_options.includeskip.value());
    EXPECT_EQ(qbsp_options.tjunc.value(), settings::tjunclevel_t::ROTATE);
    EXPECT_EQ(qbsp_options.maxedges.value(), 20);

    // a later argument overrides a default one
    KingpinCompile("kp_trans.map", {"-includeskip", "0", "-basedir", "elsewhere", "-tjunc", "mwt", "-maxedges", "0"});
    EXPECT_FALSE(qbsp_options.includeskip.value());
    EXPECT_EQ(qbsp_options.basedir.value(), "elsewhere");
    EXPECT_EQ(qbsp_options.tjunc.value(), settings::tjunclevel_t::MWT);
    EXPECT_EQ(qbsp_options.maxedges.value(), 0);
}

TEST_F(kingpinFormat, otherTargetsRefused)
{
    EXPECT_THAT([] { KingpinCompile("kp_trans.map", {"-qbism"}); },
        testing::ThrowsMessage<std::exception>(testing::HasSubstr("BSP version was set by multiple flags")));
    EXPECT_THAT([] { KingpinCompile("kp_trans.map", {"-hexen2"}); },
        testing::ThrowsMessage<std::exception>(testing::HasSubstr("writes Kingpin maps only")));
}

TEST_F(kingpinFormat, readVersion)
{
    EXPECT_EQ(kingpin::read_version(&bspver_q2), &bspver_kp);
    EXPECT_EQ(kingpin::read_version(&bspver_qbism), &bspver_kp_qbsp);
    EXPECT_THROW(kingpin::read_version(&bspver_q1), std::exception);

    kingpin::set_default_game(false);
    EXPECT_EQ(kingpin::read_version(&bspver_q2), &bspver_q2);
    EXPECT_EQ(kingpin::read_version(&bspver_qbism), &bspver_qbism);
}

// what the kpc programs read: LoadBSPFile while Kingpin is the default game loads a Qbism file as Kingpin's QBSP and
// refuses a Quake BSP29 file
TEST_F(kingpinFormat, qbismLoadedBsp29Refused)
{
    // compiled by upstream's qbsp: a Qbism (QBSP) file and a Quake BSP29 file
    const fs::path qbism = KingpinTestDir() / "qbism.bsp";
    InitQBSP({"", "-noverbose", "-qbism", "-path", KingpinMapsDir().string(),
        (KingpinMapsDir() / "kp_trans.map").string(), qbism.string()});
    ProcessFile();
    const fs::path bsp29 = KingpinTestDir() / "bsp29.bsp";
    InitQBSP({"", "-noverbose", (fs::path(testmaps_dir) / "qbsp_func_detail.map").string(), bsp29.string()});
    ProcessFile();

    EXPECT_EQ(KingpinLoad(qbism).loadversion, &bspver_kp_qbsp);
    EXPECT_THAT([&] { KingpinLoad(bsp29); },
        testing::ThrowsMessage<std::exception>(testing::HasSubstr("is not a Kingpin map")));

    kingpin::set_default_game(false);
    EXPECT_EQ(KingpinLoad(qbism).loadversion, &bspver_qbism);
}

// a .bsp from anyone: a BSPX lump whose length runs past the end of the file is left out with a warning
TEST_F(kingpinFormat, bspxLumpOutsideFileIgnored)
{
    const auto [bsp, data] = KingpinCompile("kp_trans.map");
    std::vector<uint8_t> file = KingpinReadFile(bsp);

    // after the lumps, 4-byte aligned: "BSPX", one lump, its 24-byte name, offset 16 and length 0xffffffff
    const size_t bspx = (file.size() + 3) & ~size_t(3);
    file.resize(bspx + 40, 0);
    std::memcpy(file.data() + bspx, "BSPX", 4);
    std::memcpy(file.data() + bspx + 8, "LUMP", 4);
    file = KingpinWithU32(KingpinWithU32(KingpinWithU32(file, bspx + 4, 1), bspx + 32, 16), bspx + 36, 0xffffffff);
    KingpinWriteFile(bsp, file);

    EXPECT_EQ(KingpinLoad(bsp).dfaces.size(), data.dfaces.size());
    EXPECT_EQ(KingpinLogCount("invalid BSPX lump at index 0"), 1);
}
