#pragma once
#include "Common.h"
#include <stdexcept>
#include <sstream>
namespace Error {
	class Assert : public std::runtime_error, public Common {
	public:
		Assert
		( const char                * const _Message
		, const std::source_location&       source_location = std::source_location::current()
		)
			: std::runtime_error{ _Message        }
			, Common            { source_location }
		{
		}
		char const* what() const noexcept override
		{
			try {
				std::ostringstream ostm;
				ostm << std::runtime_error::what() << ": Assertion failed.";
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
#define	Error_Assert_ThrowIfFalse(xpr)                             \
    if (!(xpr))                                                    \
        throw Error::Assert{#xpr}
