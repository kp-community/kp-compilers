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

#include <common/bspfile_q2.hh>
#include <common/gamedef_kingpin.hh>
#include <common/openlevel.hh>
#include <light/arghrad.hh>

#include <gmock/gmock.h>

#include <cstring>

class kingpinOpenLevel : public kingpin_test
{
};

static uint32_t read_u32(const std::vector<uint8_t> &data, size_t at)
{
    uint32_t value = 0;
    std::memcpy(&value, data.data() + at, 4);
    return value;
}

// the 19 lumps of an IBSP or QBSP file as stored, with its ident
static std::pair<uint32_t, std::array<std::vector<uint8_t>, 19>> raw_lumps(const fs::path &bsp)
{
    const std::vector<uint8_t> data = KingpinReadFile(bsp);
    if (data.size() < 160) {
        throw std::runtime_error("shorter than a header: " + bsp.string());
    }
    std::array<std::vector<uint8_t>, 19> lumps;
    for (size_t i = 0; i < lumps.size(); i++) {
        const uint32_t ofs = read_u32(data, 8 + 8 * i);
        const uint32_t len = read_u32(data, 12 + 8 * i);
        if (ofs > data.size() || len > data.size() - ofs) {
            throw std::runtime_error("lump outside the file: " + bsp.string());
        }
        lumps[i].assign(data.begin() + ofs, data.begin() + ofs + len);
    }
    return {read_u32(data, 0), lumps};
}

