// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Templates/UniquePtr.h"
#include "Delegates/Delegate.h"

// Forward declarations of D3D shader-cache COM interfaces. Full definitions in
// <d3dshadercacheregistration.h>; pulled in by ASDPSDBRegistration.cpp only.
struct ID3DShaderCacheInstallerFactory;
struct ID3DShaderCacheInstaller;
struct ID3DShaderCacheApplication;

namespace ASDCore
{

class FShaderCacheInstallerClient;

/** Mirrors the fields D3D_SHADER_CACHE_APPLICATION_DESC carries. */
struct FApplicationDesc
{
	FString AppName;
	FString ExeFilename;
	FString ExePath;
	FString EngineName;
	uint64  AppVersion    = 0;
	uint64  EngineVersion = 0;
};

/** Result of GetLocalAdapter. Carries everything the install-time selector needs to pick a PSDB
 *  compatible with the locally installed adapter + driver for a specific application identity:
 *  the adapter family the runtime will accept, and the ABI version range (inclusive) that the
 *  currently-installed driver supports for that app. Extend this struct rather than adding new
 *  query methods. */
struct FLocalAdapterInfo
{
	FString AdapterFamily;   // e.g. "AMD_NAVI31:gfx1100"
	uint64  MinABIVersion = 0;   // inclusive lower bound the runtime will accept for this app
	uint64  MaxABIVersion = 0;   // inclusive upper bound
};

/** One PSDB file mapped to one adapter family. PSDBPath must be uncompressed (.psdb). */
struct FPSDBEntry
{
	FString AdapterFamily;
	FString PSDBPath;
};

/** Fired when the D3D shader-cache runtime reports a driver update.
 *  THREADING: fires on a D3D runtime worker thread -- listeners run on that worker thread
 *  with no game-thread / render-thread marshalling. Listeners that touch RHI or UObject state
 *  must enqueue onto the appropriate thread themselves. */
DECLARE_MULTICAST_DELEGATE(FOnShaderCacheDriverUpdate);

class FShaderCacheRegistration
{
public:
	ASDCORE_API FShaderCacheRegistration();
	ASDCORE_API ~FShaderCacheRegistration();

	FShaderCacheRegistration(const FShaderCacheRegistration&) = delete;
	FShaderCacheRegistration& operator=(const FShaderCacheRegistration&) = delete;

	/** Initialize the shader-cache registration. Brings up COM (caller-owns-COM is detected via
	 *  RPC_E_CHANGED_MODE), loads the d3d12.dll installer factory, creates the installer COM
	 *  object. No DXGI / adapter work is performed here -- the installer alone is enough for
	 *  every registration + query method below. Idempotent: second call returns true with a
	 *  warning. */
	ASDCORE_API bool Initialize(const FString& InstallerName);

	ASDCORE_API bool IsInitialized() const;

	ASDCORE_API void Shutdown();

	ASDCORE_API bool RegisterApplication(const FApplicationDesc& Desc);

	ASDCORE_API bool RegisterComponent(const FString& ComponentName,
	                       const FString& SODBPath,
	                       const TArray<FPSDBEntry>& Entries);

	/** Returns false if no precompile targets are reported (no D3D12 adapter / no installer). */
	ASDCORE_API bool GetLocalAdapter(const FApplicationDesc& Desc, FLocalAdapterInfo& Out);

	/** Remove all registrations whose AppName matches. Returns the number removed. Used by
	 *  boot paths to clean up prior installs at different exe paths. */
	ASDCORE_API int32 UnregisterAllByAppName(const FString& AppName);

	/** Boot-path entry point. Unregisters prior entries with this AppName, then registers Desc
	 *  + a "default" component covering every *.psdb in PSDBDir (defaults to GetDefaultPSDBDirectory()).
	 *  Every PSDB is tagged with the local adapter family.
	 *
	 *  CONTRACT: PSDBDir is a flat directory of <name>.psdb files. The caller (installer:
	 *  RunASD.py local dev, BST in Editor, EGS in shipped builds) is responsible for selecting
	 *  which PSDBs to place here -- specifically, only PSDBs matching the local adapter family
	 *  AND with a driver ABI compatible with the currently-installed driver (see
	 *  QueryPrecompileTargets / GetPrecompileTargets for the [MinABI, MaxABI] range). This
	 *  function does NOT filter; it registers everything it finds. Producer-side artifact
	 *  layouts (e.g. ASDTool's <SafeFamily>/abi_<N>/ tree) must be flattened by the installer
	 *  before this is called. See pending/asd-pipeline.md "IPSDBArtifactSource" for the
	 *  cross-host selector that will own this filtering. */
	ASDCORE_API bool RegisterApplicationForBoot(const FApplicationDesc& Desc,
	                                const FString& PSDBDir = FString());

	// Diagnostics (ASDTool CLI; not needed by BST / app-boot).
	ASDCORE_API bool QueryPrecompileTargets(const FApplicationDesc& Desc);
	ASDCORE_API bool ListRegistrations();
	ASDCORE_API bool ClearAll();

	/** Fired on a D3D runtime worker thread when the installed driver changes. See THREADING note above. */
	FOnShaderCacheDriverUpdate OnDriverUpdate;

private:
	friend class FShaderCacheInstallerClient;

	ID3DShaderCacheInstallerFactory* Factory         = nullptr;
	ID3DShaderCacheInstaller*        Installer       = nullptr;
	ID3DShaderCacheApplication*      Application     = nullptr;
	bool                             bCOMInitialized = false;

	// Built internally during Initialize. Destroyed in Shutdown() AFTER Installer is released,
	// since the installer holds a raw pointer to the client.
	TUniquePtr<FShaderCacheInstallerClient> OwnedClient;
};

} // namespace ASDCore
