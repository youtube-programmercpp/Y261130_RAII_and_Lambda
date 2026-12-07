#pragma once
#include "Common.h"
#include <system_error>
namespace Error {
	class System : public std::system_error, public Common {
	public:
		System
		( const char                * const _Message       
		, int                         const _Errval        
		, const std::error_category   &     _Errcat        
		, const std::source_location  &     source_location
		)
			: std::system_error::system_error
				{ /*int                    _Errval */_Errval
				, /*const error_category & _Errcat */_Errcat
				, /*const char           * _Message*/_Message
				}
			, Common{ source_location }
		{
		}
	public:
		char const* what() const noexcept override
		{
			return message(std::system_error::what());
		}
		void log() const
		{
			Common::log(*this);
		}
	};
}