static const auto refused = [](const std::string &text) {
    return testing::ThrowsMessage<std::exception>(testing::HasSubstr(text));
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

// -qbsp: a map that fits is written as QBSP, with no notice; its data is the IBSP compile's
TEST_F(kingpinOpenLevel, qbspForced)
{
    const auto [ibsp, a] = KingpinCompile("kp_rooms.map");
    const fs::path qbsp = KingpinTestDir() / "kp_rooms_qbsp.bsp";
    KingpinRun({"-qbsp"}, KingpinMapsDir() / "kp_rooms.map", qbsp);
    EXPECT_EQ(KingpinLogCount("NOTICE"), 0);
    EXPECT_EQ(raw_lumps(ibsp).first, uint32_t(Q2_BSPIDENT));
    EXPECT_EQ(raw_lumps(qbsp).first, uint32_t(Q2_QBISMIDENT));

    const mbsp_t b = KingpinLoad(qbsp);
    EXPECT_EQ(b.loadversion, &bspver_kp_qbsp);
    EXPECT_EQ(a.loadversion, &bspver_kp);
    EXPECT_EQ(b.dentdata, a.dentdata);
    EXPECT_EQ(b.dmodels.size(), a.dmodels.size());
    EXPECT_EQ(b.dvis.bits.size(), a.dvis.bits.size());
    EXPECT_EQ(b.dlightdata.size(), a.dlightdata.size());
    EXPECT_EQ(b.dleafs.size(), a.dleafs.size());
    EXPECT_EQ(b.dplanes.size(), a.dplanes.size());
    EXPECT_EQ(b.dvertexes.size(), a.dvertexes.size());
    EXPECT_EQ(b.dnodes.size(), a.dnodes.size());
    EXPECT_EQ(b.texinfo.size(), a.texinfo.size());
    EXPECT_EQ(b.dedges.size(), a.dedges.size());
    EXPECT_EQ(b.dleaffaces.size(), a.dleaffaces.size());
    EXPECT_EQ(b.dleafbrushes.size(), a.dleafbrushes.size());
    EXPECT_EQ(b.dsurfedges.size(), a.dsurfedges.size());
    EXPECT_EQ(b.dareas.size(), a.dareas.size());
    EXPECT_EQ(b.dareaportals.size(), a.dareaportals.size());
    EXPECT_EQ(b.dbrushes.size(), a.dbrushes.size());
    EXPECT_EQ(b.dbrushsides.size(), a.dbrushsides.size());
    ASSERT_EQ(b.dfaces.size(), a.dfaces.size());
    for (size_t i = 0; i < a.dfaces.size(); i++) {
        EXPECT_EQ(b.dfaces[i].texinfo, a.dfaces[i].texinfo) << i;
        EXPECT_EQ(b.dfaces[i].planenum, a.dfaces[i].planenum) << i;
    }
}

TEST_F(kingpinOpenLevel, ibspAndQbsp)
{
    EXPECT_THAT([] { KingpinCompile("kp_rooms.map", {"-ibsp", "-qbsp"}); },
        refused("-ibsp and -qbsp ask for different formats"));
}

// a leaf's cluster is signed 16-bit in an IBSP file
TEST_F(kingpinOpenLevel, clusters)
{
    mbsp_t bsp;
    bsp.dleafs.resize(2);
    bsp.dleafs[0].cluster = -1;
    bsp.dleafs[1].cluster = 32767;
    EXPECT_THAT(kingpin::open_level_problems(bsp), testing::IsEmpty());
    bsp.dleafs.emplace_back().cluster = 32768;
    EXPECT_THAT(kingpin::open_level_problems(bsp),
        testing::ElementsAre("clusters: 32769, more than the 32768 Kingpin 1.21 loads"));
}

// a node's or leaf's bounds as an IBSP file holds them: the mins rounded down, the maxs up, each a signed 16-bit number
TEST_F(kingpinOpenLevel, bounds)
{
    const std::string problem = "bounds: a node or leaf reaches outside the -32768 to 32767 units Kingpin 1.21 loads";
    mbsp_t bsp;
    bsp.dnodes.resize(1);
    bsp.dleafs.resize(1);
    bsp.dnodes[0].mins = {-32768, 0, 0};
    bsp.dnodes[0].maxs = {32767, 0, 0};
    bsp.dleafs[0].mins = {0, -32767.5f, 0};
    bsp.dleafs[0].maxs = {0, 0, 32766.5f};
    EXPECT_THAT(kingpin::open_level_problems(bsp), testing::IsEmpty());
    bsp.dnodes[0].maxs[2] = 32767.5f;
    EXPECT_THAT(kingpin::open_level_problems(bsp), testing::ElementsAre(problem));
    bsp.dnodes[0].maxs[2] = 0;
    bsp.dleafs[0].mins[0] = -32768.5f;
    EXPECT_THAT(kingpin::open_level_problems(bsp), testing::ElementsAre(problem));
}

TEST_F(kingpinOpenLevel, noLimitLighting)
{
    mbsp_t bsp;
    bsp.dlightdata.resize(0x200001);
    EXPECT_THAT(kingpin::open_level_problems(bsp), testing::IsEmpty());
}

// kp_rooms compiled, its visibility pushed past 0x100000 bytes and written as IBSP
static fs::path write_big_visibility()
{
    auto [bsp, data] = KingpinCompile("kp_rooms.map");
    if (data.dvis.bit_offsets.empty()) {
        data.dvis.resize(1);
    }
    data.dvis.bits.resize(0x100000);
    bspdata_t bspdata;
    bspdata.version = &bspver_generic;
    bspdata.bsp = std::move(data);
    EXPECT_TRUE(ConvertBSPFormat(&bspdata, &bspver_kp));
    WriteBSPFile(bsp, &bspdata);
    EXPECT_EQ(raw_lumps(bsp).first, uint32_t(Q2_BSPIDENT));
    return bsp;
}

// the log settle_format appends to in these tests, removed first
static fs::path settle_log(const fs::path &bsp)
{
    const fs::path log = fs::path(bsp).replace_extension("settle.log");
    fs::remove(log);
    return log;
}

// settle_format as kpc-vis calls it, with default log settings
static void settle(const fs::path &bsp, bool allow_qbsp, const fs::path &log)
{
    settings::common_settings log_settings;
    kingpin::settle_format(bsp, allow_qbsp, log, log_settings);
}

// how many times text is in the file
static size_t count_in_file(const fs::path &path, std::string_view text)
{
    const std::vector<uint8_t> data = KingpinReadFile(path);
    const std::string_view file(reinterpret_cast<const char *>(data.data()), data.size());
    size_t count = 0;
    for (size_t at = file.find(text); at != file.npos; at = file.find(text, at + text.size())) {
        count++;
    }
    return count;
}

// kpc-vis: an IBSP file past the limits is rewritten as QBSP with the notice; a QBSP file is left as it is
TEST_F(kingpinOpenLevel, settleFormat)
{
    const fs::path bsp = write_big_visibility();
    const auto before = raw_lumps(bsp).second;
    const fs::path log = settle_log(bsp);
    settle(bsp, true, log);
    EXPECT_EQ(KingpinLogCount("NOTICE: "), 1);
    EXPECT_EQ(KingpinLogCount("  MAX_MAP_VISIBILITY: "), 1);
    EXPECT_EQ(count_in_file(log, "NOTICE: "), 1);
    EXPECT_EQ(count_in_file(log, "  MAX_MAP_VISIBILITY: "), 1);
    const auto [ident, after] = raw_lumps(bsp);
    EXPECT_EQ(ident, uint32_t(Q2_QBISMIDENT));
    EXPECT_EQ(after[Q2_LUMP_VISIBILITY], before[Q2_LUMP_VISIBILITY]);
    EXPECT_EQ(KingpinLoad(bsp).loadversion, &bspver_kp_qbsp);

    const std::vector<uint8_t> qbsp = KingpinReadFile(bsp);
    settle(bsp, true, log);
    settle(bsp, false, log);
    EXPECT_EQ(KingpinReadFile(bsp), qbsp);
    EXPECT_EQ(KingpinLogCount("NOTICE: "), 1);
    EXPECT_EQ(count_in_file(log, "NOTICE: "), 1);

    // an open IBSP file is left as it is
    const auto [open, data] = KingpinCompile("kp_rooms.map");
    const std::vector<uint8_t> ibsp = KingpinReadFile(open);
    const fs::path open_log = settle_log(open);
    settle(open, false, open_log);
    EXPECT_EQ(KingpinReadFile(open), ibsp);
    EXPECT_FALSE(fs::exists(open_log));
}

// -ibsp on kpc-vis: the file is on disk and the stop says so
TEST_F(kingpinOpenLevel, settleIbspStop)
{
    const fs::path bsp = write_big_visibility();
    const std::vector<uint8_t> file = KingpinReadFile(bsp);
    EXPECT_THAT([&] { settle(bsp, false, settle_log(bsp)); },
        testing::ThrowsMessage<std::exception>(testing::AllOf(
            testing::HasSubstr("kp_rooms.bsp was written as IBSP and goes past Kingpin 1.21's limits"),
            testing::HasSubstr("MAX_MAP_VISIBILITY"))));
    logging::close();
    EXPECT_EQ(KingpinReadFile(bsp), file);
    EXPECT_EQ(KingpinLogCount("NOTICE"), 0);
}

// kp_rooms compiled, info_notnull entities appended until the entity text passes 0x40000 bytes, written as IBSP
static fs::path write_big_entities()
{
    auto [bsp, data] = KingpinCompile("kp_rooms.map");
    for (int i = 0; data.dentdata.size() <= 0x40000; i++) {
        data.dentdata += fmt::format("{{\n\"classname\" \"info_notnull\"\n\"origin\" \"64 64 {}\"\n}}\n", i % 128);
    }
    bspdata_t bspdata;
    bspdata.version = &bspver_generic;
    bspdata.bsp = std::move(data);
    EXPECT_TRUE(ConvertBSPFormat(&bspdata, &bspver_kp));
    WriteBSPFile(bsp, &bspdata);
    EXPECT_EQ(raw_lumps(bsp).first, uint32_t(Q2_BSPIDENT));
    return bsp;
}

// kpc-light: a lit IBSP file whose entity text is past the limits is rewritten as QBSP with the notice; with -ibsp it
// stops and stays IBSP
TEST_F(kingpinOpenLevel, lightSettles)
{
    const fs::path bsp = write_big_entities();
    const std::vector<std::string> args{"-noverbose", "-path", KingpinMapsDir().string(), bsp.string()};
    std::vector<std::string> ibsp = args;
    ibsp.insert(ibsp.end() - 1, "-ibsp");
    EXPECT_THAT([&] { kpc_light_main(ibsp); },
        refused("kp_rooms.bsp was written as IBSP and goes past Kingpin 1.21's limits"));
    logging::close();
    EXPECT_EQ(raw_lumps(bsp).first, uint32_t(Q2_BSPIDENT));
    EXPECT_EQ(KingpinLogCount("NOTICE: "), 0);

    EXPECT_EQ(kpc_light_main(args), 0);
    EXPECT_EQ(raw_lumps(bsp).first, uint32_t(Q2_QBISMIDENT));
    EXPECT_EQ(KingpinLogCount("NOTICE: "), 1);
    logging::close();
    const fs::path log = fs::path(bsp).replace_filename("kp_rooms-light.log");
    EXPECT_EQ(count_in_file(log, "NOTICE: "), 1);
    // both runs wrote their header: the second one appended
    EXPECT_EQ(count_in_file(log, " / ericw-tools "), 2);
    EXPECT_EQ(KingpinLoad(bsp).loadversion, &bspver_kp_qbsp);
}

TEST_F(kingpinOpenLevel, settleTruncated)
{
    const fs::path bsp = KingpinTestDir() / "kp_rooms_qbsp.bsp";
    KingpinRun({"-qbsp"}, KingpinMapsDir() / "kp_rooms.map", bsp);
    const std::vector<uint8_t> file = KingpinReadFile(bsp);
    KingpinWriteFile(bsp, {file.begin(), file.begin() + file.size() / 2});
    EXPECT_THAT([&] { settle(bsp, true, settle_log(bsp)); }, refused("lies outside the file"));
    KingpinWriteFile(bsp, {file.begin(), file.begin() + 5});
    EXPECT_THAT([&] { settle(bsp, true, settle_log(bsp)); }, refused("is 5 bytes, shorter than a BSP header"));
}

// -onlyents on a QBSP file: still QBSP, the entity lump replaced, the other 18 lumps kept
TEST_F(kingpinOpenLevel, onlyentsQbsp)
{
    const auto [bsp, data] = KingpinCompile("kp_onlyents.map", {"-qbsp"});
    const auto [ident, before] = raw_lumps(bsp);
    ASSERT_EQ(ident, uint32_t(Q2_QBISMIDENT));
    KingpinRun({"-onlyents"}, KingpinMapsDir() / "kp_onlyents_key.map", bsp);
    const auto [ident_after, after] = raw_lumps(bsp);
    EXPECT_EQ(ident_after, uint32_t(Q2_QBISMIDENT));
    EXPECT_NE(after[Q2_LUMP_ENTITIES], before[Q2_LUMP_ENTITIES]);
    for (size_t i = 1; i < after.size(); i++) {
        EXPECT_EQ(after[i], before[i]) << i;
    }
    EXPECT_EQ(KingpinLoad(bsp).loadversion, &bspver_kp_qbsp);
}

// a room with n point entities, each with three 100-character keys
static std::string keyed_room(int n)
{
    const std::string keys = fmt::format("\"_a\" \"{0}\"\n\"_b\" \"{0}\"\n\"_c\" \"{0}\"\n", std::string(100, 'x'));
    std::string entities;
    for (int i = 0; i < n; i++) {
        entities += fmt::format("{{\n\"classname\" \"info_notnull\"\n\"origin\" \"{} {} 128\"\n{}}}\n",
            32 + (i % 64) * 7, 32 + (i / 64) * 7, keys);
    }
    return KingpinRoomMap({}, entities);
}

// -onlyents on an IBSP file whose new entity text goes past 0x40000 bytes: refused, the .bsp kept
TEST_F(kingpinOpenLevel, onlyentsPastLimit)
{
    const fs::path map = KingpinTestDir() / "keyed.map";
    KingpinWriteText(map, keyed_room(10));
    const auto [bsp, data] = KingpinCompile(map);
    const std::vector<uint8_t> file = KingpinReadFile(bsp);

    const fs::path bigger = KingpinTestDir() / "keyed_more.map";
    KingpinWriteText(bigger, keyed_room(800));
    EXPECT_THAT([&] { KingpinRun({"-onlyents"}, bigger, bsp); },
        testing::ThrowsMessage<std::exception>(testing::AllOf(testing::HasSubstr("MAX_MAP_ENTSTRING"),
            testing::HasSubstr("compile the map without -onlyents: it is then written as QBSP"))));
    EXPECT_EQ(KingpinReadFile(bsp), file);
    EXPECT_EQ(KingpinLogCount("NOTICE"), 0);
}

TEST_F(kingpinOpenLevel, onlyentsIbspOnQbsp)
{
    const auto [bsp, data] = KingpinCompile("kp_onlyents.map", {"-qbsp"});
    const std::vector<uint8_t> file = KingpinReadFile(bsp);
    EXPECT_THAT([&] { KingpinRun({"-onlyents", "-ibsp"}, KingpinMapsDir() / "kp_onlyents_key.map", bsp); },
        refused("-ibsp asks for IBSP and"));
    EXPECT_EQ(KingpinReadFile(bsp), file);
}

TEST_F(kingpinOpenLevel, onlyentsQbspOnIbsp)
{
    const auto [bsp, data] = KingpinCompile("kp_onlyents.map");
    const std::vector<uint8_t> file = KingpinReadFile(bsp);
    EXPECT_THAT([&] { KingpinRun({"-onlyents", "-qbsp"}, KingpinMapsDir() / "kp_onlyents_key.map", bsp); },
        refused("-qbsp asks for QBSP and"));
    EXPECT_EQ(KingpinReadFile(bsp), file);
}

// a damaged QBSP file is refused by -onlyents and left as it is
TEST_F(kingpinOpenLevel, onlyentsBadQbsp)
{
    const auto [bsp, data] = KingpinCompile("kp_onlyents.map", {"-qbsp"});
    const std::vector<uint8_t> file = KingpinReadFile(bsp);
    // the texinfo lump's offset
    const size_t texinfo = 8 + 8 * 5;
    const std::pair<std::vector<uint8_t>, std::string> cases[] = {
        {{file.begin(), file.begin() + 100}, "is 100 bytes, shorter than a BSP header (160 bytes)"},
        {KingpinWithU32(file, texinfo, uint32_t(file.size() + 100)), "lump 5 (texinfos) lies outside the file"},
    };
    for (const auto &[damaged, fault] : cases) {
        SCOPED_TRACE(fault);
        KingpinWriteFile(bsp, damaged);
        EXPECT_THAT([&] { KingpinRun({"-onlyents"}, KingpinMapsDir() / "kp_onlyents_key.map", bsp); },
            refused(fault));
        EXPECT_EQ(KingpinReadFile(bsp), damaged);
    }
}
