#include <iostream>
#include <cstdlib>

#include "version.hpp"

int main(int argc, char** argv)
{
    std::cout << "Hello from cli" << std::endl;
    std::cout << "Version: " << otsos::version() << std::endl; 
    std::cout << "Argv: " << std::endl;
    for(int i = 0; i < argc; ++i)
        std::cout << argv[i] << std::endl;

    return EXIT_SUCCESS;
}