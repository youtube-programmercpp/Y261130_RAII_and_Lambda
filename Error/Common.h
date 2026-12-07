#pragma once
#include <source_location>
#include <string>
#include <Windows.h>
namespace Error {
	class Common {
		std::source_location source_location;
		mutable std::string  message_cache  ;
	public:
		Common
		( const std::source_location  &     source_location
		)
			: source_location{ source_location }
			, message_cache   {                 }
		{
		}
	public:
		const char* message(const char* const s) const noexcept
		{
			if (message_cache.empty()) {
				try {
					message_cache = source_location.file_name() + (
						"("   + std::to_string(source_location.line()) +
						','   + std::to_string(source_location.column()) +
						"): " + source_location.function_name() +
						": "  + s
						);
					return message_cache.c_str();
				}
				catch (const std::exception& e) {
					log(e);
					return __FILE__ "(" _CRT_STRINGIZE(__LINE__) "): " "An error occurred while constructing the error message.";
				}
			}
			else
				return message_cache.c_str();
		}
		static void log(const std::exception& e)
		{
			::OutputDebugStringA(e.what());
			::OutputDebugStringA("\n");
		}
	};
}
