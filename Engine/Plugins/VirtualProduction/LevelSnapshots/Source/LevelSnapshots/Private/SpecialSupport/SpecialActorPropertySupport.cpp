// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SpecialActorPropertySupport.h"

#include "LevelSnapshotsModule.h"
#include "Params/PropertyComparisonParams.h"
#include "Restorability/Interfaces/IPropertyComparer.h"

namespace UE::LevelSnapshots::Private::SpecialActorPropertySupport
{
	class FSpecialActorPropertySupport : public IPropertyComparer
	{
		const FProperty* Property_bIsSpatiallyLoaded = AActor::StaticClass()->FindPropertyByName(AActor::GetIsSpatiallyLoadedPropertyName());
	public:

		FSpecialActorPropertySupport()
		{
			check(Property_bIsSpatiallyLoaded);
		}
		
		virtual EPropertyComparison ShouldConsiderPropertyEqual(const FPropertyComparisonParams& Params) const override
		{
			if (Params.LeafProperty == Property_bIsSpatiallyLoaded)
			{
				return Params.WorldActor->CanChangeIsSpatiallyLoadedFlag()
					? EPropertyComparison::CheckNormally
					: EPropertyComparison::TreatEqual;
			}
			return EPropertyComparison::CheckNormally;
		}
	};
	
	void Register(FLevelSnapshotsModule& Module)
	{
		const TSharedRef<FSpecialActorPropertySupport> SpecialActorPropertySupport = MakeShared<FSpecialActorPropertySupport>();
		Module.RegisterPropertyComparer(AActor::StaticClass(), SpecialActorPropertySupport);
	}
}
