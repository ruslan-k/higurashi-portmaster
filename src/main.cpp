#include "engine.h"

static void print_usage(const char* prog) {
    std::printf("Higurashi Native Runtime (higu-native) - Zero-Box64 ARM64/x86_64 Engine\n"
                "Usage: %s --data <path_to_HigurashiEpXX_Data_or_StreamingAssets> [options]\n"
                "Options:\n"
                "  --data <dir>         Game data directory (or StreamingAssets)\n"
                "  --meta <dir>         Chapter metadata directory (data/chapters)\n"
                "  --episode <ep01..10> Force episode id\n"
                "  --width <px>         Window width (default 640)\n"
                "  --height <px>        Window height (default 480)\n"
                "  --fullscreen         Launch fullscreen (default on handhelds)\n"
                "  --windowed           Launch windowed\n"
                "  --test-script <file> Run automated UI/mouse/gameplay test script\n",
                prog);
}

int main(int argc, char** argv) {
    higu::fs::path data_dir;
    higu::fs::path meta_dir;
    std::string episode;
    int win_w = 640;
    int win_h = 480;
    bool fullscreen = false;
    higu::fs::path test_script;

    std::string start_script;

    // Respect PortMaster / Arch-R display env vars by default
    if (const char* dw = std::getenv("DISPLAY_WIDTH"); dw && *dw) win_w = std::max(320, std::atoi(dw));
    if (const char* dh = std::getenv("DISPLAY_HEIGHT"); dh && *dh) win_h = std::max(240, std::atoi(dh));
    if (std::getenv("CFW_NAME") || std::getenv("PORTMASTER")) fullscreen = true;

    for (int i = 1; i < argc; i++) {
        std::string a = argv[i];
        if ((a == "--data" || a == "-d") && i + 1 < argc) data_dir = argv[++i];
        else if (a == "--meta" && i + 1 < argc) meta_dir = argv[++i];
        else if (a == "--episode" && i + 1 < argc) episode = argv[++i];
        else if (a == "--start-script" && i + 1 < argc) start_script = argv[++i];
        else if (a == "--width" && i + 1 < argc) win_w = std::atoi(argv[++i]);
        else if (a == "--height" && i + 1 < argc) win_h = std::atoi(argv[++i]);
        else if (a == "--fullscreen") fullscreen = true;
        else if (a == "--windowed") fullscreen = false;
        else if (a == "--test-script" && i + 1 < argc) test_script = argv[++i];
        else if (a == "--help" || a == "-h") { print_usage(argv[0]); return 0; }
        else if (data_dir.empty()) data_dir = a;
    }

    if (data_dir.empty()) {
        data_dir = higu::fs::current_path();
    }

    higu::GameEngine engine;
    if (!engine.init(data_dir, meta_dir, episode, win_w, win_h, fullscreen, start_script)) {
        std::fprintf(stderr, "Failed to initialize Higurashi native runtime.\n");
        return 1;
    }

    if (!test_script.empty()) {
        engine.load_test_script(test_script);
    }

    int rc = engine.run();
    engine.shutdown();
    return rc;
}
