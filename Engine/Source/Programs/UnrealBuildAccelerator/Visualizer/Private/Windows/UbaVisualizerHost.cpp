// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UbaVisualizerHost.h"
#include "UbaVisualizerWin.h"
#include <tlhelp32.h>
#include <oleauto.h>
#include <algorithm>

#pragma comment(lib, "Ole32.lib")
#pragma comment(lib, "OleAut32.lib")

namespace uba
{
	struct AutomationValue : VARIANT
	{
		AutomationValue() { VariantInit(this); }
		~AutomationValue() { VariantClear(this); }
		AutomationValue(const AutomationValue&) = delete;
		AutomationValue& operator=(const AutomationValue&) = delete;
	};

	static bool InvokeAutomation(IDispatch* object, const wchar_t* name, WORD flags, VARIANT* args = nullptr, UINT count = 0, VARIANT* result = nullptr)
	{
		if (!object) return false;
		LPOLESTR member = const_cast<LPOLESTR>(name);
		DISPID id;
		if (FAILED(object->GetIDsOfNames(IID_NULL, &member, 1, LOCALE_USER_DEFAULT, &id))) return false;
		DISPPARAMS params{args, nullptr, count, 0};
		EXCEPINFO exception{};
		HRESULT hr = object->Invoke(id, IID_NULL, LOCALE_USER_DEFAULT, flags, &params, result, &exception, nullptr);
		if (exception.pfnDeferredFillIn) exception.pfnDeferredFillIn(&exception);
		SysFreeString(exception.bstrSource); SysFreeString(exception.bstrDescription); SysFreeString(exception.bstrHelpFile);
		return SUCCEEDED(hr);
	}

	static bool OpenVisualStudioFile(IDispatch* dte, const SourceLocation& source)
	{
		if (source.line > INT_MAX || source.column > INT_MAX) return false;
		AutomationValue operations;
		if (!InvokeAutomation(dte, L"ItemOperations", DISPATCH_PROPERTYGET, nullptr, 0, &operations) || operations.vt != VT_DISPATCH) return false;
		// Dispatch arguments are reversed. Pass the filename as data, never an IDE command.
		VARIANT args[2]{};
		args[0].vt = VT_BSTR; args[0].bstrVal = SysAllocString(L"{00000000-0000-0000-0000-000000000000}");
		args[1].vt = VT_BSTR; args[1].bstrVal = SysAllocString(source.path.c_str());
		auto clearArgs = MakeGuard([&]() { VariantClear(&args[0]); VariantClear(&args[1]); });
		if (!args[0].bstrVal || !args[1].bstrVal) return false;
		AutomationValue window;
		if (!InvokeAutomation(operations.pdispVal, L"OpenFile", DISPATCH_METHOD, args, 2, &window)) return false;
		if (window.vt == VT_DISPATCH)
		{
			InvokeAutomation(window.pdispVal, L"Activate", DISPATCH_METHOD);
			AutomationValue document, selection;
			if (source.line && InvokeAutomation(window.pdispVal, L"Document", DISPATCH_PROPERTYGET, nullptr, 0, &document) && document.vt == VT_DISPATCH &&
				InvokeAutomation(document.pdispVal, L"Selection", DISPATCH_PROPERTYGET, nullptr, 0, &selection) && selection.vt == VT_DISPATCH)
			{
				VARIANT position[3]{};
				position[0].vt = VT_BOOL; position[0].boolVal = VARIANT_FALSE;
				position[1].vt = VT_I4; position[1].lVal = LONG(Max(1u, source.column));
				position[2].vt = VT_I4; position[2].lVal = LONG(source.line);
				InvokeAutomation(selection.pdispVal, L"MoveToLineAndOffset", DISPATCH_METHOD, position, 3);
			}
		}
		AutomationValue mainWindow;
		if (InvokeAutomation(dte, L"MainWindow", DISPATCH_PROPERTYGET, nullptr, 0, &mainWindow) && mainWindow.vt == VT_DISPATCH)
			InvokeAutomation(mainWindow.pdispVal, L"Activate", DISPATCH_METHOD);
		return true;
	}

