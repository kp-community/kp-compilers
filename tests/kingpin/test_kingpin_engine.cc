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

// a face with lightofs -1 has no lightmap, and the renderer draws it at full brightness (fact_unlit_face)
TEST_F(kingpinEngine, unlitFace)
{
    const char *dir = std::getenv("KP_ENGINE_DIR");
    if (!dir) {
        GTEST_SKIP() << "KP_ENGINE_DIR is not set";
    }
    const fs::path engine(dir);

    const std::string gl_model = engine_text(engine / "ref_gl" / "gl_model.c");
    const size_t samples = gl_model.find("static byte *Mod_FaceSamples");
    ASSERT_NE(samples, std::string::npos);
    const std::string samples_body = gl_model.substr(samples, gl_model.find("\n}", samples) - samples);
    const size_t none = samples_body.find("lightOffset == -1");
    ASSERT_NE(none, std::string::npos) << samples_body;
    EXPECT_NE(samples_body.find("return NULL", none), std::string::npos) << samples_body;

    const std::string gl_light = engine_text(engine / "ref_gl" / "gl_light.c");
    const size_t build = gl_light.find("void R_BuildLightMap");
    ASSERT_NE(build, std::string::npos);
    const std::string build_body = gl_light.substr(build, gl_light.find("\n}", build) - build);
    const size_t no_samples = build_body.find("if (!surf->samples)");
    ASSERT_NE(no_samples, std::string::npos) << build_body;
    const std::string fill = build_body.substr(no_samples, build_body.find('}', no_samples) - no_samples);
    EXPECT_NE(fill.find("= 255"), std::string::npos) << fill;
}

// the renderer sizes a face's lightmap from its texture coordinates alone, at 16 units a luxel, and reads none for sky
// or water (fact_flat_lightmap)
TEST_F(kingpinEngine, flatLightmap)
{
    const char *dir = std::getenv("KP_ENGINE_DIR");
    if (!dir) {
        GTEST_SKIP() << "KP_ENGINE_DIR is not set";
    }
    const fs::path engine(dir);

    const std::string gl_model = engine_text(engine / "ref_gl" / "gl_model.c");
    const size_t samples = gl_model.find("static byte *Mod_FaceSamples");
    ASSERT_NE(samples, std::string::npos);
    const std::string samples_body = gl_model.substr(samples, gl_model.find("\n}", samples) - samples);
    EXPECT_NE(
        samples_body.find("luxels = ((surf->extents[0] >> 4) + 1) * ((surf->extents[1] >> 4) + 1)"), std::string::npos)
        << samples_body;
    const size_t extents = gl_model.find("void CalcSurfaceExtents");
    ASSERT_NE(extents, std::string::npos);
    const std::string extents_body = gl_model.substr(extents, gl_model.find("\n}", extents) - extents);
    EXPECT_NE(extents_body.find("tex->vecs"), std::string::npos) << extents_body;
    EXPECT_EQ(extents_body.find("plane"), std::string::npos) << extents_body;

    const std::string gl_model_h = engine_text(engine / "ref_gl" / "gl_model.h");
    const size_t nolightmap = gl_model_h.find("#define SURF_NOLIGHTMAP");
    ASSERT_NE(nolightmap, std::string::npos);
    const std::string line = gl_model_h.substr(nolightmap, gl_model_h.find('\n', nolightmap) - nolightmap);
    EXPECT_NE(line.find("(SURF_SKY | SURF_WARP)"), std::string::npos) << line;
}

// the collision loader and the renderer refuse a map whose node names a plane outside the planes (fact_bsp_indices)
TEST_F(kingpinEngine, indexRefusals)
{
    const char *dir = std::getenv("KP_ENGINE_DIR");
    if (!dir) {
        GTEST_SKIP() << "KP_ENGINE_DIR is not set";
    }
    const fs::path engine(dir);

    // the body of function in source, from its definition to its closing brace
    const auto body = [](const std::string &source, const std::string &function) {
        const size_t start = source.find(function);
        EXPECT_NE(start, std::string::npos) << function;
        return start == std::string::npos ? std::string() : source.substr(start, source.find("\n}", start) - start);
    };
    const std::string cmodel = body(engine_text(engine / "qcommon" / "cmodel.c"), "void CMod_LoadNodes");
    const size_t cmodel_test = cmodel.find("if (child < 0 || child >= numplanes)");
    ASSERT_NE(cmodel_test, std::string::npos) << cmodel;
    EXPECT_NE(cmodel.find("Com_Error (ERR_DROP, \"Map node %i has a bad plane\"", cmodel_test), std::string::npos)
        << cmodel;
    const std::string gl_model = body(engine_text(engine / "ref_gl" / "gl_model.c"), "void Mod_LoadNodes");
    const size_t gl_model_test = gl_model.find("if (p < 0 || p >= loadmodel->numplanes)");
    ASSERT_NE(gl_model_test, std::string::npos) << gl_model;
    EXPECT_NE(gl_model.find("ri.Sys_Error (ERR_DROP, \"MOD_LoadBmodel: bad plane number %i of node", gl_model_test),
        std::string::npos)
        << gl_model;
}

