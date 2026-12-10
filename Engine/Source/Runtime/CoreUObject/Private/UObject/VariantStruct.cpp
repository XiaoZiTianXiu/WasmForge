// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UObject/VariantStruct.h"

#include "Math/Box.h"
#include "Math/BoxSphereBounds.h"
#include "Math/Color.h"
#include "Math/IntPoint.h"
#include "Math/IntRect.h"
#include "Math/IntVector.h"
#include "Math/Matrix.h"
#include "Math/Plane.h"
#include "Math/Quat.h"
#include "Math/Rotator.h"
#include "Math/Transform.h"
#include "Math/TwoVectors.h"
#include "Math/Vector.h"
#include "Math/Vector2D.h"
#include "Math/Vector4.h"
#include "Misc/DateTime.h"
#include "Misc/Guid.h"
#include "Misc/Timespan.h"
#include "UObject/Class.h"
#include "UObject/TopLevelAssetPath.h"
#include "UObject/UObjectGlobals.h"

namespace UE::Variant
{
	namespace Private
	{
		/** A core struct that FVariant can hold, and how to move it in and out of the variant's serialized value. */
		struct FStructType
		{
			EVariantTypes VariantType;
			const TCHAR* StructName;
			void (*ReadFromVariant)(const FVariant& InVariant, void* OutStruct);
			void (*WriteToVariant)(const void* InStruct, FVariant& OutVariant);
		};

		template <typename T>
		void ReadStruct(const FVariant& InVariant, void* OutStruct)
		{
			*static_cast<T*>(OutStruct) = InVariant.GetValue<T>();
		}

		template <typename T>
		void WriteStruct(const void* InStruct, FVariant& OutVariant)
		{
			// A new FVariant: assigning in place keeps the old serialized bytes past the new value's end
			OutVariant = FVariant(*static_cast<const T*>(InStruct));
		}

		#define UE_VARIANT_STRUCT_TYPE(VariantType, Type, StructName) { EVariantTypes::VariantType, TEXT(StructName), &ReadStruct<Type>, &WriteStruct<Type> }

		// FRandomStream has a variant type but no archive serializer, so no variant can hold one.
		const FStructType StructTypes[] = {
			UE_VARIANT_STRUCT_TYPE(Box, FBox, "Box"),
			UE_VARIANT_STRUCT_TYPE(BoxSphereBounds, FBoxSphereBounds, "BoxSphereBounds"),
			UE_VARIANT_STRUCT_TYPE(Color, FColor, "Color"),
			UE_VARIANT_STRUCT_TYPE(DateTime, FDateTime, "DateTime"),
			UE_VARIANT_STRUCT_TYPE(Guid, FGuid, "Guid"),
			UE_VARIANT_STRUCT_TYPE(IntRect, FIntRect, "IntRect"),
			UE_VARIANT_STRUCT_TYPE(LinearColor, FLinearColor, "LinearColor"),
			UE_VARIANT_STRUCT_TYPE(Matrix, FMatrix, "Matrix"),
			UE_VARIANT_STRUCT_TYPE(Plane, FPlane, "Plane"),
			UE_VARIANT_STRUCT_TYPE(Quat, FQuat, "Quat"),
			UE_VARIANT_STRUCT_TYPE(Rotator, FRotator, "Rotator"),
			UE_VARIANT_STRUCT_TYPE(Timespan, FTimespan, "Timespan"),
			UE_VARIANT_STRUCT_TYPE(Transform, FTransform, "Transform"),
			UE_VARIANT_STRUCT_TYPE(TwoVectors, FTwoVectors, "TwoVectors"),
			UE_VARIANT_STRUCT_TYPE(Vector, FVector, "Vector"),
			UE_VARIANT_STRUCT_TYPE(Vector2d, FVector2D, "Vector2D"),
			UE_VARIANT_STRUCT_TYPE(Vector4, FVector4, "Vector4"),
			UE_VARIANT_STRUCT_TYPE(IntPoint, FIntPoint, "IntPoint"),
			UE_VARIANT_STRUCT_TYPE(IntVector, FIntVector, "IntVector"),
		};

		#undef UE_VARIANT_STRUCT_TYPE

		FTopLevelAssetPath GetStructPath(const FStructType& InStructType)
		{
			return FTopLevelAssetPath(TEXT("/Script/CoreUObject"), InStructType.StructName);
		}

		const UScriptStruct* FindStruct(const FStructType& InStructType)
		{
			return FindObject<UScriptStruct>(GetStructPath(InStructType));
		}

		const FStructType* FindByVariantType(EVariantTypes InType)
		{
			for (const FStructType& StructType : StructTypes)
			{
				if (StructType.VariantType == InType)
				{
					return &StructType;
				}
			}
			return nullptr;
		}

		const FStructType* FindByStruct(const UScriptStruct* InStruct)
		{
			if (!InStruct)
			{
				return nullptr;
			}
			const FTopLevelAssetPath StructPath = InStruct->GetStructPathName();
			for (const FStructType& StructType : StructTypes)
			{
				if (GetStructPath(StructType) == StructPath)
				{
					return &StructType;
				}
			}
			return nullptr;
		}
	}

	const UScriptStruct* GetStructForType(EVariantTypes InType)
	{
		const Private::FStructType* StructType = Private::FindByVariantType(InType);
		return StructType ? Private::FindStruct(*StructType) : nullptr;
	}

	EVariantTypes GetTypeForStruct(const UScriptStruct* InStruct)
	{
		const Private::FStructType* StructType = Private::FindByStruct(InStruct);
		return StructType ? StructType->VariantType : EVariantTypes::Empty;
	}

	bool GetStructValue(const FVariant& InVariant, void* OutStruct)
	{
		const Private::FStructType* StructType = Private::FindByVariantType(InVariant.GetType());
		if (!StructType || !OutStruct)
		{
			return false;
		}
		StructType->ReadFromVariant(InVariant, OutStruct);
		return true;
	}

	bool SetStructValue(FVariant& OutVariant, const UScriptStruct* InStructType, const void* InStruct)
	{
		const Private::FStructType* StructType = Private::FindByStruct(InStructType);
		if (!StructType || !InStruct)
		{
			return false;
		}
		StructType->WriteToVariant(InStruct, OutVariant);
		return true;
	}
}
