#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <cstdio>
#include <cwchar>
#include <string>
#include <vector>
#include <utility>

namespace {

	// CloseHandle 専用のゼロオーバーヘッド RAII ラッパー
	struct UniqueHandle {
		HANDLE h = nullptr;

		UniqueHandle() noexcept = default;
		explicit UniqueHandle(HANDLE handle) noexcept : h(handle) {}
		~UniqueHandle() noexcept { reset(); }

		UniqueHandle(const UniqueHandle&) = delete;
		UniqueHandle& operator=(const UniqueHandle&) = delete;

		UniqueHandle(UniqueHandle&& other) noexcept
			: h(std::exchange(other.h, nullptr)) {}

		UniqueHandle& operator=(UniqueHandle&& other) noexcept {
			if (this != &other) {
				reset(std::exchange(other.h, nullptr));
			}
			return *this;
		}

		void reset(HANDLE newHandle = nullptr) noexcept {
			if (h != nullptr && h != INVALID_HANDLE_VALUE) {
				::CloseHandle(h);
			}
			h = newHandle;
		}

		[[nodiscard]] HANDLE get() const noexcept { return h; }
		[[nodiscard]] explicit operator bool() const noexcept {
			return h != nullptr && h != INVALID_HANDLE_VALUE;
		}
	};

	void PrintWin32Error(const wchar_t* context, DWORD errorCode) noexcept {
		wchar_t* buffer = nullptr;
		const DWORD length = ::FormatMessageW(
			FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
			nullptr,
			errorCode,
			MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT),
			reinterpret_cast<LPWSTR>(&buffer),
			0,
			nullptr);

		if (length > 0 && buffer != nullptr) {
			std::fwprintf(stderr, L"[Error] %ls (Code %lu): %ls", context, errorCode, buffer);
			::LocalFree(buffer);
		}
		else {
			std::fwprintf(stderr, L"[Error] %ls (Code %lu)\n", context, errorCode);
		}
	}

	// パイプからの読み取り専用ワーカースレッド
	DWORD WINAPI PipeReaderThreadProc(LPVOID param) noexcept {
		const HANDLE hReadPipe = static_cast<HANDLE>(param);
		const HANDLE hStdOut = ::GetStdHandle(STD_OUTPUT_HANDLE);

		char buffer[4096];
		DWORD bytesRead = 0;

		while (::ReadFile(hReadPipe, buffer, sizeof(buffer), &bytesRead, nullptr)) {
			if (bytesRead == 0) {
				break;
			}
			// 子プロセスが出力したバイト列をそのまま親の標準出力へ転送
			if (hStdOut != nullptr && hStdOut != INVALID_HANDLE_VALUE) {
				DWORD bytesWritten = 0;
				::WriteFile(hStdOut, buffer, bytesRead, &bytesWritten, nullptr);
			}
		}
		return 0;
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

} // namespace

int wmain(int argc, wchar_t* argv[]) {
	if (argc < 3) {
		std::fwprintf(stderr, L"Usage: %ls <timeout_ms> <command> [args...]\n", argv[0]);
		return 1;
	}

	wchar_t* endPtr = nullptr;
	const unsigned long parsedTimeout = std::wcstoul(argv[1], &endPtr, 10);
	if (endPtr == argv[1] || *endPtr != L'\0') {
		std::fwprintf(stderr, L"[Error] Invalid timeout value: %ls\n", argv[1]);
		return 1;
	}
	const DWORD timeoutMs = static_cast<DWORD>(parsedTimeout);

	// 1. 継承可能な無名パイプの作成
	SECURITY_ATTRIBUTES sa{};
	sa.nLength = sizeof(sa);
	sa.bInheritHandle = TRUE;
	sa.lpSecurityDescriptor = nullptr;

	HANDLE rawReadPipe = nullptr;
	HANDLE rawWritePipe = nullptr;
	if (!::CreatePipe(&rawReadPipe, &rawWritePipe, &sa, 0)) {
		PrintWin32Error(L"CreatePipe failed", ::GetLastError());
		return 1;
	}
	UniqueHandle hReadPipe(rawReadPipe);
	UniqueHandle hWritePipe(rawWritePipe);

	// 親プロセス側が使う読み取り端は子プロセスへ継承させない
	if (!::SetHandleInformation(hReadPipe.get(), HANDLE_FLAG_INHERIT, 0)) {
		PrintWin32Error(L"SetHandleInformation failed", ::GetLastError());
		return 1;
	}

	// 2. 子プロセス起動設定
	STARTUPINFOW si{};
	si.cb = sizeof(si);
	si.dwFlags = STARTF_USESTDHANDLES;
	si.hStdInput = ::GetStdHandle(STD_INPUT_HANDLE);
	si.hStdOutput = hWritePipe.get();
	si.hStdError = hWritePipe.get();

	std::wstring cmdLine = BuildCommandLine(argc, argv, 2);
	std::vector<wchar_t> mutableCmdLine(cmdLine.begin(), cmdLine.end());
	mutableCmdLine.push_back(L'\0');

	PROCESS_INFORMATION pi{};
	const BOOL created = ::CreateProcessW(
		nullptr,
		mutableCmdLine.data(),
		nullptr,
		nullptr,
		TRUE, // bInheritHandles
		0,
		nullptr,
		nullptr,
		&si,
		&pi);

	if (!created) {
		PrintWin32Error(L"CreateProcessW failed", ::GetLastError());
		return 1;
	}

	UniqueHandle hProcess(pi.hProcess);
	UniqueHandle hThread(pi.hThread);

	// 親プロセス側のパイプ書き込み端を即座に閉じる（EOF検知に必須）
	hWritePipe.reset();

	// 3. パイプ読み取りスレッドの起動
	UniqueHandle hReaderThread(::CreateThread(
		nullptr,
		0,
		&PipeReaderThreadProc,
		hReadPipe.get(),
		0,
		nullptr));

	if (!hReaderThread) {
		PrintWin32Error(L"CreateThread failed", ::GetLastError());
		::TerminateProcess(hProcess.get(), 1);
		::WaitForSingleObject(hProcess.get(), INFINITE);
		return 1;
	}

	// 4. タイムアウト付きプロセス終了待機
	const DWORD waitResult = ::WaitForSingleObject(hProcess.get(), timeoutMs);
	DWORD exitCode = 1;

	if (waitResult == WAIT_OBJECT_0) {
		if (!::GetExitCodeProcess(hProcess.get(), &exitCode)) {
			PrintWin32Error(L"GetExitCodeProcess failed", ::GetLastError());
			exitCode = 1;
		}
	}
	else if (waitResult == WAIT_TIMEOUT) {
		std::fwprintf(stderr, L"\n[Timeout] Process exceeded %lu ms. Terminating...\n", timeoutMs);
		::TerminateProcess(hProcess.get(), STILL_ACTIVE);
		::WaitForSingleObject(hProcess.get(), INFINITE);
		exitCode = 124; // タイムアウト時の慣例的終了コード
	}
	else {
		PrintWin32Error(L"WaitForSingleObject failed", ::GetLastError());
		::TerminateProcess(hProcess.get(), 1);
		::WaitForSingleObject(hProcess.get(), INFINITE);
		exitCode = 1;
	}

	// 子プロセス終了によりパイプの書き込み端がすべて閉じられるため、
	// リーダースレッドは残余データを吐き出して自然に終了する
	::WaitForSingleObject(hReaderThread.get(), INFINITE);

	if (waitResult == WAIT_OBJECT_0) {
		std::fwprintf(stderr, L"\n[Completed] Exit code: %lu\n", exitCode);
	}

	return static_cast<int>(exitCode);
}
