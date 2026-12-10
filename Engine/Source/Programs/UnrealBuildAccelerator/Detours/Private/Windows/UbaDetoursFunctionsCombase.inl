// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

// Only called from objects handed out by Detoured_CoCreateInstance, so the combase detours, which set g_coTaskMemFree, are attached
static void LazyCoTaskMemFree(void* mem)
{
	decltype(CoTaskMemFree)* coTaskMemFree = g_coTaskMemFree;
	UBA_ASSERT(coTaskMemFree);
	if (coTaskMemFree)
	{
		coTaskMemFree(mem);
	}
}

// IFileOperation runs deletes through the shell, which post-processes them with recycle bin validation of the item's drive.
// With vfs the drive (Z:\UEVFS\...) does not exist on the machine, so explorer pops up a modal "Recycle Bin is corrupted"
// dialog and the process hangs forever (seen with clang-cl crash cleanup, llvm::sys::fs::remove_directories).
// This object performs plain delete batches itself through the (detoured) file apis and forwards everything else to the
// real file operation object. Deletes are always permanent, recycle flags are ignored.
class UbaFileOperation final : public IFileOperation
{
public:
	UbaFileOperation(DWORD clsContext) : m_clsContext(clsContext) {}

	~UbaFileOperation()
	{
		for (IShellItem* item : m_deletes)
			item->Release();
		if (m_real)
			m_real->Release();
	}

	HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override
	{
		if (!ppv)
			return E_POINTER;
		if (!IsEqualIID(riid, IID_IUnknown) && !IsEqualIID(riid, __uuidof(IFileOperation)))
		{
			*ppv = nullptr;
			return E_NOINTERFACE;
		}
		*ppv = static_cast<IFileOperation*>(this);
		AddRef();
		return S_OK;
	}

	ULONG STDMETHODCALLTYPE AddRef() override { return InterlockedIncrement(&m_refCount); }

	ULONG STDMETHODCALLTYPE Release() override
	{
		LONG refCount = InterlockedDecrement(&m_refCount);
		if (!refCount)
			delete this;
		return refCount;
	}

	HRESULT STDMETHODCALLTYPE SetOperationFlags(DWORD dwOperationFlags) override
	{
		m_flags = dwOperationFlags;
		m_flagsSet = true;
		return m_real ? m_real->SetOperationFlags(dwOperationFlags) : S_OK;
	}

	HRESULT STDMETHODCALLTYPE SetOwnerWindow(HWND hwndOwner) override
	{
		m_owner = hwndOwner;
		return m_real ? m_real->SetOwnerWindow(hwndOwner) : S_OK;
	}

	HRESULT STDMETHODCALLTYPE DeleteItem(IShellItem* psiItem, IFileOperationProgressSink* pfopsItem) override
	{
		if (!psiItem)
			return E_INVALIDARG;
		if (m_real || pfopsItem)
			return Forward([&](IFileOperation* real) { return real->DeleteItem(psiItem, pfopsItem); });
		psiItem->AddRef();
		m_deletes.push_back(psiItem);
		return S_OK;
	}

	HRESULT STDMETHODCALLTYPE DeleteItems(IUnknown* punkItems) override
	{
		IShellItemArray* items = nullptr;
		if (m_real || !punkItems || FAILED(punkItems->QueryInterface(__uuidof(IShellItemArray), (void**)&items)))
			return Forward([&](IFileOperation* real) { return real->DeleteItems(punkItems); });
		DWORD count = 0;
		HRESULT hr = items->GetCount(&count);
		for (DWORD i = 0; SUCCEEDED(hr) && i != count; ++i)
		{
			IShellItem* item = nullptr;
			hr = items->GetItemAt(i, &item);
			if (SUCCEEDED(hr))
				m_deletes.push_back(item);
		}
		items->Release();
		return hr;
	}

	HRESULT STDMETHODCALLTYPE PerformOperations() override
	{
		if (m_real)
			return m_real->PerformOperations();

		DWORD firstError = ERROR_SUCCESS;
		for (IShellItem* item : m_deletes)
		{
			DWORD error = ERROR_SUCCESS;
			PWSTR itemPath = nullptr;
			HRESULT hr = item->GetDisplayName(SIGDN_FILESYSPATH, &itemPath);
			if (SUCCEEDED(hr))
			{
				m_path.Clear().Append(itemPath);
				LazyCoTaskMemFree(itemPath);
				DWORD attributes = GetFileAttributesW(m_path.data);
				if (attributes == INVALID_FILE_ATTRIBUTES)
					error = GetLastError();
				else
					error = DeleteRecursive(attributes);
				DEBUG_LOG_DETOURED(L"FileOperation", L"DeleteItem (%ls) -> %u", m_path.data, error);
			}
			else
				error = HRESULT_CODE(hr);
			item->Release();
			if (error != ERROR_SUCCESS && firstError == ERROR_SUCCESS)
				firstError = error;
		}
		m_deletes.clear();

		if (firstError == ERROR_SUCCESS)
			return S_OK;
		m_aborted = true;
		return HRESULT_FROM_WIN32(firstError);
	}

