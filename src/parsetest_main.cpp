#include "script.h"

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "Usage: %s <script_or_dir> [...]\n", argv[0]);
        return 1;
    }
    int total = 0, failed = 0;
    for (int i = 1; i < argc; i++) {
        higu::fs::path p(argv[i]);
        auto check_file = [&](const higu::fs::path& f) {
            total++;
            std::string src = higu::read_file_text(f);
            higu::CompiledScript cs;
            if (!higu::compile_buriko_script(f.stem().string(), src, cs)) {
                failed++;
                std::fprintf(stderr, "FAIL %s: %s\n", f.c_str(), cs.parsed.error.c_str());
            }
        };
        if (higu::fs::is_directory(p)) {
            for (const auto& e : higu::fs::recursive_directory_iterator(p)) {
                if (e.is_regular_file() && higu::to_lower(e.path().extension().string()) == ".txt") {
                    check_file(e.path());
                }
            }
        } else {
            check_file(p);
        }
    }
    std::printf("Parsed %d scripts, %d failures.\n", total, failed);
    return failed == 0 ? 0 : 1;
}
