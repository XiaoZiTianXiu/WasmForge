// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Helpers/ReferenceSubobjectSerializer.h"
#include "Interfaces/IPropertyComparer.h"

namespace UE::LevelSnapshots
{
	class ILevelSnapshotsModule;
}

namespace UE::LevelSnapshots::nDisplay::Private
{
	class FDisplayClusterRootActorSerializer
		:
		public TReferenceSubobjectSerializer<FDisplayClusterRootActorSerializer>,
		public IPropertyComparer
	{
		static UClass* GetSupportedClass();
		static void MarkPropertiesAsExplicitlyUnsupported(ILevelSnapshotsModule& Module);

		const FProperty* OverrideMaterials;

	public:

		static void Register(ILevelSnapshotsModule& Module);

		FDisplayClusterRootActorSerializer();

		//~ Begin IPropertyComparer Interface
		virtual EPropertyComparison ShouldConsiderPropertyEqual(const FPropertyComparisonParams& Params) const override;
		//~ End IPropertyComparer Interface

		//~ Begin FDisplayClusterRootActorSerializer Interface
		UObject* FindSubobject(UObject* Owner) const;
		//~ End FDisplayClusterRootActorSerializer Interface
	};
}


