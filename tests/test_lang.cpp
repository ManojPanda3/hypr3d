#include "hypr3d/lang.hpp"
#include "hypr3d/document.hpp"
#include "hypr3d/validate.hpp"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <iostream>
#include <numbers>
#include <string>

using namespace hypr3d;

static void requireOk(const Lang::EvalOutcome& out) {
    if (!out.ok) {
        std::cerr << "eval failed: " << out.error.code << ": " << out.error.message
                  << " line " << out.error.line << " col " << out.error.column << "\n";
    }
    assert(out.ok);
}

static void requireNear(double actual, double expected, double epsilon = 1e-9) {
    if (!(std::fabs(actual - expected) <= epsilon)) {
        std::cerr << "expected " << expected << " got " << actual << "\n";
    }
    assert(std::fabs(actual - expected) <= epsilon);
}

static void requireNoGeometryErrors(const Lang::Value& findings) {
    assert(findings.isList());
    for (const auto& finding : findings.asList()) {
        const std::string& text = finding.asString();
        assert(text.rfind("error ", 0) != 0);
        assert(text.find("boundary_edge") == std::string::npos);
        assert(text.find("non_manifold_edge") == std::string::npos);
        assert(text.find("flipped_winding") == std::string::npos);
    }
}

int main() {
    Document doc;
    Lang::RuntimeState state;
    auto out = Lang::evaluate(R"(
        w = 2
        h = 1.5
        box("crate", w, w, h)
        crate = box("crate2", 1, 1, 1)
        _local = 3
        vals = [i * 2 for i in range(4) if i > 0]
        def twice(x) = x * 2
        y = twice(4)
        crate | move(0, 0, 1)
    )", doc, state);
    requireOk(out);
    assert(doc.objects.count("crate") == 1);
    assert(doc.objects.count("crate2") == 1);
    assert(state.globals.count("_local") == 0);
    assert(state.globals["y"].asNumber() == 8.0);
    assert(state.globals["vals"].asList().size() == 3);

    auto bad = Lang::evaluate("box2(1,1,1)\n", doc, state);
    assert(!bad.ok);
    assert(bad.error.code == "PARSE_ERROR" || bad.error.code == "UNKNOWN_OPERATION");
    assert(bad.error.line >= 1);
    assert(bad.error.column >= 1);
    assert(!bad.error.suggestion.empty());

    auto sel = Lang::evaluate(R"(
        sphere("orb", 1, 12, 6)
        faces = select("orb", normal="+z")
        n = len(faces)
    )", doc, state);
    requireOk(sel);

    Document doc2;
    Lang::RuntimeState state2;
    auto advanced = Lang::evaluate(R"(
        def build(i):
            box("blk" + str(i), 1, 1, 1)
            move("blk" + str(i), i, 0, 0)
        for i in range(3):
            build(i)
        profile("kit")
        intent("blk0", "seated")
        cone("frustum", 2, 4, 24, top_radius=1)
        loft("lofted", circles=[1, 1.5, 0.5], z=[0, 2, 4], sides=12)
        revolve("lathe", profile=[[0.5, 0], [1, 0], [1, 1], [0.5, 1]], segments=12)
        sweep("pipe", path=[[0, 0, 0], [0, 0, 2], [1, 0, 4]], radius=0.25, sides=8)
        vals = [10, 20, 30]
        x = vals[-1] % 7
        txt = format("x=%d f=%.1f s=%s", x, 1.5, str("ok"))
        expect(txt == "x=2 f=1.5 s=ok")
        smooth("blk0")
        auto_smooth("frustum", angle=30)
        flat("blk0")
        inst("blk_inst", "blk0", position=[0, 3, 0])
        unwrap("blk0", pack=true, padding=0.05)
    )", doc2, state2);
    requireOk(advanced);
    assert(doc2.profile == "kit");
    assert(doc2.objects.count("blk0") == 1);
    assert(doc2.objects.count("blk2") == 1);
    assert(doc2.objects.at("blk0").tags.count("intent:seated") == 1);
    assert(doc2.objects.at("blk0").mesh.faces[0].smooth == false);
    assert(doc2.objects.at("frustum").mesh.faces.size() == 26);
    assert(doc2.objects.at("lofted").mesh.faces.size() == 26);
    assert(doc2.objects.at("lathe").mesh.faces.size() == 48);
    assert(doc2.objects.at("pipe").mesh.faces.size() == 18);
    assert(doc2.objects.count("blk_inst") == 1);
    assert(doc2.objects.at("blk_inst").mesh.faces.size() == 6);
    assert(doc2.objects.at("blk_inst").mesh.positions.size() ==
           doc2.objects.at("blk0").mesh.positions.size());
    for (std::size_t i = 0; i < doc2.objects.at("blk_inst").mesh.positions.size(); ++i) {
        const auto& base = doc2.objects.at("blk0").mesh.positions[i];
        const auto& copy = doc2.objects.at("blk_inst").mesh.positions[i];
        requireNear(copy.x, base.x);
        requireNear(copy.y, base.y + 3.0);
        requireNear(copy.z, base.z);
    }
    requireNear(doc2.objects.at("blk1").mesh.positions[0].x -
                    doc2.objects.at("blk0").mesh.positions[0].x,
                1.0);
    requireNear(doc2.objects.at("blk2").mesh.positions[0].x -
                    doc2.objects.at("blk0").mesh.positions[0].x,
                2.0);
    {
        std::size_t smoothFrustumFaces = 0;
        for (const auto& face : doc2.objects.at("frustum").mesh.faces) {
            if (face.smooth) ++smoothFrustumFaces;
        }
        assert(smoothFrustumFaces > 0 && smoothFrustumFaces < 26);
    }
    double minU = 1.0, minV = 1.0, maxU = 0.0, maxV = 0.0;
    for (const auto& face : doc2.objects.at("blk0").mesh.faces) {
        for (const auto& uv : face.uvs) {
            assert(uv.x >= 0.0 && uv.x <= 1.0);
            assert(uv.y >= 0.0 && uv.y <= 1.0);
            minU = std::min(minU, uv.x);
            maxU = std::max(maxU, uv.x);
            minV = std::min(minV, uv.y);
            maxV = std::max(maxV, uv.y);
        }
    }
    assert(minU >= 0.05 - 1e-6 && maxU <= 0.95 + 1e-6);
    assert(minV >= 0.05 - 1e-6 && maxV <= 0.95 + 1e-6);

    Document doc3;
    Lang::RuntimeState state3;
    auto values = Lang::evaluate(R"(
        vals = [10, 20, 30]
        first = vals[0]
        last = vals[-1]
        word = "hypr3d"
        ch = word[1]
        word_last = word[-1]
        pct = vals[-1] % 7
        txt = format("x=%d f=%.2f s=%s", 7, 1.25, str(3.5))
        braces = format("{0}-{}-{}", "a", 2, "c")
        expect(first == 10)
        expect(last == 30)
        expect(ch == "y")
        expect(word_last == "d")
        expect(pct == 2)
        expect(txt == "x=7 f=1.25 s=3.5")
        expect(braces == "a-2-c")
        s0 = sin(0)
        c0 = cos(0)
        t0 = tan(0)
        as1 = asin(1)
        ac1 = acos(1)
        at1 = atan(1)
        a2 = atan2(1, 1)
        sq = sqrt(9)
        pw = pow(2, 5)
        ab = abs(-4.5)
        mn = min([5, 2, 9])
        mx = max(3, 7)
        fl = floor(2.9)
        ce = ceil(2.1)
        ro = round(2.5)
        lp = lerp(0, 10, 0.25)
        pv = pi()
        ra = radians(180)
        de = degrees(pi())
        sg = sign(-3)
        sz = sign(0)
    )", doc3, state3);
    requireOk(values);
    const auto numberGlobal = [&](const std::string& name) {
        return state3.globals.at(name).asNumber();
    };
    requireNear(numberGlobal("s0"), 0.0);
    requireNear(numberGlobal("c0"), 1.0);
    requireNear(numberGlobal("t0"), 0.0);
    requireNear(numberGlobal("as1"), std::numbers::pi / 2.0);
    requireNear(numberGlobal("ac1"), 0.0);
    requireNear(numberGlobal("at1"), std::numbers::pi / 4.0);
    requireNear(numberGlobal("a2"), std::numbers::pi / 4.0);
    requireNear(numberGlobal("sq"), 3.0);
    requireNear(numberGlobal("pw"), 32.0);
    requireNear(numberGlobal("ab"), 4.5);
    requireNear(numberGlobal("mn"), 2.0);
    requireNear(numberGlobal("mx"), 7.0);
    requireNear(numberGlobal("fl"), 2.0);
    requireNear(numberGlobal("ce"), 3.0);
    requireNear(numberGlobal("ro"), 3.0);
    requireNear(numberGlobal("lp"), 2.5);
    requireNear(numberGlobal("pv"), std::numbers::pi);
    requireNear(numberGlobal("ra"), std::numbers::pi);
    requireNear(numberGlobal("de"), 180.0);
    requireNear(numberGlobal("sg"), -1.0);
    requireNear(numberGlobal("sz"), 0.0);

    Document doc4;
    Lang::RuntimeState state4;
    auto geometry = Lang::evaluate(R"(
        material("resin", base_color="#8899aa")
        cone("frustum2", 2, 4, 24, top_radius=1)
        loft("lofted2", circles=[1, 1.5, 0.5], z=[0, 2, 4], sides=12)
        revolve("lathe2", profile=[[0.5, 0], [1, 0], [1, 1], [0.5, 1]], segments=12)
        revolve("lathe_axis", profile=[[0, 0], [1, 0], [1, 1], [0, 1]], segments=12)
        revolve("lathe_partial", profile=[[0, 0], [1, 0], [1, 2], [0, 1.5]], segments=12, angle=180, caps=true)
        sweep("pipe2", path=[[0, 0, 0], [0, 0, 2], [1, 0, 4]], radius=0.25, sides=8)
        assign_material(target="frustum2", material="resin")
        assign_material(target="lofted2", material="resin")
        assign_material(target="lathe2", material="resin")
        assign_material(target="lathe_axis", material="resin")
        assign_material(target="lathe_partial", material="resin")
        assign_material(target="pipe2", material="resin")
        intent("frustum2", "seated")
        intent("lofted2", "seated")
        intent("lathe2", "seated")
        intent("lathe_axis", "seated")
        intent("lathe_partial", "seated")
        intent("pipe2", "seated")
        frustum_report = validate("frustum2")
        loft_report = validate("lofted2")
        lathe_report = validate("lathe2")
        axis_report = validate("lathe_axis")
        partial_report = validate("lathe_partial")
        sweep_report = validate("pipe2")
        box("smooth_box", 1, 1, 1)
        smooth("smooth_box")
        box("flat_box", 1, 1, 1)
        smooth("flat_box")
        flat("flat_box")
        cylinder("auto_cyl", 1, 2, 12)
        auto_smooth("auto_cyl", angle=30)
    )", doc4, state4);
    requireOk(geometry);
    requireNoGeometryErrors(state4.globals.at("frustum_report"));
    requireNoGeometryErrors(state4.globals.at("loft_report"));
    requireNoGeometryErrors(state4.globals.at("lathe_report"));
    requireNoGeometryErrors(state4.globals.at("axis_report"));
    requireNoGeometryErrors(state4.globals.at("partial_report"));
    requireNoGeometryErrors(state4.globals.at("sweep_report"));
    assert(state4.globals.at("lathe_report").asList().empty());
    assert(state4.globals.at("axis_report").asList().empty());
    assert(state4.globals.at("partial_report").asList().empty());
    assert(doc4.objects.at("frustum2").mesh.faces.size() == 26);
    assert(doc4.objects.at("lofted2").mesh.faces.size() == 26);
    assert(doc4.objects.at("lathe2").mesh.faces.size() == 48);
    assert(doc4.objects.at("lathe_axis").mesh.faces.size() == 36);
    assert(doc4.objects.at("lathe_partial").mesh.faces.size() == 38);
    assert(doc4.objects.at("pipe2").mesh.faces.size() == 18);
    for (const auto& face : doc4.objects.at("smooth_box").mesh.faces) {
        assert(face.smooth);
    }
    for (const auto& face : doc4.objects.at("flat_box").mesh.faces) {
        assert(!face.smooth);
    }
    {
        std::size_t smoothFaces = 0;
        for (const auto& face : doc4.objects.at("auto_cyl").mesh.faces) {
            if (face.smooth) ++smoothFaces;
        }
        assert(smoothFaces > 0);
        assert(smoothFaces < doc4.objects.at("auto_cyl").mesh.faces.size());
    }

    {
        Document doc5;
        Lang::RuntimeState state5;
        auto cadOut = Lang::evaluate(R"(
            cad()
            box("solid", 2, 2, 2)
            move("solid", 1, 2, 3)
            plane("open", 2, 2)
        )", doc5, state5);
        requireOk(cadOut);
        assert(doc5.profile == "cad");
        const auto cadFindings = validateDocument(doc5, doc5.profile, doc5.overrides);
        bool solidHasFinding = false;
        bool openBoundaryError = false;
        for (const Finding& finding : cadFindings) {
            if (finding.entity == "solid") solidHasFinding = true;
            if (finding.entity == "open" && finding.rule == "boundary_edge" &&
                finding.severity == Severity::Error) {
                openBoundaryError = true;
            }
        }
        assert(!solidHasFinding);
        assert(openBoundaryError);

        auto relaxed = Lang::evaluate("cad(watertight=false, strict=false)\n", doc5, state5);
        requireOk(relaxed);
        const auto relaxedFindings = validateDocument(doc5, doc5.profile, doc5.overrides);
        bool boundaryWarning = false;
        for (const Finding& finding : relaxedFindings) {
            if (finding.entity == "open" && finding.rule == "boundary_edge" &&
                finding.severity == Severity::Warning) {
                boundaryWarning = true;
            }
        }
        assert(boundaryWarning);

        auto off = Lang::evaluate("cad(false)\n", doc5, state5);
        requireOk(off);
        assert(doc5.profile == "prop");
        assert(!doc5.overrides.contains("watertight"));
    }

    {
        // Regression: a sibling statement after a nested indented block inside
        // def/for blocks used to fail with "expected newline or dedent".
        Document doc6;
        Lang::RuntimeState state6;
        auto nested = Lang::evaluate(R"(
            def add_squares(n):
                _s = 0
                for i in range(n):
                    _s = _s + i * i
                box("helper_box", 1, 1, 1)
                _s
            for j in range(2):
                for k in range(2):
                    _t = j + k
                box("loop_" + str(j), 1, 1, 1)
            add_squares(3)
        )", doc6, state6);
        requireOk(nested);
        assert(doc6.objects.count("helper_box") == 1);
        assert(doc6.objects.count("loop_0") == 1);
        assert(doc6.objects.count("loop_1") == 1);
    }

    std::cout << "language tests passed\n";
    return 0;
}
