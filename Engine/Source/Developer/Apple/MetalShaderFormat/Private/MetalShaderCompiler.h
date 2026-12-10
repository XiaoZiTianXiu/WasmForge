// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "Misc/SecureHash.h"
#include "ShaderCompilerCommon.h"
#include "MetalBackend.h"
#include "MetalShaderResources.h"

#include <string>

struct FMetalShaderBytecodeJob
{
	FName ShaderFormat;
    FString Defines;
	FString TmpFolder;
	FString InputFile;
	FString InputPCHFile;
	FString OutputFile;
	FString OutputObjectFile;
	FString CompilerVersion;
	FString MinOSVersion;
	FString PreserveInvariance;
	FString DebugInfo;
	FString MathMode;
	FString Standard;
	FString IncludeDir;
	FString ModuleCacheDirectory;
	uint32 SourceCRCLen;
	uint32 SourceCRC;
	bool bUseNativeShaderLibrary;
	bool bCompileAsPCH;
	bool bOptimizeForSize;
	bool bStripIndividualMetalLibs;
	
	FString Message;
	FString Results;
	FString Errors;
	int32 ReturnCode;
};

struct FMetalShaderPreprocessed
{
	FString NativePath;
	TArray<uint8> OutputFile;
	TArray<uint8> ObjectFile;
	
	friend FArchive& operator<<( FArchive& Ar, FMetalShaderPreprocessed& Info )
	{
		Ar << Info.NativePath << Info.OutputFile << Info.ObjectFile;
		return Ar;
	}
};

struct FMetalShaderOutputMetaData
{
	uint32 InvariantBuffers = 0;
	uint32 TypedBuffers = 0;
	uint32 TypedUAVs = 0;
	uint32 ConstantBuffers = 0;
};

// Replace the special texture "gl_LastFragData" to a native subpass fetch operation. Returns true if the input source has been modified.
bool PatchSpecialTextureInHlslSource(FAnsiString& SourceData, uint32* OutSubpassInputsDim, uint32 SubpassInputDimCount);

namespace CrossCompiler { class FShaderConductorContext; }
namespace spv_reflect { class ShaderModule; }
struct FSpirvReflectBindings;

struct FMetalSpecConstContext
{
	// SPIRV path (pointers into caller-owned objects)
	CrossCompiler::FShaderConductorContext* CompilerContext = nullptr;
	spv_reflect::ShaderModule* Reflection = nullptr;
	const FSpirvReflectBindings* UnspecializedBindings = nullptr;

	// MSC path (owns its data)
	FSpecializationConstantData MSCData;
	TMap<FString, TArray<uint32>> MSCNameExclusions;
};

struct FBuildMetalShaderOutputParams
{
	const FShaderParameterParser& ShaderParameterParser;
	const ANSICHAR* InShaderSource;
	uint32 SourceLen;
	uint32 SourceCRCLen;
	uint32 SourceCRC;
	uint32 Version;
	const TCHAR* Standard;
	const TCHAR* MinOSVersion;
	TArray<FShaderCompilerError>& OutErrors;
	uint32 TypedBuffers;
	uint32 InvariantBuffers;
	uint32 TypedUAVs;
	uint32 ConstantBuffers;
	bool bAllowFastIntrinsics;
	uint32 NumCBVs;
	uint32 OutputSizeVS;
	uint32 MaxInputPrimitivesPerMeshThreadgroupGS;
	bool bUsesDiscard;
	const char* ShaderReflectionJSON;
	FMetalShaderBytecode CompiledShaderBytecode;
	FMetalBindlessShaderInfo* ShaderInfo;
	FMetalSpecConstContext* SpecConstContext;
};

void BuildMetalShaderOutput(
	FShaderCompilerOutput& ShaderOutput,
	const FShaderCompilerInput& ShaderInput,
	const FBuildMetalShaderOutputParams& Params
);