	static bool OpenInVisualStudio(const Vector<DWORD>& processes, const SourceLocation& source)
	{
		HRESULT initialized = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
		if (FAILED(initialized) && initialized != RPC_E_CHANGED_MODE) return false;
		auto uninitialize = MakeGuard([&]() { if (SUCCEEDED(initialized)) CoUninitialize(); });
		IRunningObjectTable* table = nullptr;
		if (FAILED(GetRunningObjectTable(0, &table))) return false;
		auto releaseTable = MakeGuard([&]() { table->Release(); });
		IBindCtx* binding = nullptr;
		if (FAILED(CreateBindCtx(0, &binding))) return false;
		auto releaseBinding = MakeGuard([&]() { binding->Release(); });
		IEnumMoniker* enumerator = nullptr;
		if (FAILED(table->EnumRunning(&enumerator))) return false;
		auto releaseEnumerator = MakeGuard([&]() { enumerator->Release(); });
		// Match by PID, including the version in the registered name only as an opaque
		// suffix. This selects the owning IDE even with several Visual Studios open.
		for (DWORD pid : processes)
		{
			enumerator->Reset();
			IMoniker* moniker = nullptr;
			while (enumerator->Next(1, &moniker, nullptr) == S_OK)
			{
				auto releaseMoniker = MakeGuard([&]() { moniker->Release(); });
				LPOLESTR name = nullptr;
				if (FAILED(moniker->GetDisplayName(binding, nullptr, &name))) continue;
				auto freeName = MakeGuard([&]() { CoTaskMemFree(name); });
				const wchar_t* display = name;
				if (*display == '!') ++display;
				if (wcsncmp(display, L"VisualStudio.DTE.", 17) != 0) continue;
				const wchar_t* colon = wcsrchr(display, ':');
				if (!colon || !colon[1]) continue;
				wchar_t* end = nullptr;
				unsigned long target = wcstoul(colon + 1, &end, 10);
				if (*end || target != pid) continue;
				IUnknown* object = nullptr;
				if (FAILED(table->GetObject(moniker, &object))) continue;
				auto releaseObject = MakeGuard([&]() { object->Release(); });
				IDispatch* dte = nullptr;
				if (FAILED(object->QueryInterface(IID_IDispatch, reinterpret_cast<void**>(&dte)))) continue;
				auto releaseDte = MakeGuard([&]() { dte->Release(); });
				if (OpenVisualStudioFile(dte, source)) return true;
			}
		}
		return false;
	}

	static bool ProcessPredates(DWORD parent, DWORD child)
	{
		auto created = [](DWORD pid, FILETIME& time) {
			HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
			if (!process) return false;
			FILETIME exit, kernel, user;
			bool ok = GetProcessTimes(process, &time, &exit, &kernel, &user) != FALSE;
			::CloseHandle(process);
			return ok;
		};
		FILETIME parentTime, childTime;
		return created(parent, parentTime) && created(child, childTime) && CompareFileTime(&parentTime, &childTime) <= 0;
	}

	bool OpenSourceInParent(HWND child, HWND parent, const SourceLocation& source)
	{
		if (!IsSourceFilePath(source.path)) return false;
		Vector<DWORD> processes;
		auto addProcess = [&](DWORD pid) {
			if (pid && std::find(processes.begin(), processes.end(), pid) == processes.end()) processes.push_back(pid);
		};
		SourceOpenRequest header; header.line = source.line; header.column = source.column;
		header.pathChars = u32(source.path.size() + 1);
		Vector<u8> bytes(sizeof(header) + header.pathChars * sizeof(wchar_t));
		memcpy(bytes.data(), &header, sizeof(header));
		memcpy(bytes.data() + sizeof(header), source.path.c_str(), header.pathChars * sizeof(wchar_t));
		COPYDATASTRUCT data{RegisterWindowMessageW(SourceOpenMessageName), DWORD(bytes.size()), bytes.data()};
		Vector<HWND> visited;
		// GetParent follows child parents and top-level owners, including intermediate
		// panes that implement the host contract even when the IDE's root does not.
		for (HWND host = parent; host && host != GetDesktopWindow() && visited.size() < 64; host = GetParent(host))
		{
			if (!IsWindow(host) || std::find(visited.begin(), visited.end(), host) != visited.end()) break;
			visited.push_back(host);
			DWORD pid = 0; GetWindowThreadProcessId(host, &pid); addProcess(pid);
			DWORD_PTR accepted = 0;
			if (SendMessageTimeoutW(host, WM_COPYDATA, WPARAM(child), LPARAM(&data), SMTO_ABORTIFHUNG | SMTO_BLOCK, 200, &accepted) && accepted == 1) return true;
		}
		// A tool window can live in an intermediate host process. Also follow the
		// visualizer's launch ancestry when there is no embedded parent window.
		HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
		if (snapshot != INVALID_HANDLE_VALUE)
		{
			Map<DWORD, DWORD> parents;
			PROCESSENTRY32W entry{sizeof(entry)};
			if (Process32FirstW(snapshot, &entry))
				do { parents[entry.th32ProcessID] = entry.th32ParentProcessID; } while (Process32NextW(snapshot, &entry));
			::CloseHandle(snapshot);
			Vector<DWORD> roots = processes;
			roots.push_back(::GetCurrentProcessId());
			for (DWORD root : roots)
				for (u32 depth = 0; depth < 64; ++depth)
				{
					auto it = parents.find(root);
					if (it == parents.end() || !it->second || it->second == root || !ProcessPredates(it->second, root)) break;
					root = it->second;
					if (std::find(processes.begin(), processes.end(), root) != processes.end()) break;
					addProcess(root);
				}
		}
		return OpenInVisualStudio(processes, source);
	}
}
