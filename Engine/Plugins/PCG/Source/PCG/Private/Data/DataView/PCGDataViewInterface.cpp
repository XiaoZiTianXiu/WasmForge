// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Data/DataView/PCGDataViewInterface.h"

#include "Misc/FileHelper.h"

#define LOCTEXT_NAMESPACE "PCGDataViewInterface"

TValueOrError<void, FText> UPCGDataViewConverterBase::SerializeToFile(const FPCGDataView& InDataView, const FInstancedStruct& Parameters, const FString& FilePath) const
{
	TValueOrError<FString, FText> Result = SerializeToString(InDataView, Parameters);

	if (Result.HasError())
	{
		return MakeError(Result.StealError());
	}

	if (!FFileHelper::SaveStringToFile(Result.GetValue(), *FilePath))
	{
		FText ErrorText = FText::Format(LOCTEXT("InvalidFilePath", "Could not create a valid file with path: {0}"), FText::FromStringView(FilePath));
		return MakeError(MoveTemp(ErrorText));
	}

	return MakeValue();
}

#undef LOCTEXT_NAMESPACE
