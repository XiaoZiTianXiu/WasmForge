// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ASDD3D12Utils.h"   // pulls d3d12.h, d3dx12.h, d3d12compiler.h, etc.
#include "Containers/UnrealString.h"

namespace ASDTool
{

// FCompilerContext -- self-contained holder for the in-process IHV compile pipeline
// (D3D12StateObjectCompiler.dll + factory + session + ID3D12Compiler). RAII; Initialize()
// is single-shot. Used by compilepsdbworker (one per worker process) and compilepso.

class FCompilerContext
{
public:
	FCompilerContext() = default;
	~FCompilerContext() { Shutdown(); }

	FCompilerContext(const FCompilerContext&)            = delete;
	FCompilerContext& operator=(const FCompilerContext&) = delete;

	/** Load the compiler DLL, bind to the plugin, target (Family, ABI), open a session
	 *  writing to OutputPSDBPath. On failure, all partial resources are released and
	 *  OutError is populated. AdapterFamilyName matches EnumerateAdapterFamilies output. */
	bool Initialize(
		const FString&                CompilerDllPath,
		const FString&                PluginDllPath,
		const FString&                AdapterFamilyName,
		uint64                        ABIVersion,
		const FString&                OutputPSDBPath,
		const D3D12_APPLICATION_DESC& AppDesc,
		FString&                      OutError);

	/** Release in reverse order. Idempotent; safe to call multiple times. */
	void Shutdown();

	bool IsValid() const { return Compiler != nullptr; }

	// Public for the hot loop -- callers pass Compiler->CompilePipelineState() directly.
	ID3D12Compiler* Compiler = nullptr;

private:
	HMODULE                           CompilerModule    = nullptr;
	PFN_D3D12_COMPILER_CREATE_FACTORY CreateFactoryFunc = nullptr;
	ID3D12CompilerFactory*            Factory           = nullptr;
	ID3D12CompilerCacheSession*       Session           = nullptr;
};

};
