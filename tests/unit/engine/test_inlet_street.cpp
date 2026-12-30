/**
 * @file test_inlet_street.cpp
 * @brief Street inlet tests: unit consistency (US vs SI give the same capture)
 *        and the input error for an on-grade inlet without a STREET section.
 *
 * @details The model is generated in memory in two unit systems with the same
 *          physical values. The inlet's captured share of the street flow must
 *          be the same in both, which catches inlet geometry read in project
 *          units where the HEC-22 formulas expect feet.
 *
 * @ingroup engine_tests
 */

#include <gtest/gtest.h>

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include <openswmm/engine/openswmm_engine.h>

namespace {

namespace fs = std::filesystem;

constexpr double kFtToM   = 0.3048;   // metres per foot
constexpr double kCfsToLps = 28.3168; // litres per second per cfs

// Physical model written in feet and cfs; converted to metres and LPS for SI.
struct Units {
    bool   si;
    double len(double ft) const { return si ? ft * kFtToM : ft; }
    double flow(double cfs) const { return si ? cfs * kCfsToLps : cfs; }
    std::string name() const { return si ? "SI" : "US"; }
};

std::string num(double v) {
    std::ostringstream os;
    os.precision(9);
    os << v;
    return os.str();
}

// Street inlet model. With `street` false, the conduit is circular (no STREET
// cross-section) and the on-grade inlet has nothing to take its geometry from.
std::string build_inp(const Units& u, bool street) {
    std::ostringstream s;
    s << "[TITLE]\nStreet inlet unit consistency\n\n"
      << "[OPTIONS]\n"
      << "FLOW_UNITS           " << (u.si ? "LPS" : "CFS") << "\n"
      << "INFILTRATION         HORTON\n"
      << "FLOW_ROUTING         DYNWAVE\n"
      << "START_DATE           01/01/2020\n"
      << "START_TIME           00:00:00\n"
      << "REPORT_START_DATE    01/01/2020\n"
      << "REPORT_START_TIME    00:00:00\n"
      << "END_DATE             01/01/2020\n"
      << "END_TIME             00:20:00\n"
      << "SWEEP_START          01/01\n"
      << "SWEEP_END            12/31\n"
      << "DRY_DAYS             0\n"
      << "REPORT_STEP          00:01:00\n"
      << "WET_STEP             00:00:30\n"
      << "DRY_STEP             01:00:00\n"
      << "ROUTING_STEP         0:00:05\n\n";

    s << "[TIMESERIES]\n"
      << "TS1  0:00  0.0\n"
      << "TS1  0:02  " << num(u.flow(1.0)) << "\n"
      << "TS1  0:10  " << num(u.flow(1.0)) << "\n"
      << "TS1  0:12  0.0\n\n";

    s << "[INFLOWS]\n"
      << "JA  FLOW  TS1  FLOW  1.0  1.0\n\n";

    s << "[JUNCTIONS]\n"
      << ";;Name  Elevation  MaxDepth  InitDepth  SurDepth  Aponded\n"
      << "JA  " << num(u.len(10.0)) << "  " << num(u.len(3.0)) << "  0  0  0\n"
      << "JB  " << num(u.len(9.7)) << "  " << num(u.len(3.0)) << "  0  0  0\n"
      << "CN  " << num(u.len(9.0)) << "  " << num(u.len(3.0)) << "  0  0  0\n\n";

    s << "[OUTFALLS]\n"
      << ";;Name  Elevation  Type  Gated\n"
      << "O1  " << num(u.len(8.0)) << "  FREE  NO\n\n";

    s << "[CONDUITS]\n"
      << ";;Name  From  To  Length  Roughness  InOffset  OutOffset\n"
      << "S1  JA  JB  " << num(u.len(60.0)) << "  0.016  0  0\n"
      << "C2  CN  O1  " << num(u.len(60.0)) << "  0.013  0  0\n\n";

    s << "[XSECTIONS]\n"
      << ";;Link  Shape  Geom1\n";
    if (street) s << "S1  STREET  STR1\n";
    else        s << "S1  CIRCULAR  " << num(u.len(1.5)) << "\n";
    s << "C2  CIRCULAR  " << num(u.len(1.5)) << "\n\n";

    if (street) {
        // Name Tcrown Hcurb Sx nRoad a W Sides Tback Sback nBack
        s << "[STREETS]\n"
          << ";;Name  Tcrown  Hcurb  Sx  nRoad  a  W  Sides  Tback  Sback  nBack\n"
          << "STR1  " << num(u.len(10.0)) << "  " << num(u.len(0.5)) << "  2.0  0.016  "
          << num(u.len(0.16)) << "  " << num(u.len(2.0)) << "  2  0  0  0\n\n";
    }

    s << "[INLETS]\n"
      << ";;Name  Type  Length  Width  GrateType\n"
      << "IN1  GRATE  " << num(u.len(2.5)) << "  " << num(u.len(0.8))
      << "  P_BAR-30\n\n";

    s << "[INLET_USAGE]\n"
      << ";;Conduit  Inlet  Node  Number  %Clog  Qmax  aLocal  wLocal  Placement\n"
      << "S1  IN1  CN  1  0  0  0  0  AUTOMATIC\n\n";

    s << "[REPORT]\nINPUT NO\nCONTROLS NO\nSUBCATCHMENTS NONE\nNODES NONE\nLINKS ALL\n";
    return s.str();
}

// Runs the model to completion; returns the open status and the report path.
int run_model(const std::string& inp_text, const fs::path& dir, const std::string& tag,
              fs::path& rpt_out) {
    fs::create_directories(dir);
    const fs::path inp = dir / (tag + ".inp");
    rpt_out = dir / (tag + ".rpt");
    const fs::path out = dir / (tag + ".out");
    {
        std::ofstream f(inp);
        f << inp_text;
    }
    SWMM_Engine e = swmm_engine_create();
    if (e == nullptr) return -1;
    const int rc = swmm_engine_open(e, inp.string().c_str(), rpt_out.string().c_str(),
                                    out.string().c_str(), nullptr);
    if (rc == SWMM_OK) {
        if (swmm_engine_initialize(e) == SWMM_OK && swmm_engine_start(e, 1) == SWMM_OK) {
            double elapsed = 0.0;
            int steps = 0;
            do {
                if (swmm_engine_step(e, &elapsed) != SWMM_OK) break;
                ++steps;
            } while (elapsed > 0.0 && steps < 1000000);
            swmm_engine_end(e);
            swmm_engine_report(e);
        }
    }
    swmm_engine_close(e);
    swmm_engine_destroy(e);
    return rc;
}

// Reads "Pcnt Captured" for one inlet from the Street Inlet Flow Summary.
// Columns: Conduit  Inlet  Peak  Pcnt Captured  Pcnt Bypassed  Captured  Bypassed.
bool read_capture_pct(const fs::path& rpt, const std::string& conduit,
                      const std::string& inlet, double& pct) {
    std::ifstream f(rpt);
    std::string line;
    bool in_summary = false;
    while (std::getline(f, line)) {
        if (line.find("Street Inlet Flow Summary") != std::string::npos) in_summary = true;
        if (!in_summary) continue;
        std::istringstream ls(line);
        std::vector<std::string> tok;
        std::string t;
        while (ls >> t) tok.push_back(t);
        if (tok.size() == 7 && tok[0] == conduit && tok[1] == inlet) {
            pct = std::stod(tok[3]);
            return true;
        }
    }
    return false;
}

TEST(StreetInlet, CaptureIsTheSameInUsAndSiUnits) {
    const fs::path dir = fs::temp_directory_path() / "openswmm_inlet_units";
    fs::path rpt_us, rpt_si;

    ASSERT_EQ(run_model(build_inp(Units{false}, true), dir, "us", rpt_us), SWMM_OK);
    ASSERT_EQ(run_model(build_inp(Units{true}, true), dir, "si", rpt_si), SWMM_OK);

    double cap_us = 0.0, cap_si = 0.0;
    ASSERT_TRUE(read_capture_pct(rpt_us, "S1", "IN1", cap_us)) << rpt_us;
    ASSERT_TRUE(read_capture_pct(rpt_si, "S1", "IN1", cap_si)) << rpt_si;

    // The inlet must actually capture part of the flow, or the comparison means nothing.
    EXPECT_GT(cap_us, 1.0);
    EXPECT_LT(cap_us, 99.0);
    EXPECT_NEAR(cap_si, cap_us, 0.05)
        << "SI capture " << cap_si << " % differs from US capture " << cap_us << " %";
}

TEST(StreetInlet, OnGradeInletWithoutStreetSectionIsAnInputError) {
    const fs::path dir = fs::temp_directory_path() / "openswmm_inlet_nostreet";
    fs::path rpt;
    const int rc = run_model(build_inp(Units{false}, false), dir, "nostreet", rpt);
    EXPECT_NE(rc, SWMM_OK) << "a GRATE on a conduit without a STREET section must not load";
}

}  // namespace
