// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

// Define INITGUID before any include that could pull in <d3dshadercacheregistration.h> so that
// DEFINE_GUID(CLSID_D3DShaderCacheInstallerFactory, ...) emits a *definition* in this TU. We are
// the canonical owner of that symbol for the engine. <d3dshadercacheregistration.h> below is
// #pragma once -- so a later <initguid.h> in this same TU would be too late.
#define INITGUID

#include "ASDPSDBRegistration.h"

#include "ASDCoreLog.h"
#include "ASDUtils.h"

#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "Misc/Paths.h"

#include "Windows/AllowWindowsPlatformTypes.h"
THIRD_PARTY_INCLUDES_START
#include <initguid.h>
#include <combaseapi.h>
#include <d3d12.h>
#include <d3dshadercacheregistration.h>
THIRD_PARTY_INCLUDES_END
#include "Windows/HideWindowsPlatformTypes.h"

namespace ASDCore
{

// Default + only installer client used by FShaderCacheRegistration. Implements the SDK's
// ID3DShaderCacheInstallerClient directly (the SDK treats it as a plain callback, no IUnknown).
//
// HandleDriverUpdate fires on a D3D runtime worker thread. The Owner pointer and Owner->Installer
// are written on the game thread during Initialize/Shutdown; see THREADING note on
// FShaderCacheRegistration::OnDriverUpdate.
class FShaderCacheInstallerClient : public ID3DShaderCacheInstallerClient
{
public:
	FShaderCacheInstallerClient(const FString& InInstallerName, FShaderCacheRegistration* InOwner)
		: InstallerName(InInstallerName)
		, Owner(InOwner)
	{}

	virtual ~FShaderCacheInstallerClient() = default;

	virtual HRESULT STDMETHODCALLTYPE GetInstallerName(SIZE_T* pNameLength, wchar_t* pName) override
	{
		if (!pNameLength)
		{
			return E_POINTER;
		}
		const SIZE_T RequiredLength = InstallerName.Len() + 1;
		if (!pName)
		{
			*pNameLength = RequiredLength;
			return S_OK;
		}
		if (*pNameLength < RequiredLength)
		{
			*pNameLength = RequiredLength;
			return S_FALSE;
		}
		FCString::Strncpy(pName, *InstallerName, *pNameLength);
		*pNameLength = RequiredLength;
		return S_OK;
	}

	virtual D3D_SHADER_CACHE_APP_REGISTRATION_SCOPE STDMETHODCALLTYPE GetInstallerScope() override
	{
		return D3D_SHADER_CACHE_APP_REGISTRATION_SCOPE_USER;
	}

