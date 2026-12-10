// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Misc/MemStack.h"
#include "Templates/UnrealTypeTraits.h"
#include "UObject/Class.h"

namespace UE
{
	namespace Anim
	{
		/** Value memory for TWrappedAttribute: mem-stack values are released with their mark; the heap flavour only remains for the deprecated FWrappedAttribute */
		template<typename InAllocator>
		struct TWrappedAttributeMemory
		{
			static_assert(sizeof(InAllocator) == 0, "TWrappedAttribute supports mem-stack allocators; use FInstancedStruct for heap-owned attribute values");
		};

		template<>
		struct TWrappedAttributeMemory<FDefaultAllocator>
		{
			static void* Allocate(SIZE_T Size, uint32 Alignment) { return FMemory::Malloc(Size, Alignment); }
			static void Free(void* Memory) { FMemory::Free(Memory); }
		};

		template<uint32 StackAlignment>
		struct TWrappedAttributeMemory<TMemStackAllocator<StackAlignment>>
		{
			static void* Allocate(SIZE_T Size, uint32 Alignment) { return FMemStack::Get().Alloc(Size, FMath::Max(Alignment, StackAlignment)); }
			static void Free(void* Memory) {}
		};

		/** Wraps a mem-stack allocated attribute value for the duration of an evaluation; owns the value, so copies are deep and heap-allocating attribute types are destroyed. Values that outlive an evaluation belong in an FInstancedStruct */
		template<typename InAllocator>
		struct TWrappedAttribute
		{
			TWrappedAttribute() {}

			/** Construct with allocates memory buffer according to type size*/
			TWrappedAttribute(const UScriptStruct* InStruct)
			{
				Allocate(InStruct);
			}

			TWrappedAttribute(const TWrappedAttribute& Other)
			{
				CopyValueFrom(Other);
			}

			TWrappedAttribute(TWrappedAttribute&& Other)
				: StructMemory(Other.StructMemory), StructType(Other.StructType)
			{
				Other.StructMemory = nullptr;
				Other.StructType = nullptr;
			}

			TWrappedAttribute& operator=(const TWrappedAttribute& Other)
			{
				if (this != &Other)
				{
					DestroyValue();
					CopyValueFrom(Other);
				}
				return *this;
			}

			TWrappedAttribute& operator=(TWrappedAttribute&& Other)
			{
				if (this != &Other)
				{
					DestroyValue();
					StructMemory = Other.StructMemory;
					StructType = Other.StructType;
					Other.StructMemory = nullptr;
					Other.StructType = nullptr;
				}
				return *this;
			}

			~TWrappedAttribute()
			{
				DestroyValue();
			}

			/** Returns typed ptr to memory */
			template <typename Type>
			inline typename TEnableIf<TIsFundamentalType<Type>::Value, Type*>::Type GetPtr()
			{
				return (Type*)StructMemory;
			}

			template <typename Type>
			inline typename TEnableIf<!TIsFundamentalType<Type>::Value, Type*>::Type GetPtr()
			{
				const UScriptStruct* ScriptStruct = Type::StaticStruct();
				check(ScriptStruct && ScriptStruct->GetStructureSize() == GetStructureSize());
				return (Type*)StructMemory;
			}

			template<typename Type>
			inline Type& GetRef() { return *GetPtr<Type>(); }

			/** Returns typed const ptr to memory */
			template <typename Type>
			inline typename TEnableIf<TIsFundamentalType<Type>::Value, const Type*>::Type GetPtr() const
			{
				return (const Type*)StructMemory;
			}

			template <typename Type>
			inline typename TEnableIf<!TIsFundamentalType<Type>::Value, const Type*>::Type GetPtr() const
			{
				const UScriptStruct* ScriptStruct = Type::StaticStruct();
				check(ScriptStruct && ScriptStruct->GetStructureSize() == GetStructureSize());
				return (const Type*)StructMemory;
			}

			/** Returns typed const reference to memory */
			template<typename Type>
			inline const Type& GetRef() const { return *GetPtr<Type>(); }

			/** Allocated memory buffer according to type size */
			template<typename AttributeType>
			inline void Allocate()
			{
				Allocate(AttributeType::StaticStruct());
			}

			/** Allocated memory buffer according to type size */
			inline void Allocate(const UScriptStruct* InStruct)
			{
				check(InStruct);
				if (InStruct)
				{
					DestroyValue();

					const int32 StructureSize = InStruct->GetStructureSize();
					ensure(StructureSize > 0);

					StructMemory = static_cast<uint8*>(TWrappedAttributeMemory<InAllocator>::Allocate(StructureSize, InStruct->GetMinAlignment()));
					InStruct->InitializeStruct(StructMemory);
					StructType = InStruct;
				}
			}
		protected:
			int32 GetStructureSize() const
			{
				return StructType ? StructType->GetStructureSize() : 0;
			}

			void CopyValueFrom(const TWrappedAttribute& Other)
			{
				if (Other.StructType)
				{
					Allocate(Other.StructType);
					StructType->CopyScriptStruct(StructMemory, Other.StructMemory);
				}
			}

			void DestroyValue()
			{
				if (StructType)
				{
					// Same teardown guard as FInstancedStruct: the type may already be gone when a value is destroyed during shutdown
					if (!StructType->HasAnyFlags(RF_BeginDestroyed | RF_FinishDestroyed | RF_MirroredGarbage))
					{
						StructType->DestroyStruct(StructMemory);
					}
					TWrappedAttributeMemory<InAllocator>::Free(StructMemory);
					StructMemory = nullptr;
					StructType = nullptr;
				}
			}

			/** Value memory, sized and aligned for StructType; kept to two pointers since curves hold one wrapper per key */
			uint8* StructMemory = nullptr;
			/** Type the memory was initialized as; the wrapper owns that value until it is destroyed or replaced */
			const UScriptStruct* StructType = nullptr;
		};
	}
}
