// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CompilerContext.h"

#include "ASDToolCommands.h"   // LogASDTool

namespace ASDTool
{

bool FCompilerContext::Initialize(
	const FString&                CompilerDllPath,
	const FString&                PluginDllPath,
	const FString&                AdapterFamilyName,
	uint64                        ABIVersion,
	const FString&                OutputPSDBPath,
	const D3D12_APPLICATION_DESC& AppDesc,
	FString&                      OutError)
{
	OutError.Reset();

	if (CompilerModule || Compiler)
	{
		OutError = TEXT("FCompilerContext::Initialize called twice on the same context.");
		return false;
	}

	CompilerModule = LoadLibrary(*CompilerDllPath);
	if (!CompilerModule)
	{
		OutError = FString::Printf(TEXT("LoadLibrary failed for: %ls"), *CompilerDllPath);
		Shutdown();
		return false;
	}

	CreateFactoryFunc = reinterpret_cast<PFN_D3D12_COMPILER_CREATE_FACTORY>(
		reinterpret_cast<void*>(GetProcAddress(CompilerModule, "D3D12CompilerCreateFactory")));
	if (!CreateFactoryFunc)
	{
		OutError = FString::Printf(TEXT("D3D12CompilerCreateFactory not exported from: %ls"), *CompilerDllPath);
		Shutdown();
		return false;
	}

	{
		const HRESULT Hr = CreateFactoryFunc(*PluginDllPath, IID_PPV_ARGS(&Factory));
		if (FAILED(Hr) || !Factory)
		{
			OutError = FString::Printf(TEXT("D3D12CompilerCreateFactory failed for plugin '%ls': 0x%08X"),
				*PluginDllPath, Hr);
			Shutdown();
			return false;
		}
	}

	UINT AdapterFamilyIndex = UINT_MAX;
	for (UINT i = 0; ; ++i)
	{
		D3D12_ADAPTER_FAMILY AdapterFamily = {};
		if (FAILED(Factory->EnumerateAdapterFamilies(i, &AdapterFamily)))
		{
			break;
		}
		if (FString(AdapterFamily.szAdapterFamily) == AdapterFamilyName)
		{
			AdapterFamilyIndex = i;
			break;
		}
	}
	if (AdapterFamilyIndex == UINT_MAX)
	{
		OutError = FString::Printf(TEXT("Adapter family '%ls' not found in plugin '%ls'"),
			*AdapterFamilyName, *PluginDllPath);
		Shutdown();
		return false;
	}

	D3D12_COMPILER_DATABASE_PATH DbPath = {};
	DbPath.Types = D3D12_COMPILER_VALUE_TYPE_FLAGS_OBJECT_CODE | D3D12_COMPILER_VALUE_TYPE_FLAGS_METADATA;
	DbPath.pPath = *OutputPSDBPath;

	D3D12_COMPILER_TARGET Target = {};
	Target.AdapterFamilyIndex = AdapterFamilyIndex;
	Target.ABIVersion         = ABIVersion;

	{
		const HRESULT Hr = Factory->CreateCompilerCacheSession(&DbPath, 1, &Target, &AppDesc, IID_PPV_ARGS(&Session));
		if (FAILED(Hr) || !Session)
		{
			OutError = FString::Printf(TEXT("CreateCompilerCacheSession failed: 0x%08X"), Hr);
			Shutdown();
			return false;
		}
	}

	{
		const HRESULT Hr = Factory->CreateCompiler(Session, IID_PPV_ARGS(&Compiler));
		if (FAILED(Hr) || !Compiler)
		{
			OutError = FString::Printf(TEXT("CreateCompiler failed: 0x%08X"), Hr);
			Shutdown();
			return false;
		}
	}

	return true;
}

void FCompilerContext::Shutdown()
{
	if (Compiler) { Compiler->Release(); Compiler = nullptr; }
	if (Session)  { Session->Release();  Session  = nullptr; }
	if (Factory)  { Factory->Release();  Factory  = nullptr; }
	if (CompilerModule)
	{
		FreeLibrary(CompilerModule);
		CompilerModule = nullptr;
	}
	CreateFactoryFunc = nullptr;
}

};
