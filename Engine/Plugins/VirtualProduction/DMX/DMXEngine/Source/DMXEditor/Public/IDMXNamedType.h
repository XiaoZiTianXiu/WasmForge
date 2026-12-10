// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Templates/SharedPointer.h"


/** Interface for objects that want to define a unique name across a set of objects */
class IDMXNamedType
	: public TSharedFromThis<IDMXNamedType>
{

public:
	virtual ~IDMXNamedType() {}

	/** Returns the name */
	virtual void GetName(FString& OutUniqueName) const = 0;

	/** Returns if the name is unique */
	virtual bool IsNameUnique(const FString& TestedName) const = 0;

	/** Sets the name, matching desired name as closely as possible */
	virtual void SetName(const FString& InDesiredName, FString& OutUniqueName) = 0;
};
