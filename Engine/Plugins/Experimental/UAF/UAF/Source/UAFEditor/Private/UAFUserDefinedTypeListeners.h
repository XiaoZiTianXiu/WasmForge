// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Kismet2/EnumEditorUtils.h"

class UUserDefinedEnum;
class UUserDefinedStruct;

namespace UE::UAF::Editor
{

class FUAFUserDefinedTypeChangeHelper
{
public:
	static void HandlePostChange(const UObject* ChangedTypeObject);
};

/** Drives UAF-asset-level reactions to UDS changes after engine RigVM has settled. */
class FUAFUserDefinedStructListener
{
public:
	FUAFUserDefinedStructListener();
	~FUAFUserDefinedStructListener();

private:
	void OnPostUserDefinedStructChanged(const UUserDefinedStruct* Changed);

	FDelegateHandle OnPostUserDefinedStructChangedHandle;
};

/** Drives UAF-asset-level reactions to UDE changes. */
class FUAFUserDefinedEnumListener : public FEnumEditorUtils::INotifyOnEnumChanged
{
public:
	virtual void PreChange(const UUserDefinedEnum* Changed, FEnumEditorUtils::EEnumEditorChangeInfo ChangedType) override {}
	virtual void PostChange(const UUserDefinedEnum* Changed, FEnumEditorUtils::EEnumEditorChangeInfo ChangedType) override;
};

}
