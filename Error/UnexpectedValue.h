#pragma once
#include "Common.h"
#include <stdexcept>
#include <sstream>
namespace Error {
	template<class T>class UnexpectedValue : public std::runtime_error, public Common {
		T value;
	public:
		UnexpectedValue
		( const char                * const _Message
		, T                           const value   
		, const std::source_location&       source_location = std::source_location::current()
		)
			: std::runtime_error{ _Message        }
			, Common            { source_location }
			, value             { value           }
		{
		}
		char const* what() const noexcept override
		{
			try {
				std::ostringstream ostm;
				ostm << std::runtime_error::what() << ": returned unexpected value " << value;
				return message(ostm.str().c_str());
			}
			catch (const std::exception& e) {
				Common::log(e);
				return __FILE__ "(" _CRT_STRINGIZE(__LINE__) "): " "An error occurred while constructing the error message.";
			}
		}
		void log() const
		{
			Common::log(*this);
		}
	};
}
