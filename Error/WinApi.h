#pragma once
#include "System.h"
#include <Windows.h>
namespace Error {
	class WinApi : public System {
	public:
		WinApi
		( const char                * const _Message       
		, DWORD                       const _Errval	       
		, const std::source_location&       source_location = std::source_location::current()
		)
			: System
				{ /*const char                * const _Message       */_Message
				, /*int                         const _Errval        */static_cast<int>(_Errval)
				, /*const std::error_category   &     _Errcat        */std::system_category()
				, /*const std::source_location  &     source_location*/source_location 
				}
		{
		}
	};
}
#define	Error_WinApi_PassOrThrow(xpr)  [](auto&& retval)           \
{                                                                  \
    if (retval)                                                    \
        return std::move(retval);                                  \
    else                                                           \
        throw Error::WinApi{#xpr, ::GetLastError()};               \
}(xpr)                                                             
#define	Error_WinApi_ThrowIfFalse(xpr)                             \
    if (!(xpr))                                                    \
        throw Error::WinApi{#xpr, ::GetLastError()}               
#define	Error_WinApi_LogIfFalse(xpr)                               \
    if (!(xpr))                                                    \
        Error::WinApi{#xpr, ::GetLastError()}.log()                
