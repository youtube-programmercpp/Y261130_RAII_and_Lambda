#include "../Error/WinApi.h"
#include "../Error/UnexpectedValue.h"
#include <ProgrammerCpp.Windows.Cpp20/RAII.unique_obj.h>
#include <string>
#include <array>
#include <tuple>
#include <functional>
#include <cstdio>
#include <cstdlib>

using namespace ProgrammerCpp;//ソースコードの改変量を抑えるためにこのようにしました。using namespace を推奨しているわけではありません。

namespace {
	// パイプからの読み取り専用ワーカースレッド
	void PipeReaderThreadProc(HANDLE const hReadPipe, const std::function<void(const char* buffer, DWORD bytesRead)>& writer) noexcept
	try {
		for (;;) {
			char buffer[4096];
			DWORD bytesRead;
			if (::ReadFile(hReadPipe, buffer, sizeof buffer, &bytesRead, nullptr)) {
				if (bytesRead) {
					writer(buffer, bytesRead);
					continue;
				}
				else
					return;
			}
			else if (const auto errReadFile = ::GetLastError(); errReadFile == ERROR_BROKEN_PIPE)
				return;
			else
				throw Error::WinApi{ _CRT_STRINGIZE(ReadFile), errReadFile };
		}
	}
	catch (const std::exception& e) {
		Error::Common::log(e);
	}

