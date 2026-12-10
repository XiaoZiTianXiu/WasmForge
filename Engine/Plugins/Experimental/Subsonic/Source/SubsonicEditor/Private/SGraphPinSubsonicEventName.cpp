// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SGraphPinSubsonicEventName.h"


namespace UE::Subsonic::Editor
{
	void SGraphPinSubsonicEventName::Construct(const FArguments& InArgs, UEdGraphPin* InGraphPinObj, TArray<TSharedPtr<FName>> InEventNames)
	{
		NameList = MoveTemp(InEventNames);
		SGraphPinNameList::Construct(SGraphPinNameList::FArguments(), InGraphPinObj, NameList);
	}
} // namespace UE::Subsonic::Editor
