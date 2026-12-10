// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DisplayClusterConfigurationTypes_Upscaler.h"
#include "DisplayClusterConfigurationTypes.h"
#include "DisplayClusterConfigurationTypes_Enums.h"

#include "Features/IModularFeatures.h"
#include "HAL/IConsoleManager.h"
#include "IUpscalerModularFeature.h"
#include "Misc/ScopeExit.h"
#include "UObject/EnumProperty.h"
#include "UObject/UnrealType.h"

namespace UE::DisplayClusterConfiguration::UpscalerSettings
{
	/** Get configuration data for the current upscaling method. */
	static inline void GetConfigurationData(const FDisplayClusterConfigurationUpscalerSettings& InSettings, FInstancedPropertyBag& OutPropertyBag)
	{
		OutPropertyBag = InSettings.EditingData;
	}

	/** Convert type EDisplayClusterConfigurationUpscalingMethod->EDisplayClusterUpscalerAntiAliasingMethod */
	static inline EDisplayClusterUpscalerAntiAliasingMethod ToAntiAliasingMethod(const EDisplayClusterConfigurationUpscalingMethod InUpscalingMethod)
	{
		// Get AA method
		switch (InUpscalingMethod)
		{
		case EDisplayClusterConfigurationUpscalingMethod::Disable: return EDisplayClusterUpscalerAntiAliasingMethod::None;

		case EDisplayClusterConfigurationUpscalingMethod::FXAA: return EDisplayClusterUpscalerAntiAliasingMethod::FXAA;
		case EDisplayClusterConfigurationUpscalingMethod::MSAA: return EDisplayClusterUpscalerAntiAliasingMethod::MSAA;
		case EDisplayClusterConfigurationUpscalingMethod::TAA:  return EDisplayClusterUpscalerAntiAliasingMethod::TAA;
		case EDisplayClusterConfigurationUpscalingMethod::TSR:  return EDisplayClusterUpscalerAntiAliasingMethod::TSR;

		default:
			break;
		}

		return EDisplayClusterUpscalerAntiAliasingMethod::Default;
	};

	/** Whether only enabled upscalers are offered (CVar nDisplay.render.upscaling.HideDisabledMethods, registered by DisplayCluster). */
	static bool ShouldShowOnlyEnabledUpscalingMethods()
	{
		const IConsoleVariable* CVar = IConsoleManager::Get().FindConsoleVariable(TEXT("nDisplay.render.upscaling.HideDisabledMethods"));
		return CVar == nullptr || CVar->GetInt() != 0;
	}

	/** Whether two bags have properties of the same names and types (bags built separately may differ in property IDs). */
	static bool HasSameProperties(const FInstancedPropertyBag& InBagA, const FInstancedPropertyBag& InBagB)
	{
		const UPropertyBag* StructA = InBagA.GetPropertyBagStruct();
		const UPropertyBag* StructB = InBagB.GetPropertyBagStruct();
		const TConstArrayView<FPropertyBagPropertyDesc> DescsA = StructA ? StructA->GetPropertyDescs() : TConstArrayView<FPropertyBagPropertyDesc>();
		const TConstArrayView<FPropertyBagPropertyDesc> DescsB = StructB ? StructB->GetPropertyDescs() : TConstArrayView<FPropertyBagPropertyDesc>();
		if (DescsA.Num() != DescsB.Num())
		{
			return false;
		}

		for (const FPropertyBagPropertyDesc& DescA : DescsA)
		{
			const FPropertyBagPropertyDesc* DescB = InBagB.FindPropertyDescByName(DescA.Name);
			if (DescB == nullptr || !DescA.CompatibleType(*DescB))
			{
				return false;
			}
		}

		return true;
	}

	/** Calls Visitor for each registered upscaler (only the enabled ones unless the CVar shows all). */
	static void ForEachUpscaler(TFunctionRef<void(UE::VirtualProduction::IUpscalerModularFeature&)> Visitor)
	{
		using UE::VirtualProduction::IUpscalerModularFeature;

		IModularFeatures& ModularFeatures = IModularFeatures::Get();
		ModularFeatures.LockModularFeatureList();
		ON_SCOPE_EXIT
		{
			ModularFeatures.UnlockModularFeatureList();
		};

		const bool bOnlyEnabled = ShouldShowOnlyEnabledUpscalingMethods();
		const TArray<IUpscalerModularFeature*> Upscalers = ModularFeatures.GetModularFeatureImplementations<IUpscalerModularFeature>(IUpscalerModularFeature::ModularFeatureName);
		for (IUpscalerModularFeature* Upscaler : Upscalers)
		{
			if (Upscaler != nullptr && (!bOnlyEnabled || Upscaler->IsFeatureEnabled()))
			{
				Visitor(*Upscaler);
			}
		}
	}
};