// a junior (a light that lights models) takes its colour as three floats after its origin, and the renderer uses it
// where it uses a dynamic light's colour, which is on 0-1: the scale kpc-bsp writes a light's _color on
TEST_F(kingpinEngine, juniorColor)
{
    const char *dir = std::getenv("KP_ENGINE_DIR");
    if (!dir) {
        GTEST_SKIP() << "KP_ENGINE_DIR is not set";
    }
    const fs::path engine(dir);

    const std::string cl_parse = engine_text(engine / "client" / "cl_parse.c");
    const size_t read = cl_parse.find("\"%f %f %f %f %f %f %i %i\", &cl_junior_pool[k].org[0]");
    ASSERT_NE(read, std::string::npos);
    const std::string statement = cl_parse.substr(read, cl_parse.find(';', read) - read);
    EXPECT_NE(statement.find("&cl_junior_pool[k].color[0]"), std::string::npos) << statement;
    EXPECT_NE(engine_text(engine / "ref_gl" / "gl_rmdraw.c").find("lighting->light_colors[i] : dl->color"),
        std::string::npos);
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
    // a leaf's cluster is signed 16-bit in IBSP, so an IBSP map holds at most 32768 clusters
    const std::string qfiles_text = engine_text(engine / "qcommon" / "qfiles.h");
    const size_t dleaf_end = qfiles_text.find("} dleaf_t;");
    ASSERT_NE(dleaf_end, std::string::npos);
    const size_t dleaf = qfiles_text.rfind("typedef struct", dleaf_end);
    ASSERT_NE(dleaf, std::string::npos);
    EXPECT_TRUE(std::regex_search(qfiles_text.substr(dleaf, dleaf_end - dleaf), std::regex(R"(\bshort\s+cluster;)")));
    std::map<std::string, uint64_t> engine_limits;
    for (const auto &[name, value] : qfiles) {
        if (name.starts_with("MAX_MAP_")) {
            engine_limits[name] = value;
        }
    }
    // the renderer takes four times MAX_MAP_LIGHTING bytes of lighting (asserted in lightmapFacts); left out of the
    // table: MAX_MAP_PORTALS and MAX_MAP_ENTITIES, which no loader reads
    engine_limits.at("MAX_MAP_LIGHTING") *= 4;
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

// why the tests of the QBSP layout cannot run on the engine folder dir, empty when its loaders read both layouts
// (qcommon/bsplump.c)
static std::string qbsp_engine_missing(const char *dir)
{
    if (!dir) {
        return "KP_ENGINE_DIR is not set";
    }
    if (!fs::exists(fs::path(dir) / "qcommon" / "bsplump.c")) {
        return "the engine at KP_ENGINE_DIR has no qcommon/bsplump.c";
    }
    return {};
}

TEST_F(kingpinEngine, openLevel)
{
    const char *dir = std::getenv("KP_ENGINE_DIR");
    if (const std::string missing = qbsp_engine_missing(dir); !missing.empty()) {
        GTEST_SKIP() << missing;
    }
    const fs::path engine(dir);
    const auto qfiles = engine_defines(engine / "qcommon" / "qfiles.h");
    const std::string bsplump = engine_text(engine / "qcommon" / "bsplump.c");

    // the engine's test for a map Kingpin 1.21 loads (original_limit): its lumps with a finite limit are the
    // compiler's, and no compiler limit is above the engine's
    const size_t table = bsplump.find("original_limit[HEADER_LUMPS]");
    ASSERT_NE(table, std::string::npos);
    const std::string body = bsplump.substr(table, bsplump.find("};", table) - table);
    std::map<int, uint64_t> engine_limits;
    const std::regex entry(R"(\[LUMP_(\w+)\]\s*=\s*(MAX_MAP_\w+|INT_MAX)(\s*-\s*1)?\s*(,|$))");
    for (auto it = std::sregex_iterator(body.begin(), body.end(), entry); it != std::sregex_iterator(); ++it) {
        const auto &m = *it;
        if (m[2] != "INT_MAX") {
            engine_limits[int(qfiles.at("LUMP_" + m[1].str()))] = qfiles.at(m[2]) - (m[3].matched ? 1 : 0);
        }
    }
    std::map<int, uint64_t> compiler_limits;
    for (const kingpin::ibsp_limit_t &limit : kingpin::ibsp_limits()) {
        compiler_limits[limit.lump] = limit.limit;
    }
    // left out: the engine's table holds the lighting from a later commit
    compiler_limits.erase(Q2_LUMP_LIGHTING);
    ASSERT_EQ(compiler_limits.size(), engine_limits.size());
    for (const auto &[lump, limit] : compiler_limits) {
        ASSERT_TRUE(engine_limits.contains(lump)) << lump;
        EXPECT_LE(limit, engine_limits.at(lump)) << lump;
    }

    // BSP_Leaf reads the cluster as signed 16-bit in IBSP and 32-bit in QBSP
    EXPECT_NE(bsplump.find("out->cluster = BSP_Short (in + offsetof (dleaf_t, cluster));"), std::string::npos);
    EXPECT_NE(bsplump.find("out->cluster = BSP_Int (in + offsetof (dqleaf_t, cluster));"), std::string::npos);
}

TEST_F(kingpinEngine, qbspLayout)
{
    const char *dir = std::getenv("KP_ENGINE_DIR");
    if (const std::string missing = qbsp_engine_missing(dir); !missing.empty()) {
        GTEST_SKIP() << missing;
    }
    const fs::path engine(dir);
    const auto qfiles = engine_defines(engine / "qcommon" / "qfiles.h");
    const std::string bsplump = engine_text(engine / "qcommon" / "bsplump.c");

    std::smatch m;
    ASSERT_TRUE(std::regex_search(
        bsplump, m, std::regex(R"(#define\s+QBSPHEADER\s+\(\('(\w)'<<24\)\+\('(\w)'<<16\)\+\('(\w)'<<8\)\+'(\w)'\))")));
    EXPECT_EQ((m[1].str()[0] << 24) + (m[2].str()[0] << 16) + (m[3].str()[0] << 8) + m[4].str()[0], Q2_QBISMIDENT);

    // record_size: the record of each lump in each layout
    const auto block = [&](const std::string &layout) {
        std::map<int, std::string> records;
        const size_t begin = bsplump.find("[" + layout + "] =");
        if (begin == std::string::npos) {
            return records;
        }
        const std::string text = bsplump.substr(begin, bsplump.find('}', begin) - begin);
        const std::regex entry(R"(\[LUMP_(\w+)\]\s*=\s*([^,\]]+?)\s*(,|$))");
        for (auto it = std::sregex_iterator(text.begin(), text.end(), entry); it != std::sregex_iterator(); ++it) {
            records[int(qfiles.at("LUMP_" + (*it)[1].str()))] = (*it)[2];
        }
        return records;
    };
    const auto ibsp = block("BSP_IBSP"), qbsp = block("BSP_QBSP");
    ASSERT_EQ(ibsp.size(), bspver_kp.lumps.size());
    ASSERT_EQ(qbsp.size(), bspver_kp_qbsp.lumps.size());

    // the records QBSP widens are the ones whose size differs between the compiler's two tables
    std::map<int, std::string> widened;
    for (const auto &[lump, record] : qbsp) {
        if (const auto it = ibsp.find(lump); it == ibsp.end() || it->second != record) {
            widened[lump] = record;
        }
    }
    const std::map<int, std::string> expected{{Q2_LUMP_NODES, "sizeof(dqnode_t)"}, {Q2_LUMP_FACES, "sizeof(dqface_t)"},
        {Q2_LUMP_LEAFS, "sizeof(dqleaf_t)"}, {Q2_LUMP_LEAFFACES, "sizeof(unsigned int)"},
        {Q2_LUMP_LEAFBRUSHES, "sizeof(unsigned int)"}, {Q2_LUMP_EDGES, "sizeof(dqedge_t)"},
        {Q2_LUMP_BRUSHSIDES, "sizeof(dqbrushside_t)"}};
    EXPECT_EQ(widened, expected);
    for (size_t lump = 0; lump < bspver_kp.lumps.size(); lump++) {
        const bool differs = bspver_kp.lumps.begin()[lump].size != bspver_kp_qbsp.lumps.begin()[lump].size;
        EXPECT_EQ(differs, widened.contains(int(lump))) << bspver_kp.lumps.begin()[lump].name;
    }
}
