// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "NNERuntimeLiteRT.h"

#if WITH_NNE_RUNTIME_LITERT

#include "NNEModelData.h"
#include "NNERuntimeLiteRTLog.h"
#include "NNERuntimeLiteRTModel.h"
#include "NNERuntimeLiteRTModelData.h"

void UNNERuntimeLiteRT::Init(TSharedRef<UE::NNERuntimeLiteRT::Private::FLiteRTEnv> InEnvironment)
{
	Environment = InEnvironment;
}

FString UNNERuntimeLiteRT::GetRuntimeName() const
{
	return TEXT("NNERuntimeLiteRT");
}

UNNERuntimeLiteRT::ECanCreateModelDataStatus UNNERuntimeLiteRT::CanCreateModelData(const FString& FileType, TConstArrayView64<uint8> FileData, const TMap<FString, TConstArrayView64<uint8>>& AdditionalFileData, const FGuid& FileId, const ITargetPlatform* TargetPlatform) const
{
	return (!FileData.IsEmpty() && FileType.Compare(TEXT("tflite"), ESearchCase::IgnoreCase) == 0)
		? ECanCreateModelDataStatus::Ok
		: ECanCreateModelDataStatus::FailFileIdNotSupported;
}

TSharedPtr<UE::NNE::FSharedModelData> UNNERuntimeLiteRT::CreateModelData(const FString& FileType, TConstArrayView64<uint8> FileData, const TMap<FString, TConstArrayView64<uint8>>& AdditionalFileData, const FGuid& FileId, const ITargetPlatform* TargetPlatform)
{
#if WITH_EDITOR
	if (CanCreateModelData(FileType, FileData, AdditionalFileData, FileId, TargetPlatform) != ECanCreateModelDataStatus::Ok)
	{
		UE_LOGF(LogNNERuntimeLiteRT, Error, "Cannot create the model data with id %ls (Filetype: %ls)", *FileId.ToString(EGuidFormats::Digits).ToLower(), *FileType);
		return {};
	}

	UE::NNERuntimeLiteRT::Private::FModelData ModelData;
	ModelData.FileData = FileData;

	TArray64<uint8> SerializedBytes;
	if (!ModelData.Store(SerializedBytes))
	{
		UE_LOGF(LogNNERuntimeLiteRT, Error, "Failed to serialize LiteRT model data for id %ls", *FileId.ToString(EGuidFormats::Digits).ToLower());
		return {};
	}

	return MakeShared<UE::NNE::FSharedModelData>(MakeSharedBufferFromArray(MoveTemp(SerializedBytes)), 0);
#else
	return {};
#endif
}

FString UNNERuntimeLiteRT::GetModelDataIdentifier(const FString& FileType, TConstArrayView64<uint8> FileData, const TMap<FString, TConstArrayView64<uint8>>& AdditionalFileData, const FGuid& FileId, const ITargetPlatform* TargetPlatform) const
{
	return FString::Printf(TEXT("NNERuntimeLiteRT-0x%08X-%d"), UE::NNERuntimeLiteRT::Private::FModelData::FormatMagic, UE::NNERuntimeLiteRT::Private::FModelData::FormatVersion);
}

UNNERuntimeLiteRT::ECanCreateModelCPUStatus UNNERuntimeLiteRT::CanCreateModelCPU(const TObjectPtr<UNNEModelData> ModelData) const
{
	check(ModelData != nullptr);

	const TSharedPtr<UE::NNE::FSharedModelData> SharedData = ModelData->GetModelData(GetRuntimeName());
	if (!SharedData.IsValid())
	{
		return ECanCreateModelCPUStatus::Fail;
	}

	return UE::NNERuntimeLiteRT::Private::FModelData::IsCompatible(SharedData->GetView())
		? ECanCreateModelCPUStatus::Ok
		: ECanCreateModelCPUStatus::Fail;
}

TSharedPtr<UE::NNE::IModelCPU> UNNERuntimeLiteRT::CreateModelCPU(const TObjectPtr<UNNEModelData> ModelData)
{
	check(ModelData != nullptr);

	// Defensive: module init guarantees this, but the check survives future refactors.
	if (!Environment.IsValid())
	{
		UE_LOGF(LogNNERuntimeLiteRT, Error, "LiteRT environment is not initialized; cannot create CPU model.");
		return {};
	}

	// Single lookup: inline validation avoids CanCreateModelCPU's extra fetch.
	const TSharedPtr<UE::NNE::FSharedModelData> SharedData = ModelData->GetModelData(GetRuntimeName());
	if (!SharedData.IsValid() ||
		!UE::NNERuntimeLiteRT::Private::FModelData::IsCompatible(SharedData->GetView()))
	{
		UE_LOGF(LogNNERuntimeLiteRT, Error, "Cannot create a CPU model from the model data with id %ls", *ModelData->GetFileId().ToString(EGuidFormats::Digits));
		return {};
	}

	return UE::NNERuntimeLiteRT::Private::FModelCpu::Make(Environment.ToSharedRef(), SharedData.ToSharedRef());
}

#endif // WITH_NNE_RUNTIME_LITERT
