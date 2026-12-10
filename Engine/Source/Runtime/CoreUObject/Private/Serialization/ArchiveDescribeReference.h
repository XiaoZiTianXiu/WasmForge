// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Serialization/ArchiveUObject.h"

/** Helper archive class to describe a reference **/
class FArchiveDescribeReference : public FArchiveUObject
{
public:
	/**
	 * Constructor
	 *
	 * @param	Src		the object to serialize which may contain a references
	 */
	FArchiveDescribeReference(UObject* Src, UObject* InTarget, FOutputDevice& InOutput);
	virtual FString GetArchiveName() const { return TEXT("FArchiveFindAllRefs"); }

	UObject*		Source;
	UObject*		Target;
	FOutputDevice&	Output;
private:
	/** Serialize a reference **/
	FArchive& operator<<( class UObject*& Obj );
};
