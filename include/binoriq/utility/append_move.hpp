#pragma once

#include <iterator>
#include <utility>
#include <vector>

namespace binoriq::utility {
    //* Переносит элементы src в конец dest перемещением, src после вызова пуст.
    //* Пустой dest забирает буфер src целиком, без поэлементного переноса. Иначе insert
    //* сам выделяет память один раз: число элементов он знает по итераторам
    template <typename T>
    void append_move(std::vector<T>& dest, std::vector<T>&& src)
    {
        if(&dest == &src || src.empty())
            return;

        if(dest.empty())
        {
            dest = std::move(src);
            src.clear();
            return;
        }

        dest.insert(dest.end(), std::make_move_iterator(src.begin()), std::make_move_iterator(src.end()));
        src.clear();
    }
}
