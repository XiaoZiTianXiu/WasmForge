// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

class SWidget;

#define UE_API MODELESSTOOLS_API

DECLARE_DELEGATE_RetVal_TwoParams(TSharedRef<SWidget>, FGetModelessDetailCustomization, FProperty*, UObject*);
DECLARE_DELEGATE_RetVal_TwoParams(bool, FGetModelessEditCondition, FProperty*, UObject*);

namespace UE::ModelessTools
{
	enum class EModelessCustomizationType
	{
		None,
		WidgetOnly,
		WholeRow
	};

	struct FModelessCustomizationData
	{
		FGetModelessDetailCustomization DetailCustomization;
		EModelessCustomizationType Type;

		FModelessCustomizationData() : DetailCustomization(nullptr), Type(EModelessCustomizationType::None) {}
		FModelessCustomizationData(FGetModelessDetailCustomization InDetailsCustomization)
			: DetailCustomization(InDetailsCustomization), Type(EModelessCustomizationType::WidgetOnly) {}
		FModelessCustomizationData(const FGetModelessDetailCustomization& InDetailsCustomization, EModelessCustomizationType InType)
			: DetailCustomization(InDetailsCustomization), Type(InType) {}
	};

	struct FModelessEditConditionData
	{
		bool bEditConditionHides = false;
		FGetModelessEditCondition EditCondition;
	};

	/**
	 * Per-property-set customization provider. A submode or plugin implements
	 * this and registers it under a PropertySet name; the section widget pulls
	 * customizations and edit-condition delegates from the resulting maps.
	 */
	class IModelessPropertyCustomization : public TSharedFromThis<IModelessPropertyCustomization>
	{
	public:
		virtual ~IModelessPropertyCustomization() {}

		virtual TMap<FName, FModelessCustomizationData> GetCustomizationData() { return TMap<FName, FModelessCustomizationData>(); }
		virtual TMap<FName, FModelessEditConditionData> GetEditConditionData() { return TMap<FName, FModelessEditConditionData>(); }
	};

	/**
	 * Singleton registry of per-property-set customizations and edit-condition
	 * delegates consumed by SModelessSectionedDetailsPropertiesSection. Ported
	 * from FMeshTerrainDetailCustomizations -- same shape, same hand-rolled
	 * (PropertySetName, PropertyName) keying.
	 */
	class FModelessDetailsCustomizations
	{
	public:
		static UE_API FModelessDetailsCustomizations* Get();

		static UE_API void RegisterCustomization(const FName& PropertySetName, TSharedRef<IModelessPropertyCustomization> InProvider);

		static const TMap<FName, FModelessCustomizationData>* GetCustomizedWidgets(const FName& PropertySetName);
		static const FModelessCustomizationData* GetCustomizationData(const UObject* PropOwner, const FProperty* Property);

		static const TMap<FName, FModelessEditConditionData>* GetEditConditionData(const FName& PropertySetName);
		static const FModelessEditConditionData* GetEditCondition(const UObject* PropOwner, const FProperty* Property);

	private:
		FModelessDetailsCustomizations() {}
		~FModelessDetailsCustomizations() {}

		static FModelessDetailsCustomizations* Instance;
		static TMap<FName, TMap<FName, FModelessCustomizationData>> Customizations;
		static TMap<FName, TMap<FName, FModelessEditConditionData>> EditConditions;
	};
}

#undef UE_API
