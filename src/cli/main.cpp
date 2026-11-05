#include <binoriq/cli/run.hpp>

#include <iostream>
#include <string>
#include <vector>
#include <span>

int main(int argc, char** argv)
{
    std::ios::sync_with_stdio(false);

    const std::vector<std::string_view> args(argv + 1, argv + argc);

    return binoriq::cli::run(args, std::cout, std::cerr);
}
