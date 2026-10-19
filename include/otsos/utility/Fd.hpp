#pragma once

namespace otsos::utility {
	class Fd
	{
		public:
			Fd           ()       noexcept;
			explicit Fd  (int fd) noexcept;

			Fd           (const Fd&) = delete;
			Fd& operator=(const Fd&) = delete;

			Fd           (Fd&& other) noexcept;
			Fd& operator=(Fd&& other) noexcept;

			~Fd          ();

			int  get()     const noexcept;
			int  release() noexcept;
			void close()   noexcept;

			explicit operator bool() const noexcept;

		private:
			int fd_;
	};
}