	HRESULT STDMETHODCALLTYPE GetAnyOperationsAborted(BOOL* pfAnyOperationsAborted) override
	{
		if (m_real)
			return m_real->GetAnyOperationsAborted(pfAnyOperationsAborted);
		if (!pfAnyOperationsAborted)
			return E_POINTER;
		*pfAnyOperationsAborted = m_aborted;
		return S_OK;
	}

	// Everything below is not used for plain deletes and switches over to the real file operation object
	HRESULT STDMETHODCALLTYPE Advise(IFileOperationProgressSink* pfops, DWORD* pdwCookie) override { return Forward([&](IFileOperation* real) { return real->Advise(pfops, pdwCookie); }); }
	HRESULT STDMETHODCALLTYPE Unadvise(DWORD dwCookie) override { return Forward([&](IFileOperation* real) { return real->Unadvise(dwCookie); }); }
	HRESULT STDMETHODCALLTYPE SetProgressMessage(LPCWSTR pszMessage) override { return Forward([&](IFileOperation* real) { return real->SetProgressMessage(pszMessage); }); }
	HRESULT STDMETHODCALLTYPE SetProgressDialog(IOperationsProgressDialog* popd) override { return Forward([&](IFileOperation* real) { return real->SetProgressDialog(popd); }); }
	HRESULT STDMETHODCALLTYPE SetProperties(IPropertyChangeArray* pproparray) override { return Forward([&](IFileOperation* real) { return real->SetProperties(pproparray); }); }
	HRESULT STDMETHODCALLTYPE ApplyPropertiesToItem(IShellItem* psiItem) override { return Forward([&](IFileOperation* real) { return real->ApplyPropertiesToItem(psiItem); }); }
	HRESULT STDMETHODCALLTYPE ApplyPropertiesToItems(IUnknown* punkItems) override { return Forward([&](IFileOperation* real) { return real->ApplyPropertiesToItems(punkItems); }); }
	HRESULT STDMETHODCALLTYPE RenameItem(IShellItem* psiItem, LPCWSTR pszNewName, IFileOperationProgressSink* pfopsItem) override { return Forward([&](IFileOperation* real) { return real->RenameItem(psiItem, pszNewName, pfopsItem); }); }
	HRESULT STDMETHODCALLTYPE RenameItems(IUnknown* pUnkItems, LPCWSTR pszNewName) override { return Forward([&](IFileOperation* real) { return real->RenameItems(pUnkItems, pszNewName); }); }
	HRESULT STDMETHODCALLTYPE MoveItem(IShellItem* psiItem, IShellItem* psiDestinationFolder, LPCWSTR pszNewName, IFileOperationProgressSink* pfopsItem) override { return Forward([&](IFileOperation* real) { return real->MoveItem(psiItem, psiDestinationFolder, pszNewName, pfopsItem); }); }
	HRESULT STDMETHODCALLTYPE MoveItems(IUnknown* punkItems, IShellItem* psiDestinationFolder) override { return Forward([&](IFileOperation* real) { return real->MoveItems(punkItems, psiDestinationFolder); }); }
	HRESULT STDMETHODCALLTYPE CopyItem(IShellItem* psiItem, IShellItem* psiDestinationFolder, LPCWSTR pszCopyName, IFileOperationProgressSink* pfopsItem) override { return Forward([&](IFileOperation* real) { return real->CopyItem(psiItem, psiDestinationFolder, pszCopyName, pfopsItem); }); }
	HRESULT STDMETHODCALLTYPE CopyItems(IUnknown* punkItems, IShellItem* psiDestinationFolder) override { return Forward([&](IFileOperation* real) { return real->CopyItems(punkItems, psiDestinationFolder); }); }
	HRESULT STDMETHODCALLTYPE NewItem(IShellItem* psiDestinationFolder, DWORD dwFileAttributes, LPCWSTR pszName, LPCWSTR pszTemplateName, IFileOperationProgressSink* pfopsItem) override { return Forward([&](IFileOperation* real) { return real->NewItem(psiDestinationFolder, dwFileAttributes, pszName, pszTemplateName, pfopsItem); }); }

private:
	// Creates the real object on first use and replays the state and queued deletes so operation order is kept
	template<typename Func>
	HRESULT Forward(const Func& func)
	{
		if (!m_real)
		{
			IFileOperation* real = nullptr;
			HRESULT hr = True_CoCreateInstance(__uuidof(::FileOperation), nullptr, m_clsContext, __uuidof(IFileOperation), (void**)&real);
			if (FAILED(hr))
				return hr;
			if (m_flagsSet)
				real->SetOperationFlags(m_flags);
			if (m_owner)
				real->SetOwnerWindow(m_owner);
			for (IShellItem* item : m_deletes)
			{
				hr = real->DeleteItem(item, nullptr);
				if (FAILED(hr))
				{
					real->Release(); // Deletes stay queued, the next call or PerformOperations still handles them
					return hr;
				}
			}
			for (IShellItem* item : m_deletes)
				item->Release();
			m_deletes.clear();
			m_real = real;
		}
		return func(m_real);
	}

