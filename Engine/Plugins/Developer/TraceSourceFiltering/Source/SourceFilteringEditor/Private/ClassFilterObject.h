// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/Class.h"

class FClassFilterObject : public TSharedFromThis<FClassFilterObject>
{
public:
	FClassFilterObject(UClass* InClass, bool bDerivedClasses) : Class(InClass), bIncludeDerived(bDerivedClasses){}

	const FText GetDisplayText() const 
	{
		return FText::FromString(
			FString::Printf(TEXT("%s%s"),
				bIncludeDerived ? TEXT("Is Child Of ") : TEXT("Is a "),
				*Class->GetName()
			)
		);
	}

	UClass* GetClass() const { return Class; }

	bool IncludesDerivedClasses() const { return bIncludeDerived; }
protected:
	UClass* Class;
	bool bIncludeDerived;
};
