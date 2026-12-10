// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UObject/GCObject.h"

template <typename ObjectType = UObject, typename = typename TEnableIf<TIsDerivedFrom<ObjectType, UObject>::Value>::Type>
class FGLTFObjectArrayScopeGuard : public FGCObject, public TArray<TObjectPtr<ObjectType>>
{
public:

	FGLTFObjectArrayScopeGuard()
	{
	}

	using TArray<TObjectPtr<ObjectType>>::TArray;

	/** Non-copyable */
	FGLTFObjectArrayScopeGuard(const FGLTFObjectArrayScopeGuard&) = delete;
	FGLTFObjectArrayScopeGuard& operator=(const FGLTFObjectArrayScopeGuard&) = delete;

	virtual void AddReferencedObjects(FReferenceCollector& Collector) override
	{
		Collector.AddReferencedObjects<ObjectType>(*this);
	}

	virtual FString GetReferencerName() const override
	{
		return TEXT("FGLTFObjectArrayScopeGuard");
	}
};
