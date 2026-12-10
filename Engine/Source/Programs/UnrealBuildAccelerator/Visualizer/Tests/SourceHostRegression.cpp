// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#define wmain FixtureReplayMain
#include "ReplayRegression.cpp"
#undef wmain
#include "Windows/UbaVisualizerHost.h"
#include <oleauto.h>

static HWND acceptHost;
static Vector<HWND> requested;
static SourceLocation received;
static LRESULT CALLBACK HostProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam)
{
	if (message != WM_COPYDATA) return DefWindowProcW(window, message, wparam, lparam);
	auto& data = *reinterpret_cast<COPYDATASTRUCT*>(lparam);
	Check(data.dwData == RegisterWindowMessageW(SourceOpenMessageName), "host uses the registered source message");
	auto& header = *static_cast<SourceOpenRequest*>(data.lpData);
	Check(header.version == 1 && data.cbData == sizeof(header) + header.pathChars * sizeof(wchar_t), "host payload has the exact version and size");
	received.path = reinterpret_cast<const wchar_t*>(&header + 1);
	received.line = header.line; received.column = header.column;
	requested.push_back(window);
	return window == acceptHost ? 1 : 0;
}

struct FakeDte : IDispatch
{
	ULONG references = 1;
	int opens = 0, moves = 0, activates = 0;
	TString path;
	LONG line = 0, column = 0;
	HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** result) override
	{
		*result = nullptr;
		if (iid != IID_IUnknown && iid != IID_IDispatch) return E_NOINTERFACE;
		*result = static_cast<IDispatch*>(this); AddRef(); return S_OK;
	}
	ULONG STDMETHODCALLTYPE AddRef() override { return ++references; }
	ULONG STDMETHODCALLTYPE Release() override { ULONG left = --references; if (!left) delete this; return left; }
	HRESULT STDMETHODCALLTYPE GetTypeInfoCount(UINT* count) override { *count = 0; return S_OK; }
	HRESULT STDMETHODCALLTYPE GetTypeInfo(UINT, LCID, ITypeInfo**) override { return E_NOTIMPL; }
	HRESULT STDMETHODCALLTYPE GetIDsOfNames(REFIID, LPOLESTR* names, UINT count, LCID, DISPID* ids) override
	{
		const wchar_t* members[] = {L"ItemOperations", L"OpenFile", L"Activate", L"Document", L"Selection", L"MoveToLineAndOffset", L"MainWindow"};
		if (count != 1) return E_INVALIDARG;
		for (int i = 0; i < 7; ++i) if (wcscmp(names[0], members[i]) == 0) { *ids = i; return S_OK; }
		return DISP_E_UNKNOWNNAME;
	}
	HRESULT STDMETHODCALLTYPE Invoke(DISPID id, REFIID, LCID, WORD flags, DISPPARAMS* params, VARIANT* result, EXCEPINFO*, UINT*) override
	{
		if (id == 1)
		{
			Check(flags == DISPATCH_METHOD && params->cArgs == 2 && params->rgvarg[0].vt == VT_BSTR && params->rgvarg[1].vt == VT_BSTR, "DTE OpenFile receives typed arguments in COM order");
			++opens; path = params->rgvarg[1].bstrVal;
		}
		else if (id == 5)
		{
			Check(flags == DISPATCH_METHOD && params->cArgs == 3 && params->rgvarg[0].vt == VT_BOOL && !params->rgvarg[0].boolVal && params->rgvarg[1].vt == VT_I4 && params->rgvarg[2].vt == VT_I4, "DTE caret movement uses typed line/column without selection");
			++moves; line = params->rgvarg[2].lVal; column = params->rgvarg[1].lVal;
			return S_OK;
		}
		else if (id == 2) { ++activates; return S_OK; }
		else Check(flags == DISPATCH_PROPERTYGET && !params->cArgs, "DTE navigation reads properties");
		Check(result != nullptr, "DTE object access requests a result");
		VariantInit(result); result->vt = VT_DISPATCH; result->pdispVal = this; AddRef(); return S_OK;
	}
};

