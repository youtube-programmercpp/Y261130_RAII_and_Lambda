#pragma once
#include "System.h"
namespace Error {
	class Crt : public System {
	public:
		Crt
		( const char                * const _Message       
		, int                         const _Errval        
		, const std::source_location&       source_location = std::source_location::current()
		)
			: System
				{ /*const char                * const _Message       */_Message
				, /*int                         const _Errval        */_Errval
				, /*const std::error_category   &     _Errcat        */std::generic_category()
				, /*const std::source_location  &     source_location*/source_location 
				}
		{
		}
	};
}
