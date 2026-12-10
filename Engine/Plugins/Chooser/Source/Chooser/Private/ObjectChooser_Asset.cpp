// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ObjectChooser_Asset.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ObjectChooser_Asset)

UObject* FAssetChooser::ChooseObject(FChooserEvaluationContext& Context) const
{
	return Asset;
}

FObjectChooserBase::EIteratorStatus FAssetChooser::IterateObjects(FChooserEvaluationContext& Context, FObjectChooserIteratorCallback Callback) const
{
	return Callback.Execute(Asset);
}

void FSoftAssetChooser::ChooseObject(FChooserEvaluationContext& Context, TSoftObjectPtr<UObject>& Result) const
{
	Result = Asset.ToSoftObjectPath();
}

UObject* FSoftAssetChooser::ChooseObject(FChooserEvaluationContext& Context) const
{
	return Asset.Get();
}

FObjectChooserBase::EIteratorStatus FSoftAssetChooser::IterateObjects(FChooserEvaluationContext& Context, FObjectChooserIteratorCallback Callback) const
{
	return Callback.Execute(Asset.LoadSynchronous());
}
