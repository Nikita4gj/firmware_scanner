#include <binoriq/version.hpp>

#include <iostream>
#include <cstdlib>

int main(int argc, char** argv)
{
    std::ios::sync_with_stdio(false);

    std::cout << "Hello from cli\n";
    std::cout << "Version: " << binoriq::version() << "\n";
    std::cout << "Argv: \n";
    for(int i = 0; i < argc; ++i)
        std::cout << argv[i] << "\n";

    return EXIT_SUCCESS;
}