int wmain(int argc, wchar_t** argv)
{
	if (argc == 5 && wcscmp(argv[2], L"--host") == 0)
	{
		SourceLocation source; source.path = argv[4]; source.line = 7; source.column = 3;
		HWND host = reinterpret_cast<HWND>(uintptr_t(wcstoull(argv[3], nullptr, 10)));
		Check(IsWindow(host) && OpenSourceInParent(nullptr, host, source), "open test file through the real IDE host");
		puts("PASS: real Visual Studio host accepted the source file");
		return 0;
	}
	WNDCLASSW wc{}; wc.lpfnWndProc = HostProc; wc.hInstance = GetModuleHandleW(nullptr); wc.lpszClassName = L"UbaSourceHostRegression";
	Check(RegisterClassW(&wc) != 0, "register test-only host class");
	HWND root = CreateWindowW(wc.lpszClassName, L"root", WS_POPUP, 0, 0, 100, 100, nullptr, nullptr, wc.hInstance, nullptr);
	HWND middle = CreateWindowW(wc.lpszClassName, L"middle", WS_CHILD, 0, 0, 100, 100, root, nullptr, wc.hInstance, nullptr);
	HWND leaf = CreateWindowW(wc.lpszClassName, L"leaf", WS_CHILD, 0, 0, 100, 100, middle, nullptr, wc.hInstance, nullptr);
	Check(root && middle && leaf, "create hidden nested host windows");
	SourceLocation source; source.path = TC("C:/My Project/Foo.cpp"); source.line = 42; source.column = 7;
	acceptHost = middle;
	Check(OpenSourceInParent(nullptr, leaf, source), "intermediate parent handles the request before the root");
	Check(requested.size() == 2 && requested[0] == leaf && requested[1] == middle && received.path == source.path && received.line == 42 && received.column == 7, "ancestor walk preserves the exact payload");
	HWND owned = CreateWindowW(wc.lpszClassName, L"owned", WS_POPUP, 0, 0, 100, 100, root, nullptr, wc.hInstance, nullptr);
	acceptHost = root; requested.clear();
	Check(OpenSourceInParent(nullptr, owned, source) && requested.size() == 2 && requested[1] == root, "owned top-level tool windows reach their owner");
	acceptHost = nullptr;
	Check(SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)), "initialize test COM apartment");
	IRunningObjectTable* table = nullptr;
	Check(SUCCEEDED(GetRunningObjectTable(0, &table)), "open real running object table");
	auto* dte = new FakeDte(); auto* unrelated = new FakeDte();
	IMoniker *moniker = nullptr, *other = nullptr;
	StringBuffer<128> name; name.Appendf(L"VisualStudio.DTE.18.0:%lu", ::GetCurrentProcessId());
	Check(SUCCEEDED(CreateItemMoniker(L"!", name.data, &moniker)) && SUCCEEDED(CreateItemMoniker(L"!", L"VisualStudio.DTE.18.0:0", &other)), "register version-independent IDE monikers");
	DWORD cookie = 0, otherCookie = 0;
	Check(SUCCEEDED(table->Register(ROTFLAGS_REGISTRATIONKEEPSALIVE, dte, moniker, &cookie)) && SUCCEEDED(table->Register(ROTFLAGS_REGISTRATIONKEEPSALIVE, unrelated, other, &otherCookie)), "publish owned and unrelated fake IDE instances");
	Check(OpenSourceInParent(nullptr, leaf, source), "declined window messages fall through to the owning process's DTE");
	Check(dte->opens == 1 && dte->moves == 1 && dte->activates == 2 && dte->path == source.path && dte->line == 42 && dte->column == 7 && !unrelated->opens, "only the owning IDE opens and activates the requested file at its line and column");
	source.column = 0;
	Check(OpenSourceInParent(nullptr, leaf, source) && dte->column == 1, "unspecified columns navigate to the line start");
	source.path = TC("C:/payload.cmd");
	int opens = dte->opens;
	Check(!OpenSourceInParent(nullptr, leaf, source) && dte->opens == opens, "invalid file targets never reach the host or IDE");
	table->Revoke(cookie); table->Revoke(otherCookie); moniker->Release(); other->Release(); table->Release(); dte->Release(); unrelated->Release(); CoUninitialize();
	DestroyWindow(owned); DestroyWindow(root); UnregisterClassW(wc.lpszClassName, wc.hInstance);
	puts("PASS: intermediate ancestors, owned windows, exact host payload, real ROT selection by PID, typed DTE file/line/column navigation");
	return 0;
}
