// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#define WINDOWS_LEAN_AND_MEAN
#include <Windows.h>
#include <winternl.h>
#include <shellapi.h>
#include <shobjidl_core.h>
#include <shlobj_core.h>
#include <io.h>
#include <stdio.h>
#include <wchar.h> 
#include <stdarg.h>
#include <time.h>
#include <initializer_list>
#include "../UbaTestAppVisibility.h"

int RunLlvmDtLtoTest(int argc, wchar_t* argv[]);

int LogError(const wchar_t* format, ...)
{
	va_list args;
	va_start(args, format);
	wchar_t buffer[1024];
	_vsnwprintf_s(buffer, 1024, _TRUNCATE, format, args);
	wprintf(L"%s\n", buffer);
	va_end(args);
	return -1;
}

int ReadTestFile(void* outData, int capacity, const wchar_t* fileName)
{
	HANDLE fh = CreateFileW(fileName, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
	if (fh == INVALID_HANDLE_VALUE)
		return LogError(L"Failed to open %s for read", fileName);
	DWORD bytesRead;
	if (!ReadFile(fh, outData, capacity, &bytesRead, NULL))
		return LogError(L"Failed to read from file %s", fileName);
	CloseHandle(fh);
	return bytesRead;
}

int WriteTestFile(const void* data, int size, const wchar_t* fileName)
{
	HANDLE fh = CreateFileW(fileName, GENERIC_WRITE, FILE_SHARE_WRITE, NULL, CREATE_ALWAYS, 0, NULL);
	if (fh == INVALID_HANDLE_VALUE)
		return LogError(L"Failed to open %s for write", fileName);
	DWORD bytesWritten;
	if (!WriteFile(fh, data, size, &bytesWritten, NULL) || size != int(bytesWritten))
		return LogError(L"Failed to write %i bytes to file %s", size, fileName);
	CloseHandle(fh);
	return 0;
}

// Verb dispatcher — see UbaTestSession.cpp / TestVerb* for the testing protocol.
// Each verb is one argv entry "name=arg" or "name=a,b". Verbs self-verify; nonzero exit = fail.
static bool VEq(const wchar_t* a, int n, const wchar_t* w) { int x=(int)wcslen(w); return n==x && wcsncmp(a,w,x)==0; }
static int VErr(const wchar_t* fmt, ...) { va_list a; va_start(a,fmt); wchar_t b[1024]; _vsnwprintf_s(b,1024,_TRUNCATE,fmt,a); va_end(a); wprintf(L"verb fail: %s (gle=%u)\n", b, GetLastError()); return 1; }
static void VSplit(const wchar_t* v, wchar_t* a, size_t aCap, wchar_t* b, size_t bCap, wchar_t sep=L',')
{
	const wchar_t* s = wcschr(v, sep);
	size_t aL = s ? (size_t)(s - v) : wcslen(v);
	if (aL >= aCap) aL = aCap - 1;
	memcpy(a, v, aL*sizeof(wchar_t)); a[aL] = 0;
	if (s) wcsncpy_s(b, bCap, s+1, _TRUNCATE); else b[0] = 0;
}
static bool VAttrOK(DWORD a, DWORD must, DWORD mustnot=0) { return a != INVALID_FILE_ATTRIBUTES && (a & must) == must && (a & mustnot) == 0; }
// Deletes the way llvm::sys::fs::remove_directories does (clang-cl crash cleanup) — through the shell's IFileOperation
static int VShellDelete(const wchar_t* path)
{
	HRESULT hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
	if (FAILED(hr)) return VErr(L"shelldelete CoInitializeEx 0x%08x", hr);
	const wchar_t* step = L"CoCreateInstance";
	IFileOperation* op = NULL;
	hr = CoCreateInstance(__uuidof(FileOperation), NULL, CLSCTX_ALL, IID_PPV_ARGS(&op));
	if (SUCCEEDED(hr)) { step = L"SetOperationFlags"; hr = op->SetOperationFlags(FOF_NO_UI | FOFX_NOCOPYHOOKS); }
	PIDLIST_ABSOLUTE pidl = NULL;
	if (SUCCEEDED(hr)) { step = L"ILCreateFromPathW"; pidl = ILCreateFromPathW(path); }
	// Shell parsing can reject a vfs drive that does not exist on the machine, a simple pidl still produces the same IShellItem path
	if (SUCCEEDED(hr) && !pidl) { wprintf(L"shelldelete: ILCreateFromPathW failed, using SHSimpleIDListFromPath\n"); step = L"SHSimpleIDListFromPath"; pidl = SHSimpleIDListFromPath(path); if (!pidl) hr = E_FAIL; }
	IShellItem* item = NULL;
	if (SUCCEEDED(hr)) { step = L"SHCreateItemFromIDList"; hr = SHCreateItemFromIDList(pidl, IID_PPV_ARGS(&item)); }
	if (SUCCEEDED(hr)) { step = L"DeleteItem"; hr = op->DeleteItem(item, NULL); }
	if (SUCCEEDED(hr)) { step = L"PerformOperations"; hr = op->PerformOperations(); }
	BOOL aborted = FALSE;
	if (SUCCEEDED(hr)) { step = L"GetAnyOperationsAborted"; hr = op->GetAnyOperationsAborted(&aborted); }
	if (item) item->Release();
	if (pidl) ILFree(pidl);
	if (op) op->Release();
	CoUninitialize();
	if (FAILED(hr) || aborted) return VErr(L"shelldelete %s %s hr=0x%08x aborted=%i", path, step, hr, aborted);
	return 0;
}
static int VRunVerb(const wchar_t* arg)
{
	const wchar_t* eq = wcschr(arg, L'='); int nL = eq?(int)(eq-arg):(int)wcslen(arg);
	const wchar_t* v = eq?eq+1:L"";
	if (VEq(arg,nL,L"mkdir"))    return CreateDirectoryW(v, NULL) ? 0 : VErr(L"mkdir %s", v);
	if (VEq(arg,nL,L"rmdir"))    return RemoveDirectoryW(v) ? 0 : VErr(L"rmdir %s", v);
	if (VEq(arg,nL,L"unlink"))   return DeleteFileW(v) ? 0 : VErr(L"unlink %s", v);
	if (VEq(arg,nL,L"shelldelete")) return VShellDelete(v);
	if (VEq(arg,nL,L"touch"))
	{
		HANDLE h = CreateFileW(v, GENERIC_WRITE, FILE_SHARE_READ|FILE_SHARE_WRITE, NULL, CREATE_ALWAYS, 0, NULL);
		if (h == INVALID_HANDLE_VALUE) return VErr(L"touch %s", v);
		CloseHandle(h); return 0;
	}
	if (VEq(arg,nL,L"write") || VEq(arg,nL,L"append"))
	{
		bool app = arg[0]==L'a';
		wchar_t p[512], c[2048]; VSplit(v, p, 512, c, 2048);
		HANDLE h = CreateFileW(p, GENERIC_WRITE, FILE_SHARE_READ|FILE_SHARE_WRITE, NULL, app?OPEN_ALWAYS:CREATE_ALWAYS, 0, NULL);
		if (h == INVALID_HANDLE_VALUE) return VErr(L"write %s", p);
		if (app) SetFilePointer(h, 0, NULL, FILE_END);
		DWORD len = (DWORD)wcslen(c); char buf[2048]; for (DWORD i=0;i<len;++i) buf[i]=(char)c[i];
		DWORD wn=0; BOOL ok = (len==0) || (WriteFile(h, buf, len, &wn, NULL) && wn==len);
		CloseHandle(h); return ok ? 0 : VErr(L"write %s", p);
	}
	if (VEq(arg,nL,L"read"))
	{
		wchar_t p[512], expect[2048]; VSplit(v, p, 512, expect, 2048);
		HANDLE h = CreateFileW(p, GENERIC_READ, FILE_SHARE_READ|FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
		if (h == INVALID_HANDLE_VALUE) return VErr(L"read open %s", p);
		char buf[2048]; DWORD got=0; BOOL ok = ReadFile(h, buf, sizeof(buf), &got, NULL); CloseHandle(h);
		if (!ok) return VErr(L"read %s", p);
		DWORD eL = (DWORD)wcslen(expect);
		if (got != eL) return VErr(L"read %s len=%u want=%u", p, got, eL);
		for (DWORD i=0;i<eL;++i) if (buf[i] != (char)expect[i]) return VErr(L"read %s mismatch@%u", p, i);
		return 0;
	}
	if (VEq(arg,nL,L"size"))
	{
		wchar_t p[512], n[64]; VSplit(v, p, 512, n, 64);
		WIN32_FILE_ATTRIBUTE_DATA d;
		if (!GetFileAttributesExW(p, GetFileExInfoStandard, &d)) return VErr(L"size %s", p);
		LARGE_INTEGER li; li.LowPart = d.nFileSizeLow; li.HighPart = d.nFileSizeHigh;
		long long want = _wtoi64(n);
		return li.QuadPart == want ? 0 : VErr(L"size %s got=%lld want=%lld", p, li.QuadPart, want);
	}
	if (VEq(arg,nL,L"stat"))      return GetFileAttributesW(v) != INVALID_FILE_ATTRIBUTES ? 0 : VErr(L"stat %s", v);
	if (VEq(arg,nL,L"notexists")) return GetFileAttributesW(v) == INVALID_FILE_ATTRIBUTES ? 0 : VErr(L"notexists %s", v);
	if (VEq(arg,nL,L"isdir"))     return VAttrOK(GetFileAttributesW(v), FILE_ATTRIBUTE_DIRECTORY) ? 0 : VErr(L"isdir %s", v);
	if (VEq(arg,nL,L"isfile"))    { DWORD a = GetFileAttributesW(v); return (a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY)) ? 0 : VErr(L"isfile %s", v); }
	if (VEq(arg,nL,L"islink"))    return VAttrOK(GetFileAttributesW(v), FILE_ATTRIBUTE_REPARSE_POINT) ? 0 : VErr(L"islink %s", v);
	if (VEq(arg,nL,L"rename"))    { wchar_t s[512],d[512]; VSplit(v,s,512,d,512); return MoveFileW(s,d) ? 0 : VErr(L"rename %s,%s", s, d); }
	if (VEq(arg,nL,L"copy"))      { wchar_t s[512],d[512]; VSplit(v,s,512,d,512); return CopyFileW(s,d,FALSE) ? 0 : VErr(L"copy %s,%s", s, d); }
	if (VEq(arg,nL,L"chdir"))     return SetCurrentDirectoryW(v) ? 0 : VErr(L"chdir %s", v);
	if (VEq(arg,nL,L"cwd"))
	{
		wchar_t cur[1024]; if (!GetCurrentDirectoryW(1024, cur)) return VErr(L"cwd get");
		return _wcsicmp(cur, v) == 0 ? 0 : VErr(L"cwd got=%s want=%s", cur, v);
	}
	if (VEq(arg,nL,L"listdir"))
	{
		wchar_t p[512], cs[64]; VSplit(v, p, 512, cs, 64);
		int want = _wtoi(cs);
		wchar_t pat[1024]; _snwprintf_s(pat, 1024, _TRUNCATE, L"%s\\*", p);
		WIN32_FIND_DATAW fd; HANDLE h = FindFirstFileW(pat, &fd);
		if (h == INVALID_HANDLE_VALUE) return VErr(L"listdir %s", p);
		int n = 0;
		do { if (wcscmp(fd.cFileName, L".") && wcscmp(fd.cFileName, L"..")) ++n; } while (FindNextFileW(h, &fd));
		FindClose(h);
		return n == want ? 0 : VErr(L"listdir %s got=%d want=%d", p, n, want);
	}
	if (VEq(arg,nL,L"listcontains") || VEq(arg,nL,L"listexcludes"))
	{
		bool wantPresent = arg[4] == L'c';
		wchar_t p[512], name[256]; VSplit(v, p, 512, name, 256);
		wchar_t pat[1024]; _snwprintf_s(pat, 1024, _TRUNCATE, L"%s\\*", p);
		WIN32_FIND_DATAW fd; HANDLE h = FindFirstFileW(pat, &fd);
		if (h == INVALID_HANDLE_VALUE) return VErr(L"list %s", p);
		bool found = false;
		do { if (_wcsicmp(fd.cFileName, name) == 0) { found = true; break; } } while (FindNextFileW(h, &fd));
		FindClose(h);
		return (found == wantPresent) ? 0 : VErr(L"list %s want %s of %s", p, wantPresent?L"contain":L"exclude", name);
	}
	if (VEq(arg,nL,L"sleep")) { Sleep((DWORD)_wtoi(v)); return 0; }
	if (VEq(arg,nL,L"spawn"))
	{
		wchar_t self[1024]; GetModuleFileNameW(NULL, self, 1024);
		wchar_t cmd[2048]; _snwprintf_s(cmd, 2048, _TRUNCATE, L"\"%s\" ", self);
		size_t at = wcslen(cmd); wcscpy_s(cmd+at, 2048-at, v);
		for (wchar_t* p = cmd+at; *p; ++p) if (*p == L';') *p = L' ';
		STARTUPINFOW si{}; si.cb = sizeof(si); PROCESS_INFORMATION pi{};
		if (!CreateProcessW(NULL, cmd, NULL, NULL, TRUE, 0, NULL, NULL, &si, &pi)) return VErr(L"spawn %s", cmd);
		WaitForSingleObject(pi.hProcess, INFINITE);
		DWORD ec = 1; GetExitCodeProcess(pi.hProcess, &ec);
		CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
		return ec == 0 ? 0 : VErr(L"spawn child ec=%u (%s)", ec, v);
	}
	if (VEq(arg,nL,L"symlink"))   { wchar_t t[512],l[512]; VSplit(v,t,512,l,512); return CreateSymbolicLinkW(l,t,0) ? 0 : VErr(L"symlink %s,%s", t, l); }
	if (VEq(arg,nL,L"open"))
	{
		wchar_t p[512], m[16]; VSplit(v, p, 512, m, 16);
		DWORD acc = 0, disp = 0;
		if (m[0] == L'r') { acc = GENERIC_READ;  disp = OPEN_EXISTING; }
		else if (m[0] == L'w') { acc = GENERIC_WRITE; disp = CREATE_ALWAYS; }
		else if (m[0] == L'a') { acc = GENERIC_WRITE; disp = OPEN_ALWAYS; }
		else if (m[0] == L'x') { acc = GENERIC_WRITE; disp = CREATE_NEW; }
		else return VErr(L"open mode '%s'", m);
		HANDLE h = CreateFileW(p, acc, FILE_SHARE_READ|FILE_SHARE_WRITE, NULL, disp, 0, NULL);
		if (h == INVALID_HANDLE_VALUE) return VErr(L"open %s,%s", p, m);
		CloseHandle(h); return 0;
	}
	if (VEq(arg,nL,L"nfiles"))
	{
		wchar_t d[512], pre[64], cs[16]; const wchar_t* c1 = wcschr(v, L','); const wchar_t* c2 = c1 ? wcschr(c1+1, L',') : nullptr;
		if (!c1 || !c2) return VErr(L"nfiles syntax %s", v);
		size_t dL = (size_t)(c1 - v); if (dL >= 512) dL = 511;
		memcpy(d, v, dL*sizeof(wchar_t)); d[dL] = 0;
		size_t pL = (size_t)(c2 - c1 - 1); if (pL >= 64) pL = 63;
		memcpy(pre, c1+1, pL*sizeof(wchar_t)); pre[pL] = 0;
		wcsncpy_s(cs, 16, c2+1, _TRUNCATE);
		int n = _wtoi(cs);
		for (int i = 0; i < n; ++i)
		{
			wchar_t f[768]; _snwprintf_s(f, 768, _TRUNCATE, L"%s\\%s%d", d, pre, i);
			HANDLE h = CreateFileW(f, GENERIC_WRITE, FILE_SHARE_READ|FILE_SHARE_WRITE, NULL, CREATE_ALWAYS, 0, NULL);
			if (h == INVALID_HANDLE_VALUE) return VErr(L"nfiles %s", f);
			CloseHandle(h);
		}
		return 0;
	}
	if (VEq(arg,nL,L"winpaths")) // v is a directory in the current dir containing f.txt. Rooted and drive relative paths, and directory handle names, must match what Windows gives for the current dir
	{
		wchar_t cwd[512]; DWORD cwdLen = GetCurrentDirectoryW(512, cwd);
		if (cwdLen < 4 || cwdLen >= 500 || cwd[1] != L':') return VErr(L"winpaths needs a current dir below a drive root (%s)", cwd);
		wchar_t drive = cwd[0], otherDrive = towupper(drive) == L'Q' ? L'R' : L'Q';
		const wchar_t* cwdName = wcsrchr(cwd, L'\\') + 1;
		wchar_t in[1024], want[1024], sub[1024];
		_snwprintf_s(sub, 1024, _TRUNCATE, L"%s\\%s", cwd, v);
		auto fullPath = [&](const wchar_t* expected, const wchar_t* expectedPart) -> int
		{
			wchar_t out[1024]; wchar_t* part = (wchar_t*)L"(unset)";
			DWORD len = GetFullPathNameW(in, 1024, out, &part);
			if (!len || len >= 1024 || _wcsicmp(out, expected) != 0) return VErr(L"GetFullPathNameW(%s) got=%s want=%s", in, len && len < 1024 ? out : L"", expected);
			if (part && (part < out || part > out + len)) return VErr(L"GetFullPathNameW(%s) file part outside of buffer", in);
			if (expectedPart ? (!part || _wcsicmp(part, expectedPart) != 0) : part != nullptr) return VErr(L"GetFullPathNameW(%s) file part got=%s want=%s", in, part ? part : L"(null)", expectedPart ? expectedPart : L"(null)");
			return 0;
		};
		int res = 0;
		_snwprintf_s(want, 1024, _TRUNCATE, L"%c:\\", drive);
		wcscpy_s(in, L"\\");        res |= fullPath(want, nullptr);
		wcscpy_s(in, L"/");         res |= fullPath(want, nullptr);
		wcscpy_s(in, L"\\..");      res |= fullPath(want, nullptr);
		_snwprintf_s(want, 1024, _TRUNCATE, L"%c:\\%s", drive, v);
		_snwprintf_s(in, 1024, _TRUNCATE, L"\\%s", v); res |= fullPath(want, v);
		_snwprintf_s(in, 1024, _TRUNCATE, L"/%s/../%s", v, v); res |= fullPath(want, v);
		_snwprintf_s(in, 1024, _TRUNCATE, L"%c:", drive); res |= fullPath(cwd, cwdName);
		_snwprintf_s(in, 1024, _TRUNCATE, L"%c:.", drive); res |= fullPath(cwd, cwdName);
		_snwprintf_s(in, 1024, _TRUNCATE, L"%c:%s", drive, v); res |= fullPath(sub, v);
		_snwprintf_s(in, 1024, _TRUNCATE, L"%c:%s\\..\\%s", towlower(drive), v, v); res |= fullPath(sub, v);
		_snwprintf_s(want, 1024, _TRUNCATE, L"%c:\\", otherDrive);
		_snwprintf_s(in, 1024, _TRUNCATE, L"%c:", otherDrive); res |= fullPath(want, nullptr);
		_snwprintf_s(want, 1024, _TRUNCATE, L"%c:\\%s", otherDrive, v);
		_snwprintf_s(in, 1024, _TRUNCATE, L"%c:%s", otherDrive, v); res |= fullPath(want, v);
		if (res)
			return res;

		_snwprintf_s(in, 1024, _TRUNCATE, L"%c:%s", drive, v);
		if (!VAttrOK(GetFileAttributesW(in), FILE_ATTRIBUTE_DIRECTORY)) return VErr(L"isdir %s", in);

		auto finalPath = [&](const wchar_t* path, const wchar_t* expected) -> int
		{
			for (DWORD access : { DWORD(GENERIC_READ), DWORD(FILE_READ_ATTRIBUTES) })
			{
				HANDLE h = CreateFileW(path, access, FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE, NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
				if (h == INVALID_HANDLE_VALUE) return VErr(L"open dir %s access 0x%x", path, access);
				int err = 0;
				for (DWORD flags : { DWORD(FILE_NAME_NORMALIZED|VOLUME_NAME_DOS), DWORD(FILE_NAME_OPENED|VOLUME_NAME_DOS), DWORD(FILE_NAME_NORMALIZED|VOLUME_NAME_NT), DWORD(FILE_NAME_OPENED|VOLUME_NAME_NT), DWORD(FILE_NAME_NORMALIZED|VOLUME_NAME_NONE), DWORD(FILE_NAME_OPENED|VOLUME_NAME_NONE) })
				{
					wchar_t out[1024];
					DWORD len = GetFinalPathNameByHandleW(h, out, 1024, flags);
					if (!len || len >= 1024) { err = VErr(L"GetFinalPathNameByHandleW(%s, access 0x%x, flags %u) failed", path, access, flags); break; }
					const wchar_t* got = out;
					const wchar_t* cmp = expected;
					if (flags & VOLUME_NAME_NONE) // Path without the volume, X:\foo is \foo
						cmp = expected + 2;
					else if (flags & VOLUME_NAME_NT) // Native returns \Device\HarddiskVolumeN\..., compare what follows the volume
					{
						got = out + len - wcslen(expected + 2);
						cmp = expected + 2;
						if (got < out) got = out;
					}
					else if (wcsncmp(got, L"\\\\?\\", 4) == 0)
						got += 4;
					if (_wcsicmp(got, cmp) != 0) { err = VErr(L"GetFinalPathNameByHandleW(%s, access 0x%x, flags %u) got=%s want=%s", path, access, flags, out, expected); break; }
				}
				CloseHandle(h);
				if (err)
					return err;
			}
			return 0;
		};
		res |= finalPath(L".", cwd);
		res |= finalPath(cwd, cwd);
		_snwprintf_s(in, 1024, _TRUNCATE, L"%c:", drive); res |= finalPath(in, cwd);
		res |= finalPath(v, sub);
		_snwprintf_s(in, 1024, _TRUNCATE, L"%c:%s", drive, v); res |= finalPath(in, sub);
		_snwprintf_s(in, 1024, _TRUNCATE, L"\\%s", sub + 3); res |= finalPath(in, sub);
		_snwprintf_s(in, 1024, _TRUNCATE, L"%s\\f.txt", v); _snwprintf_s(want, 1024, _TRUNCATE, L"%s\\f.txt", sub); res |= finalPath(in, want);
		return res;
	}
	if (VEq(arg,nL,L"longnames"))
	{
		int len = _wtoi(v);
		wchar_t name[2048], ntName[2048], before[1024], after[1024];
		if (len < 2 || len > 2000 || !GetCurrentDirectoryW(1024, before)) return VErr(L"longnames %s", v);
		wmemset(name, L'x', len); name[len] = 0;
		name[len - 1] = L'*';
		WIN32_FIND_DATAW fd; HANDLE fh = FindFirstFileW(name, &fd);
		if (fh != INVALID_HANDLE_VALUE) { FindClose(fh); return VErr(L"longnames FindFirstFileW succeeded"); }
		name[len - 1] = L'x';
		WIN32_FILE_ATTRIBUTE_DATA ad;
		if (GetFileAttributesExW(name, GetFileExInfoStandard, &ad)) return VErr(L"longnames GetFileAttributesExW succeeded");
		_snwprintf_s(ntName, 2048, _TRUNCATE, L"\\??\\%c:\\%s", before[0], name);
		UNICODE_STRING us = { USHORT(wcslen(ntName)*sizeof(wchar_t)), USHORT(sizeof(ntName)), ntName };
		OBJECT_ATTRIBUTES oa = { sizeof(oa), NULL, &us, OBJ_CASE_INSENSITIVE, NULL, NULL };
		using NtQueryFullAttributesFileFunc = LONG NTAPI(POBJECT_ATTRIBUTES, void*);
		auto ntQueryFullAttributesFile = (NtQueryFullAttributesFileFunc*)(void*)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtQueryFullAttributesFile");
		LARGE_INTEGER info[8];
		if (!ntQueryFullAttributesFile || ntQueryFullAttributesFile(&oa, info) >= 0) return VErr(L"longnames NtQueryFullAttributesFile succeeded");
		if (SetCurrentDirectoryW(name)) return VErr(L"longnames SetCurrentDirectoryW succeeded");
		if (!GetCurrentDirectoryW(1024, after) || _wcsicmp(before, after) != 0) return VErr(L"longnames cwd changed to %s", after);
		return 0;
	}
	if (VEq(arg,nL,L"mustfail")) return VRunVerb(v) != 0 ? 0 : VErr(L"mustfail succeeded: %s", v); // Inverts inner result; inner's failure print is expected.
	return VErr(L"unknown verb %s", arg);
}

int wmain(int argc, wchar_t* argv[])
{
	if (argc == 2 && wcscmp(argv[1], L"-vfsPathNames") == 0)
	{
		// DTLTO expands input paths using GetLongPathNameW, which uses FindFirstFileW
		// to recover component names. Neither virtual parents nor renamed roots may
		// expose the basename of their backing directory.
		for (const wchar_t* path : {L"Z:\\UEVFS", L"Z:\\UEVFS\\Lyra", L"Z:\\UEVFS\\Clang"})
		{
			WIN32_FIND_DATAW data{};
			HANDLE find = FindFirstFileW(path, &data);
			if (find == INVALID_HANDLE_VALUE)
				return LogError(L"FindFirstFileW failed for %s", path);
			const wchar_t* expected = wcsrchr(path, L'\\') + 1;
			bool correct = wcscmp(data.cFileName, expected) == 0 && (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY);
			bool exhausted = !FindNextFileW(find, &data) && GetLastError() == ERROR_NO_MORE_FILES;
			FindClose(find);
			if (!correct || !exhausted)
				return LogError(L"FindFirstFileW returned the wrong virtual directory name for %s", path);
		}
		for (const wchar_t* path : {L"Z:/UEVFS/Lyra/module.obj", L"Z:/UEVFS/Clang/module.obj"})
		{
			wchar_t expanded[1024];
			DWORD length = GetLongPathNameW(path, expanded, 1024);
			if (!length || length >= 1024)
				return LogError(L"GetLongPathNameW failed for %s", path);
			for (wchar_t* p = expanded; *p; ++p)
				if (*p == L'\\') *p = L'/';
			if (wcscmp(path, expanded) != 0)
				return LogError(L"GetLongPathNameW changed %s to %s", path, expanded);
			if (GetLongPathNameW(path, nullptr, 0) != length + 1)
				return LogError(L"GetLongPathNameW returned an incorrect buffer size for %s", path);
		}
		return VRunVerb(L"listcontains=Z:\\UEVFS\\Clang,module.obj");
	}
	if (argc > 1 && wcsncmp(argv[1], L"-dtlto", 6) == 0)
		return RunLlvmDtLtoTest(argc, argv);

	HMODULE detoursHandle = GetModuleHandleW(L"UbaDetours.dll");

	using UbaRequestNextProcessFunc = bool(unsigned int prevExitCode, wchar_t* outArguments, unsigned int outArgumentsCapacity);
	static UbaRequestNextProcessFunc* requestNextProcess = (UbaRequestNextProcessFunc*)(void*)GetProcAddress(detoursHandle, "UbaRequestNextProcess");
	using UbaRequestNextProcess2Func = bool(unsigned int prevExitCode, wchar_t* outArguments, unsigned int outArgumentsCapacity, unsigned int timeOutMs, bool* outShouldExit);
	static UbaRequestNextProcess2Func* requestNextProcess2 = (UbaRequestNextProcess2Func*)(void*)GetProcAddress(detoursHandle, "UbaRequestNextProcess2");

	if (argc == 1)
	{
		bool runningRemote = false;

		if (detoursHandle)
		{
			using UbaRunningRemoteFunc = bool();
			UbaRunningRemoteFunc* runningRemoteFunc = (UbaRunningRemoteFunc*)GetProcAddress(detoursHandle, "UbaRunningRemote");
			if (!runningRemoteFunc)
				return LogError(L"Couldn't find UbaRunningRemote function in UbaDetours.dll");
			runningRemote = (*runningRemoteFunc)();
		}

		HMODULE modules[] = { 0, detoursHandle, GetModuleHandleW(L"UbaTestApp.exe") };
		for (HMODULE module : modules)
		{
			DWORD res1 = GetModuleFileNameW(module, NULL, 0);
			if (GetLastError() != ERROR_INSUFFICIENT_BUFFER)
				return LogError(L"Expected insufficient buffer");
			if (res1 != 0)
				return LogError(L"Expected zero");
			wchar_t name[512];
			memset(name, 123, sizeof(name));
			DWORD realLen = GetModuleFileNameW(module, name, 512);
			if (realLen == 0)
				return LogError(L"Did not expect this function to fail");
			if (GetLastError() == ERROR_INSUFFICIENT_BUFFER)
				return LogError(L"Expected sufficient buffer");
			memset(name, 123, sizeof(name));
			name[realLen] = 254;
			name[realLen+1] = 254;
			DWORD res2 = GetModuleFileNameW(module, name, realLen);
			if (GetLastError() != ERROR_INSUFFICIENT_BUFFER)
				return LogError(L"Expected insufficient buffer");
			if (res2 != realLen)
				return LogError(L"Expected to return same as sent in");
			if (name[realLen] != 254)
				return LogError(L"Overwrite");
			if (name[realLen-1] != 0)
				return LogError(L"Insufficient buffer not terminated: %s", name);
			memset(name, 123, sizeof(name));
			name[realLen] = 254;
			name[realLen + 1] = 254;
			DWORD res3 = GetModuleFileNameW(module, name, realLen+1);
			if (GetLastError() == ERROR_INSUFFICIENT_BUFFER)
				return LogError(L"Expected sufficient buffer");
			if (res3 != realLen)
				return LogError(L"Expected to return same as sent in");
			if (name[realLen+1] != 254)
				return LogError(L"Overwrite");
			if (name[realLen] != 0)
				return LogError(L"Not terminated: %s", name);
		}

		wchar_t currentDir[MAX_PATH];
		DWORD currentDirLen = GetCurrentDirectoryW(MAX_PATH, currentDir);
		if (!currentDirLen)
			return LogError(L"GetCurrentDirectoryW failed");
		currentDir[currentDirLen] = '\\';
		currentDir[currentDirLen + 1] = 0;

		wchar_t notepad[] = L"c:\\windows\\system32\\notepad.exe";
		wchar_t localNotepad[MAX_PATH];
		wcscpy_s(localNotepad, MAX_PATH, currentDir);
		wcscat_s(localNotepad, MAX_PATH, L"notepad.exe");

		if (!CopyFileW(notepad, localNotepad, false))
			return LogError(L"CopyFileW failed");

		{
			HANDLE fh = CreateFileW(localNotepad, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
			if (fh == INVALID_HANDLE_VALUE)
				return LogError(L"Failed to open %s for read", localNotepad);
			wchar_t path[MAX_PATH];
			DWORD res = GetFinalPathNameByHandleW(fh, path, MAX_PATH, 0);
			if (!res)
				return LogError(L"GetFinalPathNameByHandleW failed");
			if (res != wcslen(path))
				return LogError(L"GetFinalPathNameByHandleW did not return length of string");
			DWORD res2 = GetFinalPathNameByHandleW(fh, path, res, 0);
			if (res2 != res + 1)
				return LogError(L"GetFinalPathNameByHandleW should return full length plus terminating character");
			DWORD res3 = GetFinalPathNameByHandleW(fh, path, res+1, 0);
			if (res3 != res)
				return LogError(L"GetFinalPathNameByHandleW should return full length plus terminating character");
			// TODO: Test character after terminator char

			if (!runningRemote)
				GetFinalPathNameByHandleW(fh, path, MAX_PATH, VOLUME_NAME_NT); // Testing so it doesn't assert

			CloseHandle(fh);
		}

		{
			wchar_t testPath[] = L"R:.";
			wchar_t fullPathName[MAX_PATH];
			DWORD len = GetFullPathNameW(testPath, MAX_PATH, fullPathName, NULL);
			if (len != 3)
				return LogError(L"GetFullPathNameW failed");
			testPath[0] = currentDir[0];
			DWORD len2 = GetFullPathNameW(testPath, MAX_PATH, fullPathName, NULL);
			if (len2 != currentDirLen)
				return LogError(L"GetFullPathNameW returns length that does not match current dir");
			if (memcmp(fullPathName, currentDir, len*sizeof(wchar_t)) != 0)
				return LogError(L"GetFullPathNameW returned wrong path");
			// TODO: Test character after terminator char
		}

		{
			HANDLE fh = CreateFileW(L"FileW", GENERIC_WRITE, FILE_SHARE_WRITE, NULL, CREATE_ALWAYS, 0, NULL);
			if (fh == INVALID_HANDLE_VALUE)
				return LogError(L"Failed to create file File");
			CloseHandle(fh);
			if (!MoveFile(L"FileW", L"FileW2"))
				return LogError(L"Failed to move file from FileW to FileW2");

			if (!CopyFile(L"FileW2", L"FileWF", false))
				return LogError(L"Failed to copy file from FileW2 to FileWF");
			if (DeleteFile(L"FileW"))
				return LogError(L"Should fail to delete FileW");
		}

		{
			wchar_t fileW[512];
			GetTempPath(512, fileW);
			wcscat_s(fileW, 1024, L"FileW");

			if (GetFileAttributesW(L"fileW") != INVALID_FILE_ATTRIBUTES)
				return LogError(L"FileW Should not exist in temp yet");

			wchar_t tempPath[512];
			GetTempPath(512, tempPath);
			if (CreateDirectory(tempPath, NULL))
				return LogError(L"Should not be able to create temp path");
			if (GetLastError() != ERROR_ALREADY_EXISTS)
				return LogError(L"Temp path should already exist");



			wchar_t fileW2[512];
			GetTempPath(512, fileW2);
			wcscat_s(fileW2, 1024, L"FileW2");

			wchar_t fileWF[512];
			GetTempPath(512, fileWF);
			wcscat_s(fileWF, 1024, L"FileWF");

			HANDLE fh = CreateFileW(fileW, GENERIC_WRITE, FILE_SHARE_WRITE, NULL, CREATE_ALWAYS, 0, NULL);
			if (fh == INVALID_HANDLE_VALUE)
				return LogError(L"Failed to create file File");
			CloseHandle(fh);
			if (!MoveFile(fileW, fileW2))
				return LogError(L"Failed to move file from FileW to FileW2");

			if (!CopyFile(fileW2, fileWF, false))
				return LogError(L"Failed to copy file from FileW2 to FileWF");
			if (!DeleteFile(fileW2))
				return LogError(L"Failed to delete FileW2");
			if (!DeleteFile(fileWF))
				return LogError(L"Failed to delete FileWF");
			if (DeleteFile(fileW))
				return LogError(L"Should fail to delete FileW");
		}

		{
#ifdef _DEBUG
			if (CreateDirectoryW(L"c:\\", NULL))
				return LogError(L"Should fail to create root dir");
			if (GetLastError() != ERROR_ALREADY_EXISTS)
				return LogError(L"Expected ERROR_ALREADY_EXISTS for root dir");
			if (CreateDirectoryW(L"a:\\", NULL))
				return LogError(L"Should fail to create root dir");
#endif

			if (!CreateDirectoryW(L"DirA", NULL))
				return LogError(L"Failed to create directory");
			if (CreateDirectoryW(L"DirA", NULL))
				return LogError(L"Should not succeed creating directory that exists");

			if (GetFileAttributesW(L"DirA") == 0)
				return LogError(L"Failed to get attributes of directory DirA");

			if (WriteTestFile("", 0, L"DirA\\File"))
				return -1;

			if (RemoveDirectoryW(L"DirA"))
				return LogError(L"Should not succeed in removing directory with files in it");
			if (GetLastError() != ERROR_DIR_NOT_EMPTY)
				return LogError(L"Wrong last error code");
			if (!DeleteFileW(L"DirA\\File"))
				return LogError(L"Failed to delete file");

			if (!RemoveDirectoryW(L"DirA"))
				return LogError(L"Failed to remove directory");

			if (GetFileAttributesW(L"DirA") != INVALID_FILE_ATTRIBUTES)
				return LogError(L"Found attributes of deleted directory");

			if (CreateDirectoryW(L"Dir2\\Dir3", NULL))
				return LogError(L"Should not succeed creating directory inside directory that does not exist");
			if (detoursHandle)
			{
				if (GetLastError() != ERROR_ALREADY_EXISTS)
					return LogError(L"Did not get correct error when failing to create existing directory: %u", GetLastError());
				if (GetFileAttributesW(L"Dir2\\Dir3\\Dir4\\Dir5") == INVALID_FILE_ATTRIBUTES)
					return LogError(L"Failed to get attributes of directory Dir2\\Dir3\\Dir4\\Dir5");
			}
		}


		if (detoursHandle)
		{
			{
				HANDLE fh = CreateFileW(L"File4.out", GENERIC_WRITE, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
				if (fh == INVALID_HANDLE_VALUE)
					return LogError(L"Failed to open File4.out for read with write permissions");
				DWORD bytesRead;
				wchar_t data[1];
				if (!ReadFile(fh, data, sizeof(data), &bytesRead, NULL) || bytesRead != sizeof(data) || data[0] != '0')
					return LogError(L"Failed to read one byte from File4.out");
				CloseHandle(fh);
			}

			auto createForRead = [](const wchar_t* fileName, wchar_t expectedData)
				{
					HANDLE fh = CreateFileW(fileName, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
					if (fh == INVALID_HANDLE_VALUE)
						return LogError(L"Failed to open %s for read with write permissions", fileName);
					DWORD bytesRead;
					wchar_t data[1];
					if (!ReadFile(fh, data, sizeof(data), &bytesRead, NULL) || bytesRead != sizeof(data) || data[0] != expectedData)
						return LogError(L"Failed to read one byte from %s", fileName);
					CloseHandle(fh);
					return 0;
				};

			if (createForRead(L"File4.obj", '9'))
				return -1;
			if (createForRead(L"File4.obj", '9'))
				return -1;
			if (createForRead(L"File4.lib", '9'))
				return -1;
		}
		
		if (WriteTestFile(L"Foo", 8, L"MemoryFile.out"))
			return -1;

		{
			STARTUPINFOW si;
			memset(&si, 0, sizeof(si));
			PROCESS_INFORMATION pi;
			memset(&pi, 0, sizeof(pi));
			wchar_t arg[1024];
			wcscpy_s(arg, 1024, argv[0]);
			wcscat_s(arg, 1024, L" -child");
			if (!CreateProcessW(nullptr, arg, nullptr, nullptr, TRUE, 0, nullptr, nullptr, &si, &pi))
				return LogError(L"Failed to create child process");
			CloseHandle(pi.hThread);
			
			if (WaitForSingleObject(pi.hProcess, 10000) != WAIT_OBJECT_0)
				return LogError(L"Failed waiting for child process");

			DWORD exitCode;
			if (!GetExitCodeProcess(pi.hProcess, &exitCode) || exitCode)
				return LogError(L"Child process failed");
			CloseHandle(pi.hProcess);
		}
		return 0;
	}

	for (int i = 1; i != argc; ++i)
	{
		wchar_t* arg = argv[i];

		if (arg[0] != L'-' && wcschr(arg, L'='))
		{
			int r = VRunVerb(arg);
			if (r) return r;
			continue;
		}

		if (wcscmp(arg, L"-child") == 0)
		{
			if (GetFileAttributes(L"FileW2") == INVALID_FILE_ATTRIBUTES)
				return LogError(L"Child process could not get attributes of FileW2");
			if (GetFileAttributes(L"FileWF") == INVALID_FILE_ATTRIBUTES)
				return LogError(L"Child process could not get attributes of FileWF");
			if (GetFileAttributes(L"FileW") != INVALID_FILE_ATTRIBUTES)
				return LogError(L"Child process found FileW which should not exist anymore");
		}
		else if (wcsncmp(arg, L"-visibilityReuse=", 17) == 0)
		{
			return RunVisibilityReuse(arg, requestNextProcess, VRunVerb);
		}
		else if (wcsncmp(arg, L"-requestNextOnce=", 17) == 0)
		{
			return RunRequestNextOnce(arg, requestNextProcess, VRunVerb);
		}
		else if (wcsncmp(arg, L"-reuseAny=", 10) == 0)
		{
			return RunReuseAny(arg, requestNextProcess, VRunVerb);
		}
		else if (wcscmp(arg, L"-reuse") == 0)
		{
			if (!detoursHandle)
				return LogError(L"Did not find UbaDetours.dll in process!!!\n");

			wchar_t arguments[1024];
			if (requestNextProcess(0, arguments, sizeof(arguments)))
				return LogError(L"Didn't expect another process");
			wchar_t temp[512];
			GetTempPath(512, temp);
			if (GetFileAttributesW(temp) == INVALID_FILE_ATTRIBUTES)
				return LogError(L"Temp should exist");
			// Wait for the next action like a real worker; work is only offered to a process while its request is open
			bool shouldExit = false;
			if (!requestNextProcess2 || !requestNextProcess2(0, arguments, 1024, 30'000, &shouldExit))
				return LogError(L"Expected another process");
		}
		else if (wcsncmp(arg, L"-file=", 6) == 0)
		{
			wchar_t arguments[1024];
			const wchar_t* file = arg + 6;
			while (true)
			{
				HANDLE rh = CreateFileW(file, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
				if (rh == INVALID_HANDLE_VALUE)
					return LogError(L"Failed to open file %s", file);
				char data[17] = {};
				DWORD bytesRead;
				if (!ReadFile(rh, data, 16, &bytesRead, NULL) || bytesRead != 16)
					return LogError(L"Failed to read 16 bytes from file %s", file);
				CloseHandle(rh);

				srand(GetProcessId(GetCurrentProcess()));
				Sleep(rand() % 2000);
				wchar_t outFile[1024];
				wcscpy_s(outFile, 1024, file);
				outFile[wcslen(file)-3] = 0;
				wcscat_s(outFile, 1024, L".out");

				HANDLE wh = CreateFileW(outFile, GENERIC_WRITE, FILE_SHARE_WRITE, NULL, CREATE_ALWAYS, 0, NULL);
				if (wh == INVALID_HANDLE_VALUE)
					return LogError(L"Failed to create file File");
				data[16] = 1;
				DWORD bytesWritten;
				if (!WriteFile(wh, data, 17, &bytesWritten, NULL) || bytesWritten != 17)
					return LogError(L"Failed to read 16 bytes from file %s", file);

				CloseHandle(wh);

				// Request new process
				if (!requestNextProcess(0, arguments, 1024))
					break; // No process available, exit loop
				file = arguments + 6;
			}

			return 0;
		}
		else if (wcsncmp(arg, L"-getFileAttributes=", 6) == 0)
		{
			const wchar_t* str = arg + 19;
			DWORD attr = GetFileAttributesW(str);
			return attr == INVALID_FILE_ATTRIBUTES ? 255 : attr;
		}
		else if (wcscmp(arg, L"-createTempPath") == 0)
		{
			wchar_t tempPath[512];
			GetTempPath(512, tempPath);
			if (CreateDirectory(tempPath, NULL))
				return 0;
			return GetLastError();
		}
		else if (wcsncmp(arg, L"-stdout=", 8) == 0)
		{
			const wchar_t* str = arg + 8;
			if (wcsncmp(str, L"stdhandle-race", 14) == 0)
			{
				struct State { HANDLE output; volatile LONG done; } state = { GetStdHandle(STD_OUTPUT_HANDLE), 0 };
				HANDLE threads[2] = {};
				DWORD error = 0;
				for (HANDLE& thread : threads)
				{
					thread = CreateThread(nullptr, 0, [](void* data) -> DWORD
						{
							auto& context = *(State*)data;
							while (!InterlockedCompareExchange(&context.done, 0, 0))
								SetStdHandle(STD_OUTPUT_HANDLE, context.output);
							return 0;
						}, &state, 0, nullptr);
					if (!thread) { error = GetLastError(); break; }
				}
				bool console = wcscmp(str, L"stdhandle-race-console") == 0;
				for (unsigned lineIndex = 0; !error && lineIndex != 4096; ++lineIndex)
				{
					DWORD written = 0;
					BOOL success = console ? WriteConsoleA(state.output, "probe\n", 6, &written, nullptr)
						: WriteFile(state.output, "probe\n", 6, &written, nullptr);
					if (!success || written != 6)
						error = success ? ERROR_WRITE_FAULT : GetLastError();
				}
				InterlockedExchange(&state.done, 1);
				for (HANDLE thread : threads)
					if (thread) { WaitForSingleObject(thread, INFINITE); CloseHandle(thread); }
				return error;
			}
			if (wcscmp(str, L"no-console") == 0)
			{
				DWORD consoleProcess;
				return GetConsoleWindow() || GetConsoleProcessList(&consoleProcess, 1) ? 90 : 0;
			}
			if (wcscmp(str, L"no-visible-console") == 0)
			{
				HWND console = GetConsoleWindow();
				return console && IsWindowVisible(console) ? 92 : 0;
			}
			if (wcsncmp(str, L"wait-", 5) == 0)
			{
				HANDLE ready = OpenEventW(EVENT_MODIFY_STATE, FALSE, str + 5);
				if (!ready)
					return GetLastError();
				wchar_t gateName[256];
				swprintf_s(gateName, L"%s-gate", str + 5);
				HANDLE gate = OpenEventW(SYNCHRONIZE, FALSE, gateName);
				if (!gate)
					return GetLastError();
				SetEvent(ready);
				CloseHandle(ready);
				// Deliberately idle; cancellation must wake the host without pipe output.
				WaitForSingleObject(gate, INFINITE);
				CloseHandle(gate);
				return 0;
			}
			if (wcsncmp(str, L"leave-writer-", 13) == 0)
			{
				HANDLE ready = OpenEventW(SYNCHRONIZE, FALSE, str + 13);
				if (!ready)
					return GetLastError();
				STARTUPINFOW si = { sizeof(si) };
				si.dwFlags = STARTF_USESTDHANDLES;
				si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
				si.hStdOutput = GetStdHandle(STD_OUTPUT_HANDLE);
				si.hStdError = GetStdHandle(STD_ERROR_HANDLE);
				wchar_t childArg[2048];
				swprintf_s(childArg, L"\"%s\" -stdout=wait-%s", argv[0], str + 13);
				PROCESS_INFORMATION pi;
				if (!CreateProcessW(nullptr, childArg, nullptr, nullptr, TRUE, DETACHED_PROCESS, nullptr, nullptr, &si, &pi))
					return GetLastError();
				CloseHandle(pi.hThread);
				HANDLE events[] = { ready, pi.hProcess };
				DWORD res = WaitForMultipleObjects(2, events, FALSE, INFINITE);
				CloseHandle(ready);
				CloseHandle(pi.hProcess);
				if (res != WAIT_OBJECT_0)
					return 91;
				DWORD written;
				return WriteFile(si.hStdOutput, "out-tail", 8, &written, nullptr) ? 0 : GetLastError();
			}
			if (wcscmp(str, L"stdin-eof") == 0)
			{
				char value;
				return _read(0, &value, 1) == 0 ? 0 : 93;
			}
			if (wcscmp(str, L"stdin-byte") == 0)
			{
				char value;
				return _read(0, &value, 1) == 1 && value == 'x' ? 0 : 94;
			}
			if (wcsncmp(str, L"spawn-", 6) == 0)
			{
				bool pipeStdIn = wcscmp(str, L"spawn-pipe-stdin") == 0;
				bool nullStdIn = wcscmp(str, L"spawn-null-stdin") == 0;
				if (!pipeStdIn && !nullStdIn && wcscmp(str, L"spawn-invalid-stdin") != 0)
					return 95;

				HANDLE readPipe = nullptr;
				HANDLE writePipe = nullptr;
				if (pipeStdIn)
				{
					SECURITY_ATTRIBUTES sa = { sizeof(sa), nullptr, TRUE };
					if (!CreatePipe(&readPipe, &writePipe, &sa, 0))
						return GetLastError();
					DWORD written;
					if (!WriteFile(writePipe, "x", 1, &written, nullptr) || written != 1)
					{
						DWORD error = GetLastError();
						CloseHandle(readPipe);
						CloseHandle(writePipe);
						return error ? error : ERROR_WRITE_FAULT;
					}
					CloseHandle(writePipe);
					writePipe = nullptr;
				}

				STARTUPINFOW si = { sizeof(si) };
				si.dwFlags = STARTF_USESTDHANDLES;
				si.hStdInput = pipeStdIn ? readPipe : nullStdIn ? nullptr : INVALID_HANDLE_VALUE;
				si.hStdOutput = GetStdHandle(STD_OUTPUT_HANDLE);
				si.hStdError = GetStdHandle(STD_ERROR_HANDLE);
				wchar_t childArg[2048];
				swprintf_s(childArg, L"\"%s\" -stdout=%s", argv[0], pipeStdIn ? L"stdin-byte" : L"stdin-eof");
				PROCESS_INFORMATION pi;
				BOOL created = CreateProcessW(nullptr, childArg, nullptr, nullptr, TRUE, 0, nullptr, nullptr, &si, &pi);
				DWORD createError = created ? ERROR_SUCCESS : GetLastError();
				if (readPipe)
					CloseHandle(readPipe);
				if (!created)
					return createError;
				CloseHandle(pi.hThread);
				if (WaitForSingleObject(pi.hProcess, INFINITE) != WAIT_OBJECT_0)
					return GetLastError();
				DWORD exitCode;
				GetExitCodeProcess(pi.hProcess, &exitCode);
				CloseHandle(pi.hProcess);
				return exitCode;
			}
			if (wcscmp(str, L"pipe-child") == 0)
			{
				DWORD written;
				return WriteFile(GetStdHandle(STD_OUTPUT_HANDLE), "child-output\n", 13, &written, nullptr) && written == 13 ? 0 : GetLastError();
			}
			if (wcscmp(str, L"suspended-child-multiple") == 0)
			{
				SECURITY_ATTRIBUTES attributes = { sizeof(attributes), nullptr, TRUE };
				HANDLE readPipe = nullptr;
				HANDLE writePipe = nullptr;
				if (!CreatePipe(&readPipe, &writePipe, &attributes, 0))
					return GetLastError();
				SetHandleInformation(readPipe, HANDLE_FLAG_INHERIT, 0);

				STARTUPINFOW si = { sizeof(si) };
				si.dwFlags = STARTF_USESTDHANDLES;
				si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
				si.hStdOutput = writePipe;
				si.hStdError = writePipe;
				wchar_t childArg[2048];
				swprintf_s(childArg, L"\"%s\" -stdout=pipe-child", argv[0]);
				PROCESS_INFORMATION pi;
				if (!CreateProcessW(nullptr, childArg, nullptr, nullptr, TRUE, CREATE_SUSPENDED, nullptr, nullptr, &si, &pi))
					return GetLastError();
				if (ResumeThread(pi.hThread) == DWORD(-1))
				{
					DWORD error = GetLastError();
					TerminateProcess(pi.hProcess, 1);
					CloseHandle(pi.hThread);
					CloseHandle(pi.hProcess);
					CloseHandle(readPipe);
					CloseHandle(writePipe);
					return error;
				}
				CloseHandle(pi.hThread);
				CloseHandle(writePipe);

				HANDLE neverSignaled = CreateEventW(nullptr, TRUE, FALSE, nullptr);
				if (!neverSignaled)
				{
					DWORD error = GetLastError();
					TerminateProcess(pi.hProcess, 1);
					CloseHandle(pi.hProcess);
					CloseHandle(readPipe);
					return error;
				}
				HANDLE handles[] = { neverSignaled, pi.hProcess };
				DWORD waitResult = WaitForMultipleObjects(2, handles, FALSE, INFINITE);
				CloseHandle(neverSignaled);
				CloseHandle(pi.hProcess);
				if (waitResult != WAIT_OBJECT_0 + 1)
					return 94;

				char output[64];
				DWORD bytesRead = 0;
				BOOL readResult = ReadFile(readPipe, output, sizeof(output), &bytesRead, nullptr);
				CloseHandle(readPipe);
				if (!readResult || bytesRead != 13 || memcmp(output, "child-output\n", 13) != 0)
					return 95;
				DWORD written;
				return WriteFile(GetStdHandle(STD_OUTPUT_HANDLE), output, bytesRead, &written, nullptr) && written == bytesRead ? 0 : GetLastError();
			}
			if (wcscmp(str, L"suspended-child") == 0)
			{
				STARTUPINFOW si = { sizeof(si) };
				si.dwFlags = STARTF_USESTDHANDLES;
				si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
				si.hStdOutput = GetStdHandle(STD_OUTPUT_HANDLE);
				si.hStdError = GetStdHandle(STD_ERROR_HANDLE);
				wchar_t childArg[2048];
				swprintf_s(childArg, L"\"%s\" write=suspended-child.out,output", argv[0]);
				PROCESS_INFORMATION pi;
				if (!CreateProcessW(nullptr, childArg, nullptr, nullptr, TRUE, CREATE_SUSPENDED, nullptr, nullptr, &si, &pi))
					return GetLastError();
				DWORD processIdError = GetProcessId(pi.hProcess) ? ERROR_SUCCESS : GetLastError();
				if (ResumeThread(pi.hThread) == DWORD(-1))
				{
					DWORD error = GetLastError();
					TerminateProcess(pi.hProcess, 1);
					CloseHandle(pi.hThread);
					CloseHandle(pi.hProcess);
					return error;
				}
				CloseHandle(pi.hThread);
				if (WaitForSingleObject(pi.hProcess, INFINITE) != WAIT_OBJECT_0)
					return GetLastError();
				DWORD exitCode;
				if (!GetExitCodeProcess(pi.hProcess, &exitCode))
				{
					DWORD error = GetLastError();
					CloseHandle(pi.hProcess);
					return error;
				}
				CloseHandle(pi.hProcess);
				if (processIdError != ERROR_SUCCESS)
					return processIdError;
				if (exitCode != 0)
					return exitCode;
				char output[6];
				return ReadTestFile(output, sizeof(output), L"suspended-child.out") == sizeof(output) && memcmp(output, "output", sizeof(output)) == 0 ? 0 : 93;
			}
			if (wcscmp(str, L"query-std-name") == 0)
			{
				using NtQueryObjectFunc = LONG NTAPI(HANDLE, int, void*, ULONG, ULONG*);
				auto ntQueryObject = (NtQueryObjectFunc*)(void*)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtQueryObject");
				if (!ntQueryObject)
					return GetLastError();
				for (DWORD stream : { STD_INPUT_HANDLE, STD_OUTPUT_HANDLE, STD_ERROR_HANDLE })
				{
					alignas(8) unsigned char buffer[1024];
					ULONG returnLength = 0;
					if (ntQueryObject(GetStdHandle(stream), 1, buffer, sizeof(buffer), &returnLength) < 0) // ObjectNameInformation
						return 96;
					if (ntQueryObject(GetStdHandle(stream), 1, buffer, sizeof(buffer), nullptr) < 0)
						return 97;
					ULONG requiredLength = 0;
					if (ntQueryObject(GetStdHandle(stream), 1, buffer, 0, &requiredLength) >= 0 || requiredLength < sizeof(UNICODE_STRING))
						return 98;
				}
				return 0;
			}
			if (wcscmp(str, L"detached-child-query-std-name") == 0)
			{
				// A detoured child started without std handles gets UBA's fake std handles
				STARTUPINFOW si = { sizeof(si) };
				si.dwFlags = STARTF_USESTDHANDLES;
				wchar_t childArg[2048];
				swprintf_s(childArg, L"\"%s\" -stdout=query-std-name", argv[0]);
				PROCESS_INFORMATION pi;
				if (!CreateProcessW(nullptr, childArg, nullptr, nullptr, TRUE, DETACHED_PROCESS, nullptr, nullptr, &si, &pi))
					return GetLastError();
				CloseHandle(pi.hThread);
				if (WaitForSingleObject(pi.hProcess, INFINITE) != WAIT_OBJECT_0)
					return GetLastError();
				DWORD exitCode;
				GetExitCodeProcess(pi.hProcess, &exitCode);
				CloseHandle(pi.hProcess);
				return exitCode;
			}
			bool defaultChild = wcsncmp(str, L"default-child-", 14) == 0;
			if (defaultChild || wcsncmp(str, L"inherit-", 8) == 0)
			{
				STARTUPINFOW si = { sizeof(si) };
				si.dwFlags = STARTF_USESTDHANDLES;
				si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
				si.hStdOutput = GetStdHandle(STD_OUTPUT_HANDLE);
				si.hStdError = GetStdHandle(STD_ERROR_HANDLE);
				wchar_t childArg[2048];
				swprintf_s(childArg, L"\"%s\" -stdout=%s", argv[0], defaultChild ? str + 14 : str + 8);
				PROCESS_INFORMATION pi;
				if (!CreateProcessW(nullptr, childArg, nullptr, nullptr, TRUE, defaultChild ? 0 : DETACHED_PROCESS, nullptr, nullptr, &si, &pi))
					return GetLastError();
				CloseHandle(pi.hThread);
				if (WaitForSingleObject(pi.hProcess, INFINITE) != WAIT_OBJECT_0)
					return GetLastError();
				DWORD exitCode;
				GetExitCodeProcess(pi.hProcess, &exitCode);
				CloseHandle(pi.hProcess);
				return exitCode;
			}
			if (wcsncmp(str, L"set-", 4) == 0)
			{
				for (DWORD stream : { STD_OUTPUT_HANDLE, STD_ERROR_HANDLE })
				{
					HANDLE handle;
					if (!DuplicateHandle(GetCurrentProcess(), GetStdHandle(stream), GetCurrentProcess(), &handle, 0, TRUE, DUPLICATE_SAME_ACCESS))
						return GetLastError();
					if (!SetStdHandle(stream, handle))
						return GetLastError();
				}
				str += 4;
			}
			if (wcsncmp(str, L"merge-", 6) == 0)
			{
				if (!SetStdHandle(STD_ERROR_HANDLE, GetStdHandle(STD_OUTPUT_HANDLE)))
					return GetLastError();
				str += 6;
			}
			if (wcscmp(str, L"burst") == 0)
			{
				DWORD written;
				for (unsigned lineIndex = 0; lineIndex != 8192; ++lineIndex)
					if (!WriteFile(GetStdHandle(STD_OUTPUT_HANDLE), "out\n", 4, &written, nullptr) ||
						!WriteFile(GetStdHandle(STD_ERROR_HANDLE), "err\n", 4, &written, nullptr))
						return GetLastError();
				if (!WriteFile(GetStdHandle(STD_OUTPUT_HANDLE), "out-tail", 8, &written, nullptr) ||
					!WriteFile(GetStdHandle(STD_ERROR_HANDLE), "err-tail", 8, &written, nullptr))
					return GetLastError();
				return 0;
			}
			if (wcscmp(str, L"rootprocess") == 0)
			{
				STARTUPINFOW si;
				memset(&si, 0, sizeof(si));
				PROCESS_INFORMATION pi;
				memset(&pi, 0, sizeof(pi));
				wchar_t childArg[1024];
				wcscpy_s(childArg, 1024, argv[0]);
				wcscat_s(childArg, 1024, L" -stdout=childprocess");
				//wcscpy_s(childArg, 1024, L"\"c:\\sdk\\AutoSDK/HostWin64/Win64/MetalDeveloperTools/4.1/metal/macos/bin/metal.exe\" -v --target=air64-apple-darwin18.7.0 16384");

				SECURITY_ATTRIBUTES saAttr;
				saAttr.nLength = sizeof(SECURITY_ATTRIBUTES);
				saAttr.bInheritHandle = TRUE;
				saAttr.lpSecurityDescriptor = NULL;
				HANDLE readPipe;
				HANDLE writePipe;
				if (!CreatePipe(&readPipe, &writePipe, &saAttr, 0))
					return 1;

				if (!SetHandleInformation(readPipe, HANDLE_FLAG_INHERIT, 0))
					return 2;

				si.dwFlags = STARTF_USESTDHANDLES;
				si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
				si.hStdOutput = writePipe;
				si.hStdError = writePipe;

				DWORD flags = 0;//CREATE_NO_WINDOW;
				if (!CreateProcessW(nullptr, childArg, nullptr, nullptr, TRUE, flags, nullptr, nullptr, &si, &pi))
					return 3;
				CloseHandle(pi.hThread);
				CloseHandle(writePipe);

				char buf[4096] = { 0 };
				DWORD readCount = 0;
				if (!::ReadFile(readPipe, buf, sizeof(buf) - 1, &readCount, NULL))
				{
					LogError(L"Failed to read pipe %u %u", GetLastError(), readCount);
					return 4;
				}
				buf[readCount] = 0;
				if (strncmp(buf, "childprocess", 12) != 0)
					return 5;

				if (WaitForSingleObject(pi.hProcess, INFINITE) != WAIT_OBJECT_0)
					return 6;
				CloseHandle(pi.hProcess);
			}
			if (wcscmp(str, L"interleaved") == 0)
			{
				DWORD written;
				if (!WriteFile(GetStdHandle(STD_OUTPUT_HANDLE), "out", 3, &written, nullptr))
					return GetLastError();
				if (!WriteFile(GetStdHandle(STD_ERROR_HANDLE), "err\n", 4, &written, nullptr))
					return GetLastError();
				if (!WriteFile(GetStdHandle(STD_OUTPUT_HANDLE), "put\n", 4, &written, nullptr))
					return GetLastError();
			}
			else if (wcscmp(str, L"console-interleaved") == 0)
			{
				DWORD written;
				if (!WriteConsoleA(GetStdHandle(STD_OUTPUT_HANDLE), "out", 3, &written, nullptr))
					return GetLastError();
				if (!WriteConsoleW(GetStdHandle(STD_ERROR_HANDLE), L"err\n", 4, &written, nullptr))
					return GetLastError();
				if (!WriteConsoleA(GetStdHandle(STD_OUTPUT_HANDLE), "put\n", 4, &written, nullptr))
					return GetLastError();
			}
			else if (wcscmp(str, L"unterminated") == 0)
			{
				DWORD written;
				if (!WriteFile(GetStdHandle(STD_OUTPUT_HANDLE), "unterminated", 12, &written, nullptr))
					return GetLastError();
			}
			else if (wcscmp(str, L"wide") == 0)
			{
				const wchar_t text[] = L"wide text\n";
				const unsigned char* bytes = (const unsigned char*)text;
				DWORD byteCount = DWORD(sizeof(text) - sizeof(wchar_t));
				DWORD written;
				if (!WriteFile(GetStdHandle(STD_OUTPUT_HANDLE), bytes, 4, &written, nullptr))
					return GetLastError();
				if (!WriteFile(GetStdHandle(STD_OUTPUT_HANDLE), bytes + 4, 3, &written, nullptr))
					return GetLastError();
				if (!WriteFile(GetStdHandle(STD_OUTPUT_HANDLE), bytes + 7, byteCount - 7, &written, nullptr))
					return GetLastError();
			}
			else if (wcscmp(str, L"wide-stderr") == 0)
			{
				const wchar_t text[] = L"wide error\n";
				const unsigned char* bytes = (const unsigned char*)text;
				DWORD byteCount = DWORD(sizeof(text) - sizeof(wchar_t));
				DWORD written;
				if (!WriteFile(GetStdHandle(STD_ERROR_HANDLE), bytes, 4, &written, nullptr))
					return GetLastError();
				if (!WriteFile(GetStdHandle(STD_ERROR_HANDLE), bytes + 4, 3, &written, nullptr))
					return GetLastError();
				if (!WriteFile(GetStdHandle(STD_ERROR_HANDLE), bytes + 7, byteCount - 7, &written, nullptr))
					return GetLastError();
			}
			else if (wcscmp(str, L"crt-stderr") == 0)
			{
				if (_fileno(stderr) != 2)
					return 3;
				if (fprintf(stderr, "crt error\n") < 0)
					return 1;
				if (fflush(stderr) != 0)
					return 2;
			}
			else
				wprintf(L"%s\n", str);
		}
		else if (wcsncmp(arg, L"-virtualFile", 12) == 0)
		{
			const wchar_t* file = L"VirtualFile.in";
			HANDLE rh = CreateFileW(file, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
			if (rh == INVALID_HANDLE_VALUE)
				return LogError(L"Failed to open file %s", file);
			char data[4] = {};
			DWORD bytesRead;
			if (!ReadFile(rh, data, 4, &bytesRead, NULL) || bytesRead != 3)
				return LogError(L"Failed to read 3 bytes from file %s", file);
			CloseHandle(rh);
			if (memcmp(data, "FOO", 3) != 0)
				return LogError(L"File %s has wrong content", file);

			file = L"VirtualFile.out";
			HANDLE wh = CreateFileW(file, GENERIC_WRITE, FILE_SHARE_WRITE, NULL, CREATE_ALWAYS, 0, NULL);
			if (wh == INVALID_HANDLE_VALUE)
				return LogError(L"Failed to open file %s for write", file);
			if (!WriteFile(wh, "BAR", 3, NULL, NULL))
				return LogError(L"Failed to write 3 bytes to file %s", file);
			CloseHandle(wh);
		}
		else if (wcsncmp(arg, L"-read=", 6) == 0)
		{
			int callIndex = _wtoi(arg + 6);

			wchar_t buf[32];
			int read = ReadTestFile(buf, 32*2, L"SpecialFile1");
			if (read != 2)
				return LogError(L"Expected to read two bytes but got %i", read);
			buf[1] = 0;

			int readIndex = _wtoi(buf);
			if (callIndex != readIndex)
				return LogError(L"ReadTestFile callIndex (%i) different from readIndex (%i)", callIndex, readIndex);
			return 0;
		}
		else if (wcsncmp(arg, L"-write=", 7) == 0)
		{
			int callIndex = _wtoi(arg + 7);
			if (callIndex > 9)
				return LogError(L"CallIndex too large (%i)", callIndex);
			wchar_t buf[32];
			buf[0] = wchar_t('1' + callIndex);
			return WriteTestFile(buf, 2, L"SpecialFile1");
		}
		else if (wcsncmp(arg, L"-readwrite=", 11) == 0)
		{
			int callIndex = _wtoi(arg + 11);
			if (callIndex > 9)
				return LogError(L"CallIndex too large (%i)", callIndex);

			wchar_t buf[32];
			int read = ReadTestFile(buf, 32*2, L"SpecialFile1");
			if (read != 2)
				return LogError(L"Expected to read two bytes but got %i", read);
			buf[1] = 0;

			int readIndex = _wtoi(buf);
			if (callIndex != readIndex)
				return LogError(L"ReadWriteTestFile callIndex (%i) different from readIndex (%i)", callIndex, readIndex);

			buf[0] = wchar_t('1' + readIndex);
			return WriteTestFile(buf, 2, L"SpecialFile1");
		}
		else if (wcscmp(arg, L"-testRegisterVirtualFile") == 0)
		{
			wchar_t data[3];
			if (ReadTestFile(data, 6, L"First.txt") == -1)
				return -1;
			if (memcmp(data, L"Foo", 6) != 0)
				return -1;
			if (ReadTestFile(data, 6, L"Second.txt") == -1)
				return -1;
			if (memcmp(data, L"Bar", 6) != 0)
				return -1;
		}
		else if (wcsncmp(arg, L"-writeFileMap=", 14) == 0)
		{
			wchar_t* toWrite = arg + 14;
			if (WriteTestFile(toWrite, (wcslen(toWrite) + 1)*sizeof(wchar_t), L"File.h") == -1)
				return -1;
		}
		else if (wcsncmp(arg, L"-readFileMap=", 13) == 0)
		{
			wchar_t* toExpect = arg + 13;
			wchar_t buf[32] = {};
			if (ReadTestFile(buf, sizeof(buf) - sizeof(wchar_t), L"File.h") == -1) // Keep the last element as a terminator
				return -1;
			buf[sizeof(buf)/sizeof(buf[0]) - 1] = 0;
			if (wcscmp(toExpect, buf) != 0)
				return LogError(L"-readFileMap did not read what was expected (read %s, expected %s)", buf, toExpect);
		}
		else if (wcscmp(arg, L"-readWriteFileMap") == 0)
		{
			wchar_t buf[32];
			if (ReadTestFile(buf, 1, L"File.h") == -1)
				return -1;
			buf[0] = 'M';
			if (WriteTestFile(buf, 1, L"File.h") == -1)
				return -1;
			buf[0] = 0;
			if (ReadTestFile(buf, 1, L"File.h") == -1)
				return -1;
			if (buf[0] != 'M')
				return -1;
		}
		else if (wcsncmp(arg, L"-createFileEmptyFile=", 21) == 0)
		{
			wchar_t* fileName = arg + 22;
			if (WriteTestFile("", 0, fileName) == -1)
				return -1;
		}
		else
		{
			if (!detoursHandle)
				return LogError(L"Did not find UbaDetours.dll in process!!!\n");

			using u32 = unsigned int;
			using UbaSendCustomMessageFunc = u32(const void* send, u32 sendSize, void* recv, u32 recvCapacity);

			UbaSendCustomMessageFunc* sendMessage = (UbaSendCustomMessageFunc*)GetProcAddress(detoursHandle, "UbaSendCustomMessage");
			if (!sendMessage)
				return LogError(L"Couldn't find UbaSendCustomMessage function in UbaDetours.dll");

			const wchar_t* helloMsg = L"Hello from client";
			wchar_t response[256];
			u32 responseSize = (*sendMessage)(helloMsg, u32(wcslen(helloMsg)) * 2, response, 256 * 2);
			if (responseSize == 0)
				return LogError(L"Didn't get proper response from session");
			//wprintf(L"Recv: %.*s\n", responseSize / 2, response);
		}
	}
	return 0;
}
