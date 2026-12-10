#include <iostream>
#include <string_view>

int main(int argc, char* argv[])
{
    const std::string_view option = argc == 2 ? argv[1] : "--version";
    if (argc > 2 || (option != "--version" && option != "--hello")) {
        std::cerr << "Usage: librecom-hub [--version | --hello]\n";
        return 1;
    }

    if (option == "--hello") {
        std::cout << "Hello from ";
    }
    std::cout << "LibreCom Hub " << LIBRECOM_HUB_VERSION << '\n';
    return 0;
}
