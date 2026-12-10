// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/ValueRuntime/ValueRuntimeRegistry.h"

#include "Algo/BinarySearch.h"
#include "Async/SharedLock.h"
#include "Async/UniqueLock.h"
#include "UAF/ValueRuntime/DynamicBoundValueMap.h"
#include "UAF/ValueRuntime/DynamicUnboundValueMap.h"

namespace UE::UAF
{
	namespace Private
	{
		static FValueRuntimeRegistry* GValueRuntimeRegistry = nullptr;
	}

	void FValueRuntimeRegistry::Init()
	{
		if (Private::GValueRuntimeRegistry == nullptr)
		{
			Private::GValueRuntimeRegistry = new FValueRuntimeRegistry();
		}
	}

	void FValueRuntimeRegistry::Destroy()
	{
		if (Private::GValueRuntimeRegistry != nullptr)
		{
			delete Private::GValueRuntimeRegistry;
			Private::GValueRuntimeRegistry = nullptr;
		}
	}

	FValueRuntimeRegistry& FValueRuntimeRegistry::Get()
	{
		checkf(Private::GValueRuntimeRegistry != nullptr, TEXT("Attribute Runtime Registry is not instanced. It is only valid to access this while the UAF module is loaded."));
		return *Private::GValueRuntimeRegistry;
	}

	FValueRuntimeRegistry::FValueRuntimeRegistry() = default;

	FBoundValueMap* FValueRuntimeRegistry::ConstructBoundValueMap(const FBoundValueMap::FConstructArgs& Args) const
	{
		{
			UE::TSharedLock Lock(BoundValueMapInitializerLock);
			if (const BoundValueMapConstructorFun* ConstructorFun = BoundValueMapInitializers.Find(Args.ValueType))
			{
				return (*ConstructorFun)(Args);
			}
		}

		// Value type has not been registered
		return MakeDynamicBoundValueMap(Args);
	}

	FUnboundValueMap* FValueRuntimeRegistry::ConstructUnboundValueMap(UScriptStruct* ValueType, FReallocFun ReallocFun) const
	{
		{
			UE::TSharedLock Lock(UnboundValueMapInitializerLock);
			if (const UnboundValueMapConstructorFun* ConstructorFun = UnboundValueMapInitializers.Find(ValueType))
			{
				return (*ConstructorFun)(ReallocFun);
			}
		}

		// Value type has not been registered
		return MakeDynamicUnboundValueMap(ValueType, ReallocFun);
	}

	FValueTransformerMapPtr FValueRuntimeRegistry::GetTransformerMap() const
	{
		UE::TSharedLock Lock(TransformerMapLock);
		return TransformerMap;
	}

	void FValueRuntimeRegistry::RegisterBoundValueMapInitializer(UScriptStruct* ValueType, BoundValueMapConstructorFun Initializer)
	{
		UE::TUniqueLock Lock(BoundValueMapInitializerLock);
		BoundValueMapInitializers.Add(ValueType, Initializer);
	}

	void FValueRuntimeRegistry::RegisterUnboundValueMapInitializer(UScriptStruct* ValueType, UnboundValueMapConstructorFun Initializer)
	{
		UE::TUniqueLock Lock(UnboundValueMapInitializerLock);
		UnboundValueMapInitializers.Add(ValueType, Initializer);
	}

	bool FValueRuntimeRegistry::RegisterBouneValueMapTransformer(FName TransformerName, UScriptStruct* ValueType, FRawTransformerFunc TransformerFunc)
	{
		UE::TUniqueLock Lock(TransformerMapLock);

		// If someone is already holding a reference to our named operators, we cannot mutate
		// When this occurs, we make a copy and swap it, keeping the old one alive until it is no longer needed
		FValueTransformerMapPtr MutableTransformerMap = TransformerMap;
		if (!MutableTransformerMap || MutableTransformerMap.GetSharedReferenceCount() != 2)
		{
			MutableTransformerMap = MakeShared<typename FValueTransformerMapPtr::ElementType>();
		}

		const uint32 TransformerNameHash = GetTypeHash(TransformerName);
		FValueTransformerList* TransformerList = MutableTransformerMap->FindByHash(TransformerNameHash, TransformerName);
		if (TransformerList == nullptr)
		{
			TransformerList = &MutableTransformerMap->AddByHash(TransformerNameHash, TransformerName, FValueTransformerList(TransformerName));
		}

		if (!TransformerList->AddBoundValueMapTransformer(ValueType, TransformerFunc))
		{
			// We failed to add this transformer
			return false;
		}

		if (TransformerMap != MutableTransformerMap)
		{
			TransformerMap = MutableTransformerMap;
		}

		return true;
	}

	bool FValueRuntimeRegistry::RegisterUnboundValueMapTransformer(FName TransformerName, UScriptStruct* ValueType, FRawTransformerFunc TransformerFunc)
	{
		UE::TUniqueLock Lock(TransformerMapLock);

		// If someone is already holding a reference to our named operators, we cannot mutate
		// When this occurs, we make a copy and swap it, keeping the old one alive until it is no longer needed
		FValueTransformerMapPtr MutableTransformerMap = TransformerMap;
		if (!MutableTransformerMap || MutableTransformerMap.GetSharedReferenceCount() != 2)
		{
			MutableTransformerMap = MakeShared<typename FValueTransformerMapPtr::ElementType>();
		}

		const uint32 TransformerNameHash = GetTypeHash(TransformerName);
		FValueTransformerList* TransformerList = MutableTransformerMap->FindByHash(TransformerNameHash, TransformerName);
		if (TransformerList == nullptr)
		{
			TransformerList = &MutableTransformerMap->AddByHash(TransformerNameHash, TransformerName, FValueTransformerList(TransformerName));
		}

		if (!TransformerList->AddUnboundValueMapTransformer(ValueType, TransformerFunc))
		{
			// We failed to add this transformer
			return false;
		}

		if (TransformerMap != MutableTransformerMap)
		{
			TransformerMap = MutableTransformerMap;
		}

		return true;
	}

#if WITH_EDITOR

	TArray<const UScriptStruct*> FValueRuntimeRegistry::GetBoundValueMapTypes() const
	{
		UE::TSharedLock Lock(BoundValueMapInitializerLock);

		TArray<const UScriptStruct*> BoundTypes;
		BoundTypes.Reserve(BoundValueMapInitializers.Num());
		
		for (const TTuple<UScriptStruct*, BoundValueMapConstructorFun>& BoundInitializer : BoundValueMapInitializers)
		{
			BoundTypes.Add(BoundInitializer.Key);
		}
		
		return BoundTypes;
	}

	TArray<const UScriptStruct*> FValueRuntimeRegistry::GetUnboundValueMapTypes() const
	{
		UE::TSharedLock Lock(UnboundValueMapInitializerLock);

		TArray<const UScriptStruct*> UnboundTypes;
		UnboundTypes.Reserve(UnboundValueMapInitializers.Num());
		
		for (const TTuple<UScriptStruct*, UnboundValueMapConstructorFun>& UnboundInitializer : UnboundValueMapInitializers)
		{
			UnboundTypes.Add(UnboundInitializer.Key);
		}
		
		return UnboundTypes;
	}
	
#endif // WITH_EDITOR

}