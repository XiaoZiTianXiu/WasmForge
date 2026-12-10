// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#define WIN32_LEAN_AND_MEAN
#include <Windows.h>
#include <stdio.h>
#include <string>

namespace
{
	constexpr unsigned DtltoInputSize = 64 * 1024;

	// A mock ThinLTO index: paths are embedded in the input, not passed on the command line.
	// No LLVM installation is needed to exercise the file visibility and transfer contract.
	struct DtltoIndex
	{
		wchar_t module[1024];
		wchar_t import[1024];
	};

	struct Handle
	{
		HANDLE value = INVALID_HANDLE_VALUE;
		~Handle() { if (value != INVALID_HANDLE_VALUE && value) CloseHandle(value); }
	};

	bool Write(const wchar_t* path, const void* data, DWORD size)
	{
		Handle file { CreateFileW(path, GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_ALWAYS, 0, nullptr) };
		DWORD written = 0;
		return file.value != INVALID_HANDLE_VALUE && WriteFile(file.value, data, size, &written, nullptr) && written == size;
	}

	bool Read(const wchar_t* path, void* data, DWORD size)
	{
		Handle file { CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr) };
		DWORD read = 0;
		return file.value != INVALID_HANDLE_VALUE && ReadFile(file.value, data, size, &read, nullptr) && read == size;
	}

	bool Missing(const wchar_t* path)
	{
		if (GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES)
			return false;
		Handle file { CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr) };
		return file.value == INVALID_HANDLE_VALUE && GetLastError() == ERROR_FILE_NOT_FOUND;
	}

	bool CheckInput(const wchar_t* path, unsigned index)
	{
		Handle file { CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr) };
		if (file.value == INVALID_HANDLE_VALUE)
			return false;
		BY_HANDLE_FILE_INFORMATION info;
		if (!GetFileInformationByHandle(file.value, &info) || info.nFileSizeHigh || info.nFileSizeLow != DtltoInputSize)
			return false;
		Handle mapping { CreateFileMappingW(file.value, nullptr, PAGE_READONLY, 0, 0, nullptr) };
		if (!mapping.value)
			return false;
		const auto* data = static_cast<const unsigned char*>(MapViewOfFile(mapping.value, FILE_MAP_READ, 0, 0, DtltoInputSize));
		if (!data)
			return false;
		bool ok = true;
		for (unsigned i = 0; i != DtltoInputSize; ++i)
			ok &= data[i] == static_cast<unsigned char>('A' + index);
		UnmapViewOfFile(data);
		return ok;
	}

	int RunLinker(bool manifest)
	{
		wchar_t temp[1024];
		if (!GetTempPathW(1024, temp))
			return 10;
		Handle heldInputs[3];
		for (unsigned i = 0; i != 3; ++i)
		{
			std::wstring source = std::wstring(temp) + (manifest ? L"dtlto-module" : L"dtlto-source") + std::to_wstring(i) + L".obj";
			unsigned char data[DtltoInputSize];
			memset(data, int('A' + i), sizeof(data));
			// Finish writing but retain the writable handle across backend execution, like the linker.
			heldInputs[i].value = CreateFileW(source.c_str(), GENERIC_READ | GENERIC_WRITE,
				FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, CREATE_ALWAYS, 0, nullptr);
			if (heldInputs[i].value == INVALID_HANDLE_VALUE)
				return 12;
			DWORD written = 0;
			if (!WriteFile(heldInputs[i].value, data, sizeof(data), &written, nullptr) || written != sizeof(data)
				|| !FlushFileBuffers(heldInputs[i].value))
				return 11;
		}
		for (unsigned i = 0; i != 2; ++i)
		{
			DtltoIndex index {};
			swprintf_s(index.module, L"%sdtlto-module%u.obj", temp, i);
			swprintf_s(index.import, L"%sdtlto-module2.obj", temp);
			std::wstring path = std::wstring(temp) + (manifest ? L"dtlto-module" : L"dtlto-source") + std::to_wstring(i) + L".thinlto.bc";
			if (!Write(path.c_str(), &index, sizeof(index)))
				return 13;
		}
		using SendMessage = unsigned(const void*, unsigned, void*, unsigned);
		HMODULE detours = GetModuleHandleW(L"UbaDetours.dll");
		if (!detours)
			return 14;
		auto send = reinterpret_cast<SendMessage*>(GetProcAddress(detours, "UbaSendCustomMessage"));
		if (!send)
			return 14;
		unsigned char response[2] = {};
		if (send(temp, unsigned((wcslen(temp) + 1) * sizeof(wchar_t)), response, sizeof(response)) != 1 || response[0] != 1)
			return 15;
		// Resume the linker only after both backend results are available.
		for (unsigned i = 0; i != 2; ++i)
		{
			std::wstring output = L"dtlto-backend" + std::to_wstring(i) + L".obj";
			char result[2];
			if (!Read(output.c_str(), result, sizeof(result)) || result[0] != char('A' + i) || result[1] != 'C')
				return 16;
		}
		return 0;
	}
}

