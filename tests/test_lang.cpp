#include "hypr3d/lang.hpp"
#include "hypr3d/document.hpp"

#include <cassert>
#include <iostream>
#include <string>

using namespace hypr3d;

static void requireOk(const Lang::EvalOutcome& out) {
    if (!out.ok) {
        std::cerr << "eval failed: " << out.error.code << ": " << out.error.message
                  << " line " << out.error.line << " col " << out.error.column << "\n";
    }
    assert(out.ok);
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

    std::cout << "language tests passed\n";
    return 0;
}