	// NOTE on Shutdown race: this runs on a D3D runtime worker thread. The SDK does not
	// document whether Installer->Release() in Shutdown() drains in-flight callbacks, so a
	// theoretical UAF window exists where Shutdown destroys OwnedClient while a worker is
	// mid-HandleDriverUpdate. Accepted for now -- driver updates during shutdown are
	// vanishingly rare in practice. Revisit if observed, or if Microsoft publishes a drain
	// contract.
	virtual HRESULT STDMETHODCALLTYPE HandleDriverUpdate(ID3DShaderCacheInstaller* pInstaller) override
	{
		UE_LOG(LogASDCore, Display, TEXT("Driver update notification received"));
		if (!Owner)
		{
			return S_OK;
		}
		if (pInstaller != Owner->Installer)
		{
			UE_LOG(LogASDCore, Warning,
				TEXT("Driver-update callback for unexpected installer (got %p, owner has %p) -- suppressing broadcast"),
				pInstaller, Owner->Installer);
			return S_OK;
		}
		Owner->OnDriverUpdate.Broadcast();
		return S_OK;
	}

private:
	FString                   InstallerName;
	FShaderCacheRegistration* Owner;
};

FShaderCacheRegistration::FShaderCacheRegistration() = default;

FShaderCacheRegistration::~FShaderCacheRegistration()
{
	Shutdown();
}

bool FShaderCacheRegistration::IsInitialized() const
{
	return Installer != nullptr;
}

bool FShaderCacheRegistration::Initialize(const FString& InstallerName)
{
	if (IsInitialized())
	{
		UE_LOG(LogASDCore, Warning, TEXT("Initialize called on already-initialized registration; ignoring"));
		return true;
	}

	// COM init: try to bring COM up unconditionally. If the caller (e.g. D3D12 RHI / AGS) has
	// already initialized COM on this thread with a different apartment model, we get
	// RPC_E_CHANGED_MODE -- non-fatal, we just don't CoUninitialize on exit. Otherwise we own
	// the init and must release it in Shutdown.
	HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
	if (hr == RPC_E_CHANGED_MODE)
	{
		UE_LOG(LogASDCore, Verbose, TEXT("COM already initialized with different apartment model (RPC_E_CHANGED_MODE) -- continuing"));
	}
	else if (FAILED(hr))
	{
		UE_LOG(LogASDCore, Error, TEXT("Failed to initialize COM: 0x%08X"), hr);
		return false;
	}
	else
	{
		bCOMInitialized = true;
	}

	// Default installer client (always); routes driver-update -> OnDriverUpdate multicast.
	OwnedClient = MakeUnique<FShaderCacheInstallerClient>(InstallerName, this);

	// Resolve D3D12GetInterface dynamically from the loaded d3d12.dll.The AgilitySDK runtime
	// is loaded behind d3d12.dll via D3D12SDKVersion/D3D12SDKPath redirection, so this entry
	// point reaches the AgilitySDK's D3D12Core.dll at runtime.
	void* D3D12DllHandle = FPlatformProcess::GetDllHandle(TEXT("d3d12.dll"));
	if (!D3D12DllHandle)
	{
		UE_LOG(LogASDCore, Error, TEXT("Failed to get handle to d3d12.dll"));
		Shutdown();
		return false;
	}

	typedef HRESULT(WINAPI* FD3D12GetInterface)(REFCLSID, REFIID, void**);
	FD3D12GetInterface D3D12GetInterfaceFnPtr = reinterpret_cast<FD3D12GetInterface>(FPlatformProcess::GetDllExport(D3D12DllHandle, TEXT("D3D12GetInterface")));
	if (!D3D12GetInterfaceFnPtr)
	{
		UE_LOG(LogASDCore, Error, TEXT("D3D12GetInterface not found in d3d12.dll"));
		Shutdown();
		return false;
	}

	hr = D3D12GetInterfaceFnPtr(CLSID_D3DShaderCacheInstallerFactory, IID_PPV_ARGS(&Factory));
	if (FAILED(hr) || !Factory)
	{
		UE_LOG(LogASDCore, Error, TEXT("Failed to get D3DShaderCacheInstallerFactory: 0x%08X"), hr);
		Shutdown();
		return false;
	}

	hr = Factory->CreateInstaller(OwnedClient.Get(), IID_PPV_ARGS(&Installer));
	if (FAILED(hr) || !Installer)
	{
		UE_LOG(LogASDCore, Error, TEXT("Failed to create shader cache installer: 0x%08X"), hr);
		Shutdown();
		return false;
	}

	UE_LOG(LogASDCore, Display, TEXT("Shader cache installer initialized"));


	return true;
}

void FShaderCacheRegistration::Shutdown()
{
	if (Application) { Application->Release(); Application = nullptr; }
	if (Installer)   { Installer->Release();   Installer   = nullptr; }
	if (Factory)     { Factory->Release();     Factory     = nullptr; }
	// See HandleDriverUpdate for the worker-thread race window we accept here.
	OwnedClient.Reset();
	if (bCOMInitialized)
	{
		CoUninitialize();
		bCOMInitialized = false;
	}
}

bool FShaderCacheRegistration::RegisterApplication(const FApplicationDesc& Desc)
{
	if (!Installer || Desc.AppName.IsEmpty())
	{
		return false;
	}

	// Clean up any prior registrations for this AppName before re-registering.
	UnregisterAllByAppName(Desc.AppName);

	// Release the previous Application ref on this instance
	if (Application) { Application->Release(); Application = nullptr; }

	D3D_SHADER_CACHE_APPLICATION_DESC AppDesc = {};
	AppDesc.pExeFilename        = *Desc.ExeFilename;
	AppDesc.pName               = *Desc.AppName;
	AppDesc.Version.Version     = Desc.AppVersion;
	AppDesc.pEngineName         = *Desc.EngineName;
	AppDesc.EngineVersion.Version = Desc.EngineVersion;

	HRESULT hr = Installer->RegisterApplication(*Desc.ExePath, &AppDesc, IID_PPV_ARGS(&Application));
	if (FAILED(hr) || !Application)
	{
		UE_LOG(LogASDCore, Error, TEXT("Failed to register application: 0x%08X"), hr);
		return false;
	}

	UE_LOG(LogASDCore, Display, TEXT("Application registered: %s"), *Desc.AppName);
	UE_LOG(LogASDCore, Display, TEXT("  Exe:  %s"), *Desc.ExeFilename);
	UE_LOG(LogASDCore, Display, TEXT("  Path: %s"), *Desc.ExePath);
	return true;
}

bool FShaderCacheRegistration::RegisterComponent(const FString& ComponentName,
                                                 const FString& SODBPath,
                                                 const TArray<FPSDBEntry>& Entries)
{
	if (!Application)
	{
		return false;
	}

	TArray<D3D_SHADER_CACHE_PSDB_PROPERTIES> Props;
	Props.Reserve(Entries.Num());
	for (const FPSDBEntry& Entry : Entries)
	{
		D3D_SHADER_CACHE_PSDB_PROPERTIES Prop = {};
		Prop.pAdapterFamily = *Entry.AdapterFamily;
		Prop.pPsdbPath      = *Entry.PSDBPath;
		Props.Add(Prop);
	}

	ID3DShaderCacheComponent* Component = nullptr;
	HRESULT hr = Application->RegisterComponent(
		*ComponentName,
		*SODBPath,
		Props.Num(),
		Props.GetData(),
		IID_PPV_ARGS(&Component));

	if (FAILED(hr))
	{
		UE_LOG(LogASDCore, Error, TEXT("Failed to register component '%s': 0x%08X"), *ComponentName, hr);
		return false;
	}

	UE_LOG(LogASDCore, Display, TEXT("Component registered: %s"), *ComponentName);
	UE_LOG(LogASDCore, Display, TEXT("  SODB: %s"), *SODBPath);
	for (const FPSDBEntry& Entry : Entries)
	{
		UE_LOG(LogASDCore, Display, TEXT("  PSDB [%s]: %s"), *Entry.AdapterFamily, *Entry.PSDBPath);
	}

	if (Component) { Component->Release(); }
	return true;
}

bool FShaderCacheRegistration::GetLocalAdapter(const FApplicationDesc& Desc, FLocalAdapterInfo& Out)
{
	if (!Installer)
	{
		return false;
	}

	const uint32 MaxCount = Installer->GetMaxPrecompileTargetCount();
	if (MaxCount == 0)
	{
		return false;
	}

	D3D_SHADER_CACHE_APPLICATION_DESC AppDesc = {};
	AppDesc.pExeFilename          = *Desc.ExeFilename;
	AppDesc.pName                 = *Desc.AppName;
	AppDesc.Version.Version       = Desc.AppVersion;
	AppDesc.pEngineName           = *Desc.EngineName;
	AppDesc.EngineVersion.Version = Desc.EngineVersion;

	TArray<D3D_SHADER_CACHE_COMPILER_PROPERTIES> Targets;
	Targets.SetNum(MaxCount);
	uint32 TargetCount = MaxCount;

	HRESULT hr = Installer->GetPrecompileTargets(
		&AppDesc, &TargetCount, Targets.GetData(),
		D3D_SHADER_CACHE_TARGET_FLAG_NONE);

	if (FAILED(hr) || TargetCount == 0)
	{
		return false;
	}

	// Use the first target. Known limitation: on hybrid-GPU machines (e.g. Optimus iGPU + dGPU)
	// the first entry is not guaranteed to be the adapter D3D12 actually renders on -- DXGI and
	// the D3D shader-cache runtime can disagree on enumeration order, and we don't currently
	// cross-reference against the active D3D12 device LUID. Callers that need a specific adapter
	// should override at the request level.
	Out.AdapterFamily = Targets[0].szAdapterFamily;
	Out.MinABIVersion = Targets[0].MinimumABISupportVersion;
	Out.MaxABIVersion = Targets[0].MaximumABISupportVersion;
	return true;
}

bool FShaderCacheRegistration::QueryPrecompileTargets(const FApplicationDesc& Desc)
{
	if (!Installer)
	{
		return false;
	}

	const uint32 MaxCount = Installer->GetMaxPrecompileTargetCount();
	if (MaxCount == 0)
	{
		UE_LOG(LogASDCore, Display, TEXT("No precompile targets available"));
		return true;
	}

	D3D_SHADER_CACHE_APPLICATION_DESC AppDesc = {};
	AppDesc.pExeFilename          = *Desc.ExeFilename;
	AppDesc.pName                 = *Desc.AppName;
	AppDesc.Version.Version       = Desc.AppVersion;
	AppDesc.pEngineName           = *Desc.EngineName;
	AppDesc.EngineVersion.Version = Desc.EngineVersion;

	TArray<D3D_SHADER_CACHE_COMPILER_PROPERTIES> Targets;
	Targets.SetNum(MaxCount);
	uint32 TargetCount = MaxCount;

	HRESULT hr = Installer->GetPrecompileTargets(
		&AppDesc, &TargetCount, Targets.GetData(),
		D3D_SHADER_CACHE_TARGET_FLAG_NONE);

	if (FAILED(hr))
	{
		UE_LOG(LogASDCore, Error, TEXT("Failed to get precompile targets: 0x%08X"), hr);
		return false;
	}

	UE_LOG(LogASDCore, Display, TEXT(""));
	UE_LOG(LogASDCore, Display, TEXT("=== Available Precompile Targets ==="));
	for (uint32 i = 0; i < TargetCount; ++i)
	{
		UE_LOG(LogASDCore, Display, TEXT("  Target %d:"), i);
		UE_LOG(LogASDCore, Display, TEXT("    Adapter Family: %s"), Targets[i].szAdapterFamily);
		UE_LOG(LogASDCore, Display, TEXT("    ABI Support: %llu - %llu"),
			Targets[i].MinimumABISupportVersion, Targets[i].MaximumABISupportVersion);
		UE_LOG(LogASDCore, Display, TEXT("    Compiler Version: 0x%016llX"), Targets[i].CompilerVersion.Version);
		UE_LOG(LogASDCore, Display, TEXT("    App Profile Version: 0x%016llX"), Targets[i].ApplicationProfileVersion.Version);
	}

	return true;
}

bool FShaderCacheRegistration::ListRegistrations()
{
	if (!Installer)
	{
		return false;
	}

	const uint32 AppCount = Installer->GetApplicationCount();
	UE_LOG(LogASDCore, Display, TEXT(""));
	UE_LOG(LogASDCore, Display, TEXT("=== Registered Applications: %d ==="), AppCount);

	for (uint32 i = 0; i < AppCount; ++i)
	{
		ID3DShaderCacheApplication* App = nullptr;
		HRESULT hr = Installer->GetApplication(i, IID_PPV_ARGS(&App));
		if (FAILED(hr) || !App)
		{
			continue;
		}

		const wchar_t* ExePath = nullptr;
		App->GetExePath(&ExePath);

		D3D_SHADER_CACHE_APPLICATION_DESC Desc = {};
		App->GetDesc(&Desc);

		UE_LOG(LogASDCore, Display, TEXT(""));
		UE_LOG(LogASDCore, Display, TEXT("  [%d] %s"), i, Desc.pName ? Desc.pName : TEXT("(null)"));
		UE_LOG(LogASDCore, Display, TEXT("      Exe:    %s"), Desc.pExeFilename ? Desc.pExeFilename : TEXT("(null)"));
		UE_LOG(LogASDCore, Display, TEXT("      Path:   %s"), ExePath ? ExePath : TEXT("(null)"));
		UE_LOG(LogASDCore, Display, TEXT("      Engine: %s"), Desc.pEngineName ? Desc.pEngineName : TEXT("(null)"));

		const uint32 CompCount = App->GetComponentCount();
		for (uint32 j = 0; j < CompCount; ++j)
		{
			ID3DShaderCacheComponent* Comp = nullptr;
			hr = App->GetComponent(j, IID_PPV_ARGS(&Comp));
			if (FAILED(hr) || !Comp)
			{
				continue;
			}

			const wchar_t* CompName = nullptr;
			Comp->GetComponentName(&CompName);

			const wchar_t* SODBPath = nullptr;
			Comp->GetStateObjectDatabasePath(&SODBPath);

			UE_LOG(LogASDCore, Display, TEXT("      Component [%d]: %s"), j, CompName ? CompName : TEXT("(null)"));
			UE_LOG(LogASDCore, Display, TEXT("        SODB: %s"), SODBPath ? SODBPath : TEXT("(null)"));

			const uint32 PSDBCount = Comp->GetPrecompiledShaderDatabaseCount();
			if (PSDBCount > 0)
			{
				TArray<D3D_SHADER_CACHE_PSDB_PROPERTIES> PSDBProps;
				PSDBProps.SetNum(PSDBCount);
				if (SUCCEEDED(Comp->GetPrecompiledShaderDatabases(PSDBCount, PSDBProps.GetData())))
				{
					for (uint32 k = 0; k < PSDBCount; ++k)
					{
						UE_LOG(LogASDCore, Display, TEXT("        PSDB [%s]: %s"),
							PSDBProps[k].pAdapterFamily ? PSDBProps[k].pAdapterFamily : TEXT("(null)"),
							PSDBProps[k].pPsdbPath     ? PSDBProps[k].pPsdbPath     : TEXT("(null)"));
					}
				}
			}

			Comp->Release();
		}

		App->Release();
	}

	return true;
}

bool FShaderCacheRegistration::ClearAll()
{
	if (!Installer)
	{
		return false;
	}

	HRESULT hr = Installer->ClearAllState();
	if (FAILED(hr))
	{
		UE_LOG(LogASDCore, Error, TEXT("Failed to clear all registrations: 0x%08X"), hr);
		return false;
	}

	UE_LOG(LogASDCore, Display, TEXT("All shader cache registrations cleared"));
	return true;
}

int32 FShaderCacheRegistration::UnregisterAllByAppName(const FString& AppName)
{
	if (!Installer || AppName.IsEmpty())
	{
		return 0;
	}

	// Collect first, remove second: RemoveApplication may invalidate the iteration order.
	TArray<ID3DShaderCacheApplication*> ToRemove;

	const uint32 AppCount = Installer->GetApplicationCount();
	for (uint32 i = 0; i < AppCount; ++i)
	{
		ID3DShaderCacheApplication* App = nullptr;
		HRESULT hr = Installer->GetApplication(i, IID_PPV_ARGS(&App));
		if (FAILED(hr) || !App)
		{
			continue;
		}

		D3D_SHADER_CACHE_APPLICATION_DESC Desc = {};
		App->GetDesc(&Desc);

		if (Desc.pName && AppName == Desc.pName)
		{
			ToRemove.Add(App); // hold the ref for the removal pass below
		}
		else
		{
			App->Release();
		}
	}

	int32 NumRemoved = 0;
	for (ID3DShaderCacheApplication* App : ToRemove)
	{
		HRESULT hr = Installer->RemoveApplication(App);
		App->Release();
		if (SUCCEEDED(hr))
		{
			++NumRemoved;
		}
		else
		{
			UE_LOG(LogASDCore, Warning, TEXT("Failed to remove registration for '%s': 0x%08X"), *AppName, hr);
		}
	}

	if (NumRemoved > 0)
	{
		UE_LOG(LogASDCore, Display, TEXT("Removed %d prior registration(s) for AppName '%s'"), NumRemoved, *AppName);
	}
	return NumRemoved;
}

bool FShaderCacheRegistration::RegisterApplicationForBoot(const FApplicationDesc& Desc,
                                                          const FString& PSDBDir)
{
	if (!Installer)
	{
		UE_LOG(LogASDCore, Error, TEXT("RegisterApplicationForBoot called on uninitialized registration"));
		return false;
	}

	if (Desc.AppName.IsEmpty())
	{
		UE_LOG(LogASDCore, Error, TEXT("RegisterApplicationForBoot: AppName is empty"));
		return false;
	}

	const FString ResolvedDir = PSDBDir.IsEmpty() ? GetDefaultPSDBDirectory() : PSDBDir;
	if (ResolvedDir.IsEmpty())
	{
		UE_LOG(LogASDCore, Warning, TEXT("RegisterApplicationForBoot: no PSDB directory available (HasProjectPersistentDownloadDir returned false?)"));
		return false;
	}

	// Find all .psdb files in the directory. Expected layout: flat -- <dir>/*.psdb. Nested
	// subdirectories are ignored. We assume every PSDB here is for the local adapter family
	// AND has a driver ABI compatible with the currently-installed driver -- the installer
	// (RunASD.py / BST / EGS) is responsible for that selection before files land here.
	// See the header doc-comment + pending/asd-pipeline.md "IPSDBArtifactSource" for the
	// selector design.
	TArray<FString> PSDBFiles;
	IFileManager::Get().FindFiles(PSDBFiles, *(ResolvedDir / TEXT("*.psdb")), /*Files*/ true, /*Directories*/ false);
	if (PSDBFiles.Num() == 0)
	{
		UE_LOG(LogASDCore, Display, TEXT("RegisterApplicationForBoot: no .psdb files in %s"), *ResolvedDir);
		return false;
	}

	// Detect local adapter family; same value applied to every entry.
	FLocalAdapterInfo LocalInfo;
	if (!GetLocalAdapter(Desc, LocalInfo))
	{
		UE_LOG(LogASDCore, Warning, TEXT("RegisterApplicationForBoot: failed to detect local adapter family; skipping registration"));
		return false;
	}

	TArray<FPSDBEntry> Entries;
	Entries.Reserve(PSDBFiles.Num());
	for (const FString& Filename : PSDBFiles)
	{
		FPSDBEntry Entry;
		Entry.AdapterFamily = LocalInfo.AdapterFamily;
		Entry.PSDBPath      = FPaths::ConvertRelativePathToFull(ResolvedDir / Filename);
		Entries.Add(MoveTemp(Entry));
	}

	// RegisterApplication below handles UnregisterAllByAppName for stale entries.
	if (!RegisterApplication(Desc))
	{
		return false;
	}

	// SODB path is empty: the boot path does not ship the SODB (only the PSDBs are needed for
	// the runtime to use precompiled state objects). Subject to runtime acceptance per the
	// integration design's open question -- if the COM API rejects empty SODB at integration
	// time, we will need to revisit (ship a placeholder, or have the installer drop a SODB).
	if (!RegisterComponent(TEXT("default"), FString(), Entries))
	{
		return false;
	}

	UE_LOG(LogASDCore, Display, TEXT("RegisterApplicationForBoot: registered %d PSDB(s) for '%s' from %s"),
		Entries.Num(), *Desc.AppName, *ResolvedDir);
	return true;
}

} // namespace ASDCore
