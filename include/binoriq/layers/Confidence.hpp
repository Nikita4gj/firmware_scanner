#pragma once

namespace binoriq::layers {
    //* Уверенность находки. Больше значение — выше уверенность: low < medium < high,
    //* поэтому наибольшая из нескольких — std::max. В вывод идёт текст, а не число
    enum class Confidence : int
    {
        low    = 1,
        medium = 2,
        high   = 3
    };
}
