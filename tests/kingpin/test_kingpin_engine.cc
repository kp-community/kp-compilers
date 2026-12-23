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

// The facts the compiler shares with the Kingpin engine, checked against the engine's source: the folder named by
// the environment variable KP_ENGINE_DIR (the engine at KPC_ENGINE_COMMIT); skipped when it is not set.

#include "kingpin_test.hh"

#include <common/gamedef_kingpin.hh>

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <fstream>
#include <map>
#include <regex>
#include <sstream>

class kingpinEngine : public kingpin_test
{
};

// an engine file's text
static std::string engine_text(const fs::path &file)
{
    std::ifstream f(file);
    EXPECT_TRUE(f) << file;
    std::stringstream text;
    text << f.rdbuf();
    return text.str();
}

// the numeric #defines of an engine file
static std::map<std::string, uint64_t> engine_defines(const fs::path &file)
{
    const std::string source = engine_text(file);
    std::map<std::string, uint64_t> defines;
    const std::regex define(R"(#define\s+(\w+)\s+(0x[0-9a-fA-F]+|[0-9]+)\b)");
    for (auto it = std::sregex_iterator(source.begin(), source.end(), define); it != std::sregex_iterator(); ++it) {
        defines[(*it)[1]] = std::stoull((*it)[2], nullptr, 0);
    }
    return defines;
}

// the lightmap format the renderer reads (fact_lightmap_format): four styles a face, and four times MAX_MAP_LIGHTING
// bytes of lighting
TEST_F(kingpinEngine, lightmapFacts)
{
    const char *dir = std::getenv("KP_ENGINE_DIR");
    if (!dir) {
        GTEST_SKIP() << "KP_ENGINE_DIR is not set";
    }
    const fs::path engine(dir);

    const auto qfiles = engine_defines(engine / "qcommon" / "qfiles.h");
    EXPECT_EQ(qfiles.at("MAXLIGHTMAPS"), Q2_MAXLIGHTMAPS);
    EXPECT_EQ(qfiles.at("MAX_MAP_LIGHTING"), 0x200000u);
    const std::string gl_model = engine_text(engine / "ref_gl" / "gl_model.c");
    const size_t lighting = gl_model.find("void Mod_LoadLighting");
    ASSERT_NE(lighting, std::string::npos);
    const std::string body = gl_model.substr(lighting, gl_model.find("\n}", lighting) - lighting);
    EXPECT_NE(body.find("4 * MAX_MAP_LIGHTING"), std::string::npos) << body;
}

TEST_F(kingpinEngine, facts)
{
    const char *dir = std::getenv("KP_ENGINE_DIR");
    if (!dir) {
        GTEST_SKIP() << "KP_ENGINE_DIR is not set";
    }
    const fs::path engine(dir);

    // the IBSP layout and limits (qcommon/qfiles.h)
    const auto qfiles = engine_defines(engine / "qcommon" / "qfiles.h");
    EXPECT_EQ(qfiles.at("BSPVERSION"), uint64_t(bspver_kp.version.value()));
    EXPECT_EQ(qfiles.at("HEADER_LUMPS"), bspver_kp.lumps.size());
    std::map<std::string, uint64_t> engine_limits;
    for (const auto &[name, value] : qfiles) {
        if (name.starts_with("MAX_MAP_")) {
            engine_limits[name] = value;
        }
    }
    // left out of the table: the renderer takes four times MAX_MAP_LIGHTING, and no loader reads MAX_MAP_PORTALS or
    // MAX_MAP_ENTITIES
    engine_limits.erase("MAX_MAP_LIGHTING");
    engine_limits.erase("MAX_MAP_PORTALS");
    engine_limits.erase("MAX_MAP_ENTITIES");
    // the records the loaders keep for themselves: the box hull of CM_InitBoxHull (qcommon/cmodel.c), and one surface
    // edge (ref_gl/gl_model.c)
    const std::string cmodel = engine_text(engine / "qcommon" / "cmodel.c");
    for (const auto &[name, reserve] : std::map<std::string, uint64_t>{
             {"nodes", 6}, {"brushes", 1}, {"leafbrushes", 1}, {"brushsides", 6}, {"planes", 12}, {"leafs", 1}}) {
        std::string macro = "MAX_MAP_" + name;
        std::transform(macro.begin(), macro.end(), macro.begin(), [](unsigned char c) { return std::toupper(c); });
        const std::string check = fmt::format("num{}+{} > {}", name, reserve, macro);
        EXPECT_NE(cmodel.find(check), std::string::npos) << check;
        engine_limits.at(macro) -= reserve;
    }
    const std::string gl_model = engine_text(engine / "ref_gl" / "gl_model.c");
    EXPECT_NE(gl_model.find("MAX_MAP_SURFEDGES - 1"), std::string::npos);
    engine_limits.at("MAX_MAP_SURFEDGES") -= 1;
    // the renderer reads a leaf's face numbers as signed 16-bit and refuses a negative one (Mod_LoadMarksurfaces), so
    // it draws at most 32768 faces
    const size_t marksurfaces = gl_model.find("void Mod_LoadMarksurfaces");
    ASSERT_NE(marksurfaces, std::string::npos);
    const std::string body = gl_model.substr(marksurfaces, gl_model.find("\n}", marksurfaces) - marksurfaces);
    EXPECT_TRUE(std::regex_search(body, std::regex(R"(\bshort\s+\*in;)"))) << body;
    EXPECT_NE(body.find("j = LittleShort(in[i]);"), std::string::npos) << body;
    EXPECT_NE(body.find("if (j < 0 "), std::string::npos) << body;
    engine_limits.at("MAX_MAP_FACES") = std::min<uint64_t>(engine_limits.at("MAX_MAP_FACES"), 32768);
    std::map<std::string, uint64_t> compiler_limits;
    for (const kingpin::ibsp_limit_t &limit : kingpin::ibsp_limits()) {
        compiler_limits[limit.name] = limit.limit;
    }
    EXPECT_EQ(compiler_limits, engine_limits);

    // contents and surface bits (game/q_shared.h)
    const auto shared = engine_defines(engine / "game" / "q_shared.h");
    EXPECT_EQ(shared.at("CONTENTS_ALPHA"), uint64_t(KP_CONTENTS_ALPHA));
    EXPECT_EQ(shared.at("LAST_VISIBLE_CONTENTS"), uint64_t(KP_CONTENTS_ALPHA));
    EXPECT_EQ(shared.at("SURF_ALPHA"), uint64_t(KP_SURF_ALPHA));
    // bit 25 is a material in Kingpin, not an alpha test
    EXPECT_EQ(shared.at("SURF_SNOW"), 0x2000000u);
    // the engine names neither surface 0x2000 nor contents 0x40000000, nor contents 0x2000 and 0x4000
    for (const auto &[name, value] : shared) {
        if (name.starts_with("SURF_")) {
            EXPECT_NE(value, uint64_t(KP_SURF_UNNAMED_13)) << name;
        }
        if (name.starts_with("CONTENTS_")) {
            EXPECT_NE(value, 0x40000000u) << name;
            EXPECT_NE(value, 0x2000u) << name;
            EXPECT_NE(value, 0x4000u) << name;
        }
    }

    // the base folder (qcommon/qcommon.h)
    std::smatch m;
    const std::string qcommon = engine_text(engine / "qcommon" / "qcommon.h");
    ASSERT_TRUE(std::regex_search(qcommon, m, std::regex(R"(#define\s+BASEDIRNAME\s+"([^"]*)\")")));
    EXPECT_EQ(m[1], gamedef_kingpin.default_base_dir);
}
