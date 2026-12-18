#include "loader/desktop_app.h"
#include "loader/mainui.h"

#include <cstdlib>
#include <cstring>

int main(int argc, char** argv)
{
    // Automation / verification path:
    //   "VMP Keygen.exe" --gen <HWID> "<Name>" <YYYY> <MM> <DD> <outDir>
    if (argc >= 8 && std::strcmp(argv[1], "--gen") == 0)
    {
        return solace::main_ui::generate_selftest(
            argv[2], argv[3], std::atoi(argv[4]), std::atoi(argv[5]),
            std::atoi(argv[6]), argv[7]);
    }

    return solace::runtime::run_desktop_app();
}
