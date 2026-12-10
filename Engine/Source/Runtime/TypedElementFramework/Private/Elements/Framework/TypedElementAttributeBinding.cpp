// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Elements/Framework/TypedElementAttributeBinding.h"

#include "DataStorage/Features.h"

namespace UE::Editor::DataStorage
{
	FAttributeBinder::FAttributeBinder(RowHandle InTargetRow)
		: FAttributeBinder(InTargetRow, GetMutableDataStorageFeature<ICoreProvider>(StorageFeatureName))
	{
	}

	FAttributeBinder::FAttributeBinder(
		RowHandle InTargetRow, ICoreProvider* InDataStorage)
		: TargetRow(InTargetRow)
		, DataStorage(InDataStorage)
	{
		ensureMsgf(DataStorage, TEXT("The Editor Data Storage plugin needs to be enabled to use attribute bindings."));
	}

	FTextAttributeFormatted FAttributeBinder::BindTextFormat(FTextFormat Format) const
	{
		return FTextAttributeFormatted(MoveTemp(Format), TargetRow, DataStorage);
	}
} // namespace UE::Editor::DataStorage
