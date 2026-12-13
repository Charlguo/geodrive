#include <cstdio>
#include <cstring>
#include <exception>
#include <stdexcept>
#include <string>

#include "app/app.hpp"

namespace {

void usage() {
    std::puts(
        "geodrive - drive anywhere on Earth\n"
        "\n"
        "Usage: geodrive [--lat DEG --lon DEG] [--heading DEG] [--cache DIR] [--threads N]\n"
        "                [--autodrive] [--aerial] [--screenshot FILE.png] [--screenshot-delay SEC]\n"
        "\n"
        "  --lat, --lon        starting point (default: Yosemite Valley)\n"
        "  --heading           direction to face, degrees clockwise from north\n"
        "  --cache             where downloaded tiles are kept\n"
        "  --threads           parallel tile downloads (default 4)\n"
        "  --autodrive         hold the accelerator down\n"
        "  --aerial            start in the free camera, high above the vehicle\n"
        "  --screenshot        once terrain has loaded, save a PNG and quit\n"
        "  --screenshot-delay  seconds to wait after loading before the screenshot (default 3)\n"
        "\n"
        "In game: F12 saves a screenshot to the current folder.");
}

}  // namespace

int main(int argc, char** argv) {
    app::Options options;
    try {
        for (int i = 1; i < argc; ++i) {
            const std::string arg = argv[i];
            const auto next = [&]() -> std::string {
                if (i + 1 >= argc) throw std::invalid_argument(arg + " needs a value");
                return argv[++i];
            };
            if (arg == "--lat") options.start.lat_deg = std::stod(next());
            else if (arg == "--lon") options.start.lon_deg = std::stod(next());
            else if (arg == "--heading") options.start_heading_deg = std::stod(next());
            else if (arg == "--cache") options.cache_dir = next();
            else if (arg == "--threads") options.threads = std::stoi(next());
            else if (arg == "--autodrive") options.autodrive = true;
            else if (arg == "--aerial") options.aerial = true;
            else if (arg == "--screenshot") options.screenshot = next();
            else if (arg == "--screenshot-delay") options.screenshot_delay = std::stod(next());
            else if (arg == "--help" || arg == "-h") {
                usage();
                return 0;
            } else {
                throw std::invalid_argument("unknown option " + arg);
            }
        }
    } catch (const std::exception& e) {
        std::fprintf(stderr, "%s\n\n", e.what());
        usage();
        return 2;
    }
    return app::run(options);
}
