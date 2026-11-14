#pragma once

//* Набор лямбд как одна перегрузка: для std::visit по variant. Если для какой-то
//* альтернативы лямбды нет, код не компилируется, поэтому обобщённую лямбду
//* `[](const auto&)` сюда не кладут: она молча проглотит забытый случай.
//* Шаблон вывода не нужен: в C++20 он выводится для агрегата сам
namespace binoriq::utility {
    template<typename ...Lambdas>
    struct Overloaded : Lambdas...
    {
        using Lambdas::operator()...;
    };
}
