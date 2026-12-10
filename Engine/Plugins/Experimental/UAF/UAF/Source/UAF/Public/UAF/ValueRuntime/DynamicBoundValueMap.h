// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UAF/ValueRuntime/BoundValueMap.h"

#define UE_API UAF_API

namespace UE::UAF
{
	// Alternative to the typed TBoundValueMaps where the implementation uses the underlying USTRUCT for basic operations.
	class FDynamicBoundValueMap : public FBoundValueMap
	{
	public:
		// Begin FBoundValueMap
		[[nodiscard]] virtual UE_API FBoundValueMap* Duplicate(FReallocFun InReallocFun) const override;
		virtual UE_API void FillWithIdentity(bool bIsAdditive) override;
		virtual UE_API void CopyTo(FBoundValueMap& Other) const override;
		virtual void SetValueWithSetter(FAttributeSetIndex Index, const TFunctionRef<void(const UScriptStruct* ValueType, uint8* OutValuePtr)>& ValueSetter) override;
        virtual void GetValueWithGetter(FAttributeSetIndex Index, const TFunctionRef<void(const UScriptStruct* ValueType, const uint8* ValuePtr)>& ValueGetter) const override;
		// End FBoundValueMap

		static UE_API int32 CalculateAllocationSize(const FConstructArgs& Args);

	protected:
		UE_API FDynamicBoundValueMap(const FConstructArgs& Args);
		UE_API ~FDynamicBoundValueMap();

		// Begin FBoundValueMap
		virtual UE_API void SetValueImpl(FAttributeSetIndex Index, const void* ValuePtr) override;
		virtual UE_API void GetValueImpl(FAttributeSetIndex Index, void* OutValuePtr) const override;
		// End FBoundValueMap

		friend UE_API FDynamicBoundValueMap* MakeDynamicBoundValueMap(const FBoundValueMap::FConstructArgs& Args);
	};

	UAF_API FDynamicBoundValueMap* MakeDynamicBoundValueMap(const FBoundValueMap::FConstructArgs& Args);
}

#undef UE_API
