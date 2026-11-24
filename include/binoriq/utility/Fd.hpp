#pragma once

namespace binoriq::utility {
    //* Владеет файловым дескриптором и закрывает его в деструкторе. Пустой Fd хранит -1
    class Fd
    {
        public:
            //* Создание и копирование

            Fd           ()       noexcept;
            explicit Fd  (int fd) noexcept;

            Fd           (const Fd&) = delete;
            Fd& operator=(const Fd&) = delete;

            Fd           (Fd&& other) noexcept;
            Fd& operator=(Fd&& other) noexcept;

            ~Fd          ();

            //* Доступ

            [[nodiscard]] int get() const noexcept;

            [[nodiscard]] explicit operator bool() const noexcept;

            //* Методы

            //* Отдаёт дескриптор, не закрывая его. Fd после этого пустой
            [[nodiscard]] int release() noexcept;

            //* Закрывает дескриптор, у пустого Fd ничего не делает. assert ловит EBADF:
            //* номер уже закрыт кем-то другим, то есть владение где-то нарушено
            void close() noexcept;

        private:
            //* Поля

            int fd_;
    };
}
