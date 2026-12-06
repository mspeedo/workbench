#include "effect_preprocessor.hpp"
#include <iostream>
#include <string>
int main(int argc, char **argv) {
    if (argc != 3) return 2;
    reshadefx::preprocessor pp;
    pp.add_macro_definition("__RESHADE__", "60000");
    pp.add_macro_definition("BUFFER_WIDTH", "3440");
    pp.add_macro_definition("BUFFER_HEIGHT", "1440");
    pp.add_macro_definition("BUFFER_RCP_WIDTH", "(1.0 / 3440.0)");
    pp.add_macro_definition("BUFFER_RCP_HEIGHT", "(1.0 / 1440.0)");
    pp.add_macro_definition("BUFFER_COLOR_SPACE", std::string(argv[2])=="sdr" ? "1" : "3");
    if (std::string(argv[2])=="all") {
        for (auto k : {"PQHDRLUT_ENABLE","ENABLE_APL_GRAPH","PER_APL_BOOST_STRENGTH_ENABLE","ENABLE_UI_TOOLTIPS"})
            pp.add_macro_definition(k, "1");
    }
    if (!pp.append_file(argv[1])) {
        std::cerr << pp.errors(); return 1;
    }
    std::cerr << pp.errors();
    std::cout << pp.output();
}