int RunLlvmDtLtoTest(int argc, wchar_t* argv[])
{
	if (argc == 7 && wcscmp(argv[1], L"-dtltoModuleIdentity") == 0)
	{
		constexpr wchar_t indexFlag[] = L"-fthinlto-index=";
		constexpr size_t indexFlagLength = sizeof(indexFlag) / sizeof(wchar_t) - 1;
		if (wcsncmp(argv[2], indexFlag, indexFlagLength) != 0 || wcscmp(argv[4], L"-o") != 0)
			return 40;
		DtltoIndex index {};
		if (!Read(argv[2] + indexFlagLength, &index, sizeof(index)))
			return 41;
		if (wcscmp(index.module, argv[3]) != 0)
		{
			fwprintf(stderr, L"DTLTO module identity changed: index contains '%ls', backend received '%ls'\n", index.module, argv[3]);
			return 42;
		}
		using RunningRemote = bool();
		HMODULE detours = GetModuleHandleW(L"UbaDetours.dll");
		if (!detours)
			return 43;
		auto remote = reinterpret_cast<RunningRemote*>(GetProcAddress(detours, "UbaRunningRemote"));
		if (!remote || remote() != (wcscmp(argv[6], L"remote") == 0))
			return 43;
		if (!CheckInput(argv[3], 0) || !CheckInput(index.import, 2))
			return 44;
		return Write(argv[5], "AC", 2) ? 0 : 45;
	}
	if (argc == 2 && wcscmp(argv[1], L"-dtltoCancel") == 0)
	{
		fprintf(stderr, "DTLTO cancellation probe error\n");
		fflush(stderr);
		using SendMessage = unsigned(const void*, unsigned, void*, unsigned);
		HMODULE detours = GetModuleHandleW(L"UbaDetours.dll");
		if (!detours)
			return 32;
		auto send = reinterpret_cast<SendMessage*>(GetProcAddress(detours, "UbaSendCustomMessage"));
		if (!send)
			return 32;
		send(nullptr, 0, nullptr, 0);
		return 0;
	}
	if (argc == 3 && wcscmp(argv[1], L"-dtltoBackendResult") == 0)
	{
		int result = _wtoi(argv[2]);
		if (result == 7)
			fprintf(stderr, "DTLTO test backend error\n");
		if (result == 10)
		{
			fprintf(stderr, "DTLTO test backend warning\n");
			return 0; // A diagnostic on a successful backend must be surfaced as a warning without failing the link.
		}
		if (result == 11)
		{
			fprintf(stderr, "DTLTO test backend note\n");
			return 0; // Plain output on a successful backend must be surfaced as a plain line.
		}
		if (result == 12)
		{
			fprintf(stderr, "DTLTO test backend error on success\n");
			return 0; // An error-looking line from a successful backend is a warning, not a failure.
		}
		return result;
	}
	if (argc == 4 && wcscmp(argv[1], L"-dtltoDistributor") == 0)
	{
		std::wstring command = L"\"" + std::wstring(argv[2]) + L"\" \"" + argv[3] + L"\"";
		STARTUPINFOW startup = { sizeof(startup) };
		PROCESS_INFORMATION process = {};
		if (!CreateProcessW(argv[2], command.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &startup, &process))
			return 30;
		Handle thread { process.hThread };
		Handle child { process.hProcess };
		DWORD exitCode;
		if (WaitForSingleObject(child.value, INFINITE) != WAIT_OBJECT_0 || !GetExitCodeProcess(child.value, &exitCode))
			return 31;
		return int(exitCode);
	}
	if (argc == 2 && wcscmp(argv[1], L"-dtltoLinker") == 0)
		return RunLinker(false);
	if (argc == 2 && wcscmp(argv[1], L"-dtltoLinkerJobs") == 0)
		return RunLinker(true);
	if (argc != 5)
		return 20;
	const wchar_t* producerTemp = argv[2];
	unsigned job = unsigned(_wtoi(argv[3]));
	if (job > 1)
		return 21;
	wchar_t temp[1024];
	if (!GetTempPathW(1024, temp) || _wcsicmp(temp, producerTemp) == 0)
		return 22;
	using RunningRemote = bool();
	HMODULE detours = GetModuleHandleW(L"UbaDetours.dll");
	if (!detours)
		return 23;
	auto remote = reinterpret_cast<RunningRemote*>(GetProcAddress(detours, "UbaRunningRemote"));
	if (!remote || remote() != (wcscmp(argv[4], L"remote") == 0))
		return 23;
	std::wstring prefix(producerTemp);
	if (wcscmp(argv[1], L"-dtltoHidden") == 0)
	{
		for (unsigned i = 0; i != 3; ++i)
			if (!Missing((prefix + L"dtlto-module" + std::to_wstring(i) + L".obj").c_str()))
				return 24;
		return 0;
	}
	if (wcscmp(argv[1], L"-dtltoBackend") != 0)
		return 25;
	DtltoIndex index {};
	if (!Read((prefix + L"dtlto-module" + std::to_wstring(job) + L".thinlto.bc").c_str(), &index, sizeof(index)))
		return 26;
	if (!CheckInput(index.module, job) || !CheckInput(index.import, 2))
		return 27;
	if (!Missing((prefix + L"dtlto-module" + std::to_wstring(1 - job) + L".obj").c_str()))
		return 28;
	const char result[] = { char('A' + job), 'C' };
	return Write((L"dtlto-backend" + std::to_wstring(job) + L".obj").c_str(), result, sizeof(result)) ? 0 : 29;
}
