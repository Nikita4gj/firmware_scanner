#include <string.h>
#include <math.h>

extern "C" int fixture_add(int a, int b)
{
    return a + b;
}

int        fixture_global_counter = 0;
static int fixture_local_counter  = 0;

extern "C" __attribute__((visibility("hidden"))) bool zero_check(int d)
{
    return d == 0;
}

extern "C" int fixture_int_mult(int a, int b)
{
    return a * b;
}

extern "C" double fixture_int_divide(int a, int b)
{
    if(zero_check(b))
        return INFINITY;

    return a / static_cast<double>(b);
}

extern "C" size_t fixture_name_length(const char* name)
{
    return strlen(name);
}