	// コマンドライン引数を CreateProcessW 用の単一文字列へ結合（簡易クォート処理付き）
	std::wstring BuildCommandLine(int argc, wchar_t* argv[], int startIndex) {
		std::wstring cmdLine;
		for (int i = startIndex; i < argc; ++i) {
			if (i > startIndex) {
				cmdLine += L' ';
			}
			const std::wstring arg = argv[i];
			const bool needsQuotes = arg.empty() || arg.find_first_of(L" \t\"") != std::wstring::npos;
			if (!needsQuotes) {
				cmdLine += arg;
				continue;
			}
			cmdLine += L'"';
			for (size_t j = 0; j < arg.size(); ++j) {
				size_t backslashes = 0;
				while (j < arg.size() && arg[j] == L'\\') {
					++backslashes;
					++j;
				}
				if (j == arg.size()) {
					cmdLine.append(backslashes * 2, L'\\');
					break;
				}
				if (arg[j] == L'"') {
					cmdLine.append(backslashes * 2 + 1, L'\\');
					cmdLine += L'"';
				}
				else {
					cmdLine.append(backslashes, L'\\');
					cmdLine += arg[j];
				}
			}
			cmdLine += L'"';
		}
		return cmdLine;
	}
	std::tuple
		< Windows::RAII::CloseHandle<INVALID_HANDLE_VALUE> //hReadPipe
		, Windows::RAII::CloseHandle<nullptr             > //hProcess 
		, Windows::RAII::CloseHandle<nullptr             > //hThread  
		>
	create_child_process(std::wstring&& mutableCmdLine)
	{
		auto [hReadPipe, hWritePipe] = []()->std::array<Windows::RAII::CloseHandle<INVALID_HANDLE_VALUE>, 2>
			{
				// 1. 継承可能な無名パイプの作成
				SECURITY_ATTRIBUTES sa
				{ /*DWORD  nLength             ;*/sizeof sa
				, /*LPVOID lpSecurityDescriptor;*/nullptr
				, /*BOOL   bInheritHandle      ;*/TRUE
				};
				HANDLE rawReadPipe, rawWritePipe;
				Error_WinApi_ThrowIfFalse(/*BOOL WINAPI*/::CreatePipe
				( /*_Out_    PHANDLE               hReadPipe       */&rawReadPipe 
				, /*_Out_    PHANDLE               hWritePipe      */&rawWritePipe
				, /*_In_opt_ LPSECURITY_ATTRIBUTES lpPipeAttributes*/&sa
				, /*_In_     DWORD                 nSize           */0UL
				));
				return { rawReadPipe, rawWritePipe };
			}();

		// 親プロセス側が使う読み取り端は子プロセスへ継承させない
		Error_WinApi_ThrowIfFalse(::SetHandleInformation
		( /*_In_ HANDLE hObject*/hReadPipe.get()
		, /*_In_ DWORD  dwMask */HANDLE_FLAG_INHERIT
		, /*_In_ DWORD  dwFlags*/0UL
		));

		// 2. 子プロセス起動設定
		STARTUPINFOW si
		{ /*DWORD  cb             ;*/sizeof si
		, /*LPWSTR lpReserved     ;*/nullptr
		, /*LPWSTR lpDesktop      ;*/nullptr
		, /*LPWSTR lpTitle        ;*/nullptr
		, /*DWORD  dwX            ;*/0UL
		, /*DWORD  dwY            ;*/0UL
		, /*DWORD  dwXSize        ;*/0UL
		, /*DWORD  dwYSize        ;*/0UL
		, /*DWORD  dwXCountChars  ;*/0UL
		, /*DWORD  dwYCountChars  ;*/0UL
		, /*DWORD  dwFillAttribute;*/0UL
		, /*DWORD  dwFlags        ;*/STARTF_USESTDHANDLES
		, /*WORD   wShowWindow    ;*/0U
		, /*WORD   cbReserved2    ;*/0U
		, /*LPBYTE lpReserved2    ;*/nullptr
		, /*HANDLE hStdInput      ;*/::GetStdHandle(STD_INPUT_HANDLE)
		, /*HANDLE hStdOutput     ;*/hWritePipe.get()
		, /*HANDLE hStdError      ;*/hWritePipe.get()
		};
		PROCESS_INFORMATION pi;
		Error_WinApi_ThrowIfFalse(/*BOOL WINAPI*/::CreateProcessW
		( /*_In_opt_    LPCWSTR               lpApplicationName   */nullptr
		, /*_Inout_opt_ LPWSTR                lpCommandLine       */mutableCmdLine.data()
		, /*_In_opt_    LPSECURITY_ATTRIBUTES lpProcessAttributes */nullptr
		, /*_In_opt_    LPSECURITY_ATTRIBUTES lpThreadAttributes  */nullptr
		, /*_In_        BOOL                  bInheritHandles     */TRUE // bInheritHandles
		, /*_In_        DWORD                 dwCreationFlags     */0
		, /*_In_opt_    LPVOID                lpEnvironment       */nullptr
		, /*_In_opt_    LPCWSTR               lpCurrentDirectory  */nullptr
		, /*_In_        LPSTARTUPINFOW        lpStartupInfo       */&si
		, /*_Out_       LPPROCESS_INFORMATION lpProcessInformation*/&pi
		));
		// 親プロセス側のパイプ書き込み端を即座に閉じる（EOF検知に必須）
		hWritePipe.reset();
		return { std::move(hReadPipe), pi.hProcess, pi.hThread };
	}
	void wait_for(_In_ HANDLE const hHandle)
	{
		switch (const auto retvalWaitForSingleObject = ::WaitForSingleObject(hHandle, INFINITE)) {
		case WAIT_FAILED:
			Error::WinApi{ _CRT_STRINGIZE(WaitForSingleObject), ::GetLastError() }.log();
			return;
		case WAIT_OBJECT_0:
			return;
		default:
			Error::UnexpectedValue(_CRT_STRINGIZE(WaitForSingleObject), retvalWaitForSingleObject).log();
			return;
		}
	}
	void terminate_and_wait(_In_ HANDLE const hChildProcess, _In_ UINT const uExitCode)
	{
		Error_WinApi_LogIfFalse(/*BOOL WINAPI*/::TerminateProcess
		( /*_In_ HANDLE hProcess */hChildProcess
		, /*_In_ UINT   uExitCode*/uExitCode
		));
		wait_for(hChildProcess);
	}
	DWORD terminate_and_wait_save_last_error(_In_ HANDLE const hChildProcess, _In_ UINT const uExitCode, _In_ DWORD const dwLastError)
	{
		terminate_and_wait(hChildProcess, uExitCode);
		return dwLastError;
	}
} // namespace
int wmain(int argc, wchar_t* argv[])
try {
	if (argc < 3) {
		std::fwprintf(stderr, L"Usage: %ls <timeout_ms> <command> [args...]\n", argv[0]);
		return EXIT_FAILURE;
	}

	wchar_t* endPtr;
	const auto timeoutMs = std::wcstoul(argv[1], &endPtr, 10);
	if (endPtr == argv[1] || *endPtr != L'\0') {
		std::fwprintf(stderr, L"[Error] Invalid timeout value: %ls\n", argv[1]);
		return EXIT_FAILURE;
	}
	const auto [hReadPipe, hChildProcess, _] = create_child_process(BuildCommandLine(argc, argv, 2));
	// 3. パイプ読み取りスレッドの起動
	const Windows::RAII::CloseHandle<nullptr> hReaderThread{ [&hReadPipe, &hChildProcess]()
		{
			if (const auto hReaderThread{/*_Ret_maybenull_ HANDLE WINAPI*/::CreateThread
				( /*_In_opt_                  LPSECURITY_ATTRIBUTES  lpThreadAttributes*/nullptr
				, /*_In_                      SIZE_T                 dwStackSize       */0
				, /*_In_                      LPTHREAD_START_ROUTINE lpStartAddress    */[](LPVOID param)->DWORD
					{
						const HANDLE hStdOut = ::GetStdHandle(STD_OUTPUT_HANDLE);
						if (hStdOut == INVALID_HANDLE_VALUE)
							Error::WinApi{ _CRT_STRINGIZE(GetStdHandle), ::GetLastError() }.log();
						else if (hStdOut == nullptr)
							PipeReaderThreadProc(param, [       ](const char*             , DWORD                ) {});
						else
							PipeReaderThreadProc(param, [hStdOut](const char* const buffer, DWORD const bytesRead)
								{
									// 子プロセスが出力したバイト列をそのまま親の標準出力へ転送
									DWORD bytesWritten;
									Error_WinApi_LogIfFalse(::WriteFile(hStdOut, buffer, bytesRead, &bytesWritten, nullptr));
								});
						return 0UL;
					}
				, /*_In_opt_ __drv_aliasesMem LPVOID                 lpParameter       */hReadPipe.get()
				, /*_In_                      DWORD                  dwCreationFlags   */0
				, /*_Out_opt_                 LPDWORD                lpThreadId        */nullptr
				)})
				return hReaderThread;
			else
				throw Error::WinApi{ _CRT_STRINGIZE(CreateThread), terminate_and_wait_save_last_error(hChildProcess.get(), 1U, ::GetLastError()) };
		}()
	};
	// 4. タイムアウト付きプロセス終了待機
	switch (const auto waitResult = ::WaitForSingleObject(hChildProcess.get(), timeoutMs)) {
	case WAIT_OBJECT_0:
		wait_for(hReaderThread.get());
		if (DWORD exitCode; ::GetExitCodeProcess(hChildProcess.get(), &exitCode)) {
			std::fwprintf(stderr, L"\n[Completed] Exit code: %lu\n", exitCode);
			return static_cast<int>(exitCode);
		}
		else {
			Error::WinApi{ _CRT_STRINGIZE(GetExitCodeProcess), ::GetLastError() }.log();
			return EXIT_FAILURE;
		}
	case WAIT_TIMEOUT:
		std::fwprintf(stderr, L"\n[Timeout] Process exceeded %lu ms. Terminating...\n", timeoutMs);
		terminate_and_wait(hChildProcess.get(), STILL_ACTIVE);
		wait_for(hReaderThread.get());
		return 124; // タイムアウト時の慣例的終了コード
	case WAIT_FAILED:
		Error::WinApi{ _CRT_STRINGIZE(WaitForSingleObject), ::GetLastError() }.log();
		terminate_and_wait(hChildProcess.get(), 1U);
		wait_for(hReaderThread.get());
		return EXIT_FAILURE;
	default:
		Error::UnexpectedValue(_CRT_STRINGIZE(WaitForSingleObject), waitResult).log();
		terminate_and_wait(hChildProcess.get(), 1U);
		wait_for(hReaderThread.get());
		return EXIT_FAILURE;
	}
}
catch (const std::exception& e) {
	Error::Common::log(e);
	return EXIT_FAILURE;
}
