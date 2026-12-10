// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#define UE_API MODELESSTOOLS_API

namespace UE::ModelessTools
{
	/**
	 * Singleton registry mapping each PropertySet (by FName) to a
	 * Map<CategoryName, SectionName>. The sectioned details widget walks the
	 * active tool's property sets, groups properties by category, then
	 * consults this registry to bucket categories into top-level section
	 * tabs. Plugins register their submode mappings on module startup;
	 * registrations are additive.
	 *
	 * Ported from FMeshTerrainDetailsSections; the modeless version drops
	 * the eager-init constructor body so plugins drive their own
	 * registrations.
	 */
	class FModelessDetailsSections
	{
	public:
		static UE_API FModelessDetailsSections* Get();

		/**
		 * Add (or merge) a category-to-section mapping for the named
		 * property set. Calling twice with the same PropertySetName merges
		 * the maps; later writes win on key collision.
		 */
		static UE_API void RegisterMapping(const FName& PropertySetName, const TMap<FName, FName>& CategoryToSection);

		static TMap<FName, FName> GetSectionMappings(const FName& PropertySetName);

	private:
		FModelessDetailsSections() {}
		~FModelessDetailsSections() {}

		static FModelessDetailsSections* Instance;
		static TMap<FName, TMap<FName, FName>> AllSectionMappings;
	};
}

#undef UE_API
