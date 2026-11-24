#include <binoriq/cli/run.hpp>

#include <string_view>
#include <iostream>
#include <vector>

int main(int argc, char** argv)
{
    std::ios::sync_with_stdio(false);

    const std::vector<std::string_view> args(argc > 0 ? argv + 1 : argv, argv + argc);

    return binoriq::cli::run(args, std::cout, std::cerr);
}