bool FDisplayClusterConfigurationUpscalerSettings::GetUpscalerSettings(
	const FDisplayClusterConfigurationUpscalerSettings* InDefaultUpscalerSettings,
	FDisplayClusterUpscalerSettings& OutUpscalerSettings) const
{
	using namespace UE::DisplayClusterConfiguration::UpscalerSettings;

	// Find method name in the EDisplayClusterConfigurationUpscalingMethod
	if (const UEnum* EnumClass = StaticEnum<EDisplayClusterConfigurationUpscalingMethod>())
	{
		for (int32 EnumElementIndex = 0; EnumElementIndex < EnumClass->NumEnums(); ++EnumElementIndex)
		{
			if (EnumClass->GetNameStringByIndex(EnumElementIndex) == MethodName
#if WITH_METADATA
				&& !EnumClass->HasMetaData(TEXT("Hidden"), EnumElementIndex)
#endif /** WITH_METADATA */
				)
			{
				OutUpscalerSettings.AntiAliasingMethod = ToAntiAliasingMethod(static_cast<EDisplayClusterConfigurationUpscalingMethod>(EnumElementIndex));

				// Use default settings
				if (OutUpscalerSettings.AntiAliasingMethod == EDisplayClusterUpscalerAntiAliasingMethod::Default && InDefaultUpscalerSettings)
				{
					return InDefaultUpscalerSettings->GetUpscalerSettings(nullptr, OutUpscalerSettings);
				}

				// Custom upscaler not used.
				OutUpscalerSettings.CustomUpscalerName = NAME_None;
				GetConfigurationData(*this, OutUpscalerSettings.CustomUpscalerSettings);

				return true;
			}
		}
	}

	// Otherwise use custom upscaler
	{
		// Custom upscaler uses its own antialiasing rules.
		OutUpscalerSettings.AntiAliasingMethod = EDisplayClusterUpscalerAntiAliasingMethod::Default;

		// Set custom upscaler name and PropertyBag with settings.
		OutUpscalerSettings.CustomUpscalerName = MethodName;
		GetConfigurationData(*this, OutUpscalerSettings.CustomUpscalerSettings);
	}

	return MethodName != NAME_None;
}

void FDisplayClusterConfigurationUpscalerSettings::ForEachUpscalingMethod(TFunctionRef<void(const FName& InName, const FText& InDisplayName, const FText& InTooltip)> Visitor)
{
	using namespace UE::DisplayClusterConfiguration::UpscalerSettings;

	if (const UEnum* EnumClass = StaticEnum<EDisplayClusterConfigurationUpscalingMethod>())
	{
		// The last entry is the generated _MAX
		for (int32 EnumIndex = 0; EnumIndex < EnumClass->NumEnums() - 1; ++EnumIndex)
		{
#if WITH_METADATA
			if (EnumClass->HasMetaData(TEXT("Hidden"), EnumIndex))
			{
				continue;
			}
#endif

#if WITH_EDITOR
			const FText Tooltip = EnumClass->GetToolTipTextByIndex(EnumIndex);
#else
			const FText Tooltip;
#endif
			Visitor(FName(EnumClass->GetNameStringByIndex(EnumIndex)), EnumClass->GetDisplayNameTextByIndex(EnumIndex), Tooltip);
		}
	}

	ForEachUpscaler([&Visitor](UE::VirtualProduction::IUpscalerModularFeature& Upscaler)
	{
		Visitor(Upscaler.GetName(), Upscaler.GetDisplayName(), Upscaler.GetTooltipText());
	});
}

FInstancedPropertyBag FDisplayClusterConfigurationUpscalerSettings::GetDefaultMethodSettings(const FName& InMethodName)
{
	using namespace UE::DisplayClusterConfiguration::UpscalerSettings;

	FInstancedPropertyBag Settings;
	if (!InMethodName.IsNone())
	{
		ForEachUpscaler([&InMethodName, &Settings](UE::VirtualProduction::IUpscalerModularFeature& Upscaler)
		{
			if (Upscaler.GetName() == InMethodName)
			{
				Upscaler.GetSettings(Settings);
			}
		});
	}

	return Settings;
}

bool FDisplayClusterConfigurationUpscalerSettings::IsKnownMethod(const FName& InMethodName)
{
	bool bIsKnown = false;
	ForEachUpscalingMethod([&InMethodName, &bIsKnown](const FName& InName, const FText& InDisplayName, const FText& InTooltip)
	{
		bIsKnown |= InName == InMethodName;
	});

	return bIsKnown;
}

bool FDisplayClusterConfigurationUpscalerSettings::RefreshEditingData(const FName& InMethodName, FInstancedPropertyBag& InOutEditingData, bool bResetValues)
{
	using namespace UE::DisplayClusterConfiguration::UpscalerSettings;

	// Settings of a method that isn't available here (e.g. its plugin isn't loaded) are kept as they are
	if (!IsKnownMethod(InMethodName))
	{
		return false;
	}

	const FInstancedPropertyBag NewSettings = GetDefaultMethodSettings(InMethodName);
	if (!bResetValues && HasSameProperties(InOutEditingData, NewSettings))
	{
		return false;
	}

	if (NewSettings.Identical(&InOutEditingData, PPF_None))
	{
		return false;
	}

	InOutEditingData = NewSettings;
	return true;
}