	// Deletes m_path. Directories are deleted recursively but reparse points are not followed
	DWORD DeleteRecursive(DWORD attributes)
	{
		if (attributes & FILE_ATTRIBUTE_READONLY)
			SetFileAttributesW(m_path.data, attributes & ~FILE_ATTRIBUTE_READONLY);

		if (!(attributes & FILE_ATTRIBUTE_DIRECTORY))
			return DeleteFileW(m_path.data) ? ERROR_SUCCESS : GetLastError();

		DWORD firstError = ERROR_SUCCESS;
		if (!(attributes & FILE_ATTRIBUTE_REPARSE_POINT))
		{
			u32 pathLen = m_path.count;
			if (m_path.count && m_path[m_path.count - 1] != L'\\')
				m_path.Append(L'\\');
			u32 dirLen = m_path.count;

			WIN32_FIND_DATAW fd;
			HANDLE findHandle = FindFirstFileW(m_path.Append(L'*').data, &fd);
			if (findHandle != INVALID_HANDLE_VALUE)
			{
				do
				{
					if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0)
						continue;
					m_path.Resize(dirLen).Append(fd.cFileName);
					DWORD error = DeleteRecursive(fd.dwFileAttributes);
					if (error != ERROR_SUCCESS && firstError == ERROR_SUCCESS)
						firstError = error;
				}
				while (FindNextFileW(findHandle, &fd));
				FindClose(findHandle);
			}
			m_path.Resize(pathLen);
		}

		if (!RemoveDirectoryW(m_path.data) && firstError == ERROR_SUCCESS)
			firstError = GetLastError();
		return firstError;
	}

	LONG m_refCount = 1;
	DWORD m_clsContext;
	DWORD m_flags = 0;
	bool m_flagsSet = false;
	HWND m_owner = nullptr;
	BOOL m_aborted = FALSE;
	IFileOperation* m_real = nullptr;
	Vector<IShellItem*> m_deletes;
	StringBuffer<32 * 1024> m_path;
};

HRESULT Detoured_CoCreateInstance(REFCLSID rclsid, LPUNKNOWN pUnkOuter, DWORD dwClsContext, REFIID riid, LPVOID *ppv)
{
	// Special handling for com object used to figure out visual studio installation. This is used as a fallback path for lld-link.exe among others
	// {177F0C4A-1CD3-4DE7-A32C-71DBBB9FA36D}
	static const CLSID CLSID_SetupConfiguration = { 0x177F0C4A, 0x1CD3, 0x4DE7, { 0xA3, 0x2C, 0x71, 0xDB, 0xBB, 0x9F, 0xA3, 0x6D } };

	if (IsEqualCLSID(rclsid, CLSID_SetupConfiguration))
	{
		DEBUG_LOG_DETOURED(L"CoCreateInstance", L"(VisualStudioSetup) %s", GuidToString((Guid&)rclsid).data);
		// TODO: Should probably not be hard coded and instead be transferred from host
		const wchar_t* dllPath = L"c:\\ProgramData\\Microsoft\\VisualStudio\\Setup\\x64\\Microsoft.VisualStudio.Setup.Configuration.Native.dll";
		HMODULE hMod = LoadLibraryW(dllPath);
		if (!hMod)
			return REGDB_E_CLASSNOTREG;
		typedef HRESULT (WINAPI* FnDllGetClassObject)(REFCLSID, REFIID, LPVOID*);
		auto DllGetClassObject = (FnDllGetClassObject)(void*)GetProcAddress(hMod, "DllGetClassObject");
		if (!DllGetClassObject)
			return REGDB_E_CLASSNOTREG;
		IClassFactory* pCF = nullptr;
		HRESULT hr = DllGetClassObject(rclsid, IID_IClassFactory, (void**)&pCF);
		if (FAILED(hr)) return hr;
		hr = pCF->CreateInstance(pUnkOuter, riid, ppv);
		pCF->Release();
		return hr;
	}

	// Shell file operations, see UbaFileOperation
	if (IsEqualCLSID(rclsid, __uuidof(::FileOperation)) && !pUnkOuter && ppv && (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, __uuidof(IFileOperation))))
	{
		DEBUG_LOG_DETOURED(L"CoCreateInstance", L"(FileOperation) %s", GuidToString((Guid&)rclsid).data);
		*ppv = static_cast<IFileOperation*>(new UbaFileOperation(dwClsContext));
		return S_OK;
	}

	DEBUG_LOG_DETOURED(L"CoCreateInstance", L"%s", GuidToString((Guid&)rclsid).data);
	return True_CoCreateInstance(rclsid, pUnkOuter, dwClsContext, riid, ppv);
}
