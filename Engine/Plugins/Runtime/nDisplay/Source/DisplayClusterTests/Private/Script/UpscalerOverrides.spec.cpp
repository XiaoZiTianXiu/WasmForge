// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Blueprints/DisplayClusterBlueprint.h"
#include "DisplayClusterConfigurationTypes.h"
#include "DisplayClusterConfigurationTypes_Upscaler.h"
#include "DisplayClusterConfigurationTypes_Viewport.h"
#include "DisplayClusterConfiguratorEditorSubsystem.h"
#include "DisplayClusterRootActor.h"
#include "DisplayClusterScriptTestUtils.h"
#include "DisplayClusterTestUtils.h"
#include "Editor.h"
#include "Engine/World.h"
#include "Features/IModularFeatures.h"
#include "IUpscalerModularFeature.h"
#include "Misc/AutomationTest.h"
#include "ScopedTransaction.h"
#include "StructUtils/PropertyBag.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/UnrealType.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::DisplayCluster::Script::Tests
{
	/** A registered upscaler with two float parameters, Sharpness (0.5) and Strength (0.25). */
	class FUpscalerOverridesTestUpscaler : public UE::VirtualProduction::IUpscalerModularFeature
	{
	public:
		explicit FUpscalerOverridesTestUpscaler(const FName& InName)
			: Name(InName)
			, DisplayName(FText::FromName(InName))
		{
		}

		virtual const FName& GetName() const override { return Name; }
		virtual const FText& GetDisplayName() const override { return DisplayName; }
		virtual const FText& GetTooltipText() const override { return DisplayName; }
		virtual bool IsFeatureEnabled() const override { return true; }
		virtual bool AddSceneViewExtensionIsActiveFunctor(const FSceneViewExtensionIsActiveFunctor& IsActiveFunction) override { return false; }
		virtual bool RemoveSceneViewExtensionIsActiveFunctor(const FGuid& FunctorGuid) override { return false; }

		virtual bool GetSettings(FInstancedPropertyBag& OutSettings) const override
		{
			OutSettings.AddProperty(TEXT("Sharpness"), EPropertyBagPropertyType::Float);
			OutSettings.AddProperty(TEXT("Strength"), EPropertyBagPropertyType::Float);
			OutSettings.SetValueFloat(TEXT("Sharpness"), 0.5f);
			OutSettings.SetValueFloat(TEXT("Strength"), 0.25f);
			return true;
		}

		virtual void SetupSceneView(const FInstancedPropertyBag& InUpscalerSettings, FSceneView& InOutView) override
		{
		}

		virtual bool PostConfigureViewFamily(const FInstancedPropertyBag& InUpscalerSettings, const UE::VirtualProduction::FUpscalerModularFeatureParameters& InUpscalerParam, FSceneViewFamilyContext& InOutViewFamily) override
		{
			return false;
		}

	private:
		FName Name;
		FText DisplayName;
	};
}

BEGIN_DEFINE_SPEC(FUpscalerOverridesScriptSpec, "DisplayCluster.Script.UpscalerOverrides", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

	UDisplayClusterBlueprint* Blueprint = nullptr;
	UWorld* World = nullptr;
	ADisplayClusterRootActor* Stage = nullptr;
	UDisplayClusterConfiguratorEditorSubsystem* Subsystem = nullptr;
	TUniquePtr<UE::DisplayCluster::Script::Tests::FUpscalerOverridesTestUpscaler> Upscaler;

	UDisplayClusterConfigurationData* GetAssetConfig() const;
	UDisplayClusterConfigurationData* GetStageConfig() const;

	/** VP_<Index> of Node_0 in a config, or null. */
	static UDisplayClusterConfigurationViewport* FindViewport(UDisplayClusterConfigurationData* Config, int32 Index);

	/** A float parameter of a viewport's upscaler settings, or -1 if it can't be read. */
	static float GetViewportParameter(const UDisplayClusterConfigurationViewport* Viewport, FName ParameterName);

	/** A float parameter of a config's Default Upscaler Settings (StageSettings.OuterViewportUpscalerSettings), or -1. */
	static float GetStageParameter(const UDisplayClusterConfigurationData* Config, FName ParameterName);

	/**
	 * Edits the asset's StageSettings as Python's edit_property("stage_settings") reports it: one transaction, and a
	 * change event naming only the member property.
	 */
	void EditAssetStageSettings(TFunctionRef<void(FDisplayClusterConfigurationICVFX_StageSettings&)> Edit);

	/**
	 * Sets a float parameter of a viewport's upscaler settings as Python's set_property_value on the settings bag reports
	 * it: one transaction, and a change event with the chain down to EditingData.
	 */
	void SetViewportParameter(UDisplayClusterConfigurationViewport* Viewport, FName ParameterName, float Value);

	/** Calls SetUpscalerParameterOverride through a script frame and returns the raised error (empty if none). */
	FString CallSetOverride(UDisplayClusterConfigurationViewport* Viewport, FName ParameterName, bool bOverride);

	/** Calls GetUpscalerParameterOverrides through a script frame; OutNames receives its result. Returns the raised error. */
	FString CallGetOverrides(UDisplayClusterConfigurationViewport* Viewport, TArray<FName>& OutNames);

END_DEFINE_SPEC(FUpscalerOverridesScriptSpec)

UDisplayClusterConfigurationData* FUpscalerOverridesScriptSpec::GetAssetConfig() const
{
	return Blueprint ? Blueprint->GetOrLoadConfig() : nullptr;
}

UDisplayClusterConfigurationData* FUpscalerOverridesScriptSpec::GetStageConfig() const
{
	return Stage ? Stage->GetConfigData() : nullptr;
}

UDisplayClusterConfigurationViewport* FUpscalerOverridesScriptSpec::FindViewport(UDisplayClusterConfigurationData* Config, int32 Index)
{
	UDisplayClusterConfigurationClusterNode* Node = (Config && Config->Cluster) ? Config->Cluster->Nodes.FindRef(TEXT("Node_0")).Get() : nullptr;
	return Node ? Node->Viewports.FindRef(FString::Printf(TEXT("VP_%d"), Index)).Get() : nullptr;
}

float FUpscalerOverridesScriptSpec::GetViewportParameter(const UDisplayClusterConfigurationViewport* Viewport, FName ParameterName)
{
	if (Viewport == nullptr)
	{
		return -1.0f;
	}

	const TValueOrError<float, EPropertyBagResult> Value = Viewport->RenderSettings.UpscalerSettings.EditingData.GetValueFloat(ParameterName);
	return Value.HasValue() ? Value.GetValue() : -1.0f;
}

float FUpscalerOverridesScriptSpec::GetStageParameter(const UDisplayClusterConfigurationData* Config, FName ParameterName)
{
	if (Config == nullptr)
	{
		return -1.0f;
	}

	const TValueOrError<float, EPropertyBagResult> Value = Config->StageSettings.OuterViewportUpscalerSettings.EditingData.GetValueFloat(ParameterName);
	return Value.HasValue() ? Value.GetValue() : -1.0f;
}

void FUpscalerOverridesScriptSpec::EditAssetStageSettings(TFunctionRef<void(FDisplayClusterConfigurationICVFX_StageSettings&)> Edit)
{
	UDisplayClusterConfigurationData* AssetConfig = GetAssetConfig();
	FProperty* StageSettingsProperty = FindFProperty<FProperty>(UDisplayClusterConfigurationData::StaticClass(), GET_MEMBER_NAME_CHECKED(UDisplayClusterConfigurationData, StageSettings));
	if (AssetConfig == nullptr || StageSettingsProperty == nullptr)
	{
		AddError(TEXT("Missing asset config or StageSettings property"));
		return;
	}

	FEditPropertyChain PropertyChain;
	PropertyChain.AddHead(StageSettingsProperty);
	PropertyChain.SetActiveMemberPropertyNode(StageSettingsProperty);
	PropertyChain.SetActivePropertyNode(StageSettingsProperty);

	FScopedTransaction Transaction(NSLOCTEXT("UpscalerOverridesScriptSpec", "EditStageSettings", "Edit stage settings"));
	AssetConfig->PreEditChange(PropertyChain);
	Edit(AssetConfig->StageSettings);
	FPropertyChangedEvent ChangedEvent(StageSettingsProperty, EPropertyChangeType::ValueSet);
	FPropertyChangedChainEvent ChainEvent(PropertyChain, ChangedEvent);
	AssetConfig->PostEditChangeChainProperty(ChainEvent);
}

void FUpscalerOverridesScriptSpec::SetViewportParameter(UDisplayClusterConfigurationViewport* Viewport, FName ParameterName, float Value)
{
	FProperty* RenderSettingsProperty = FindFProperty<FProperty>(UDisplayClusterConfigurationViewport::StaticClass(), GET_MEMBER_NAME_CHECKED(UDisplayClusterConfigurationViewport, RenderSettings));
	FProperty* UpscalerSettingsProperty = FindFProperty<FProperty>(FDisplayClusterConfigurationViewport_RenderSettings::StaticStruct(), GET_MEMBER_NAME_CHECKED(FDisplayClusterConfigurationViewport_RenderSettings, UpscalerSettings));
	FProperty* EditingDataProperty = FindFProperty<FProperty>(FDisplayClusterConfigurationUpscalerSettings::StaticStruct(), GET_MEMBER_NAME_CHECKED(FDisplayClusterConfigurationUpscalerSettings, EditingData));
	if (Viewport == nullptr || RenderSettingsProperty == nullptr || UpscalerSettingsProperty == nullptr || EditingDataProperty == nullptr)
	{
		AddError(TEXT("Missing viewport or upscaler settings properties"));
		return;
	}

	FEditPropertyChain PropertyChain;
	PropertyChain.AddHead(RenderSettingsProperty);
	PropertyChain.AddTail(UpscalerSettingsProperty);
	PropertyChain.AddTail(EditingDataProperty);
	PropertyChain.SetActiveMemberPropertyNode(RenderSettingsProperty);
	PropertyChain.SetActivePropertyNode(EditingDataProperty);

	FScopedTransaction Transaction(NSLOCTEXT("UpscalerOverridesScriptSpec", "SetViewportParameter", "Set viewport upscaler parameter"));
	Viewport->PreEditChange(PropertyChain);
	Viewport->RenderSettings.UpscalerSettings.EditingData.SetValueFloat(ParameterName, Value);
	FPropertyChangedEvent ChangedEvent(EditingDataProperty, EPropertyChangeType::ValueSet);
	FPropertyChangedChainEvent ChainEvent(PropertyChain, ChangedEvent);
	Viewport->PostEditChangeChainProperty(ChainEvent);
}

FString FUpscalerOverridesScriptSpec::CallSetOverride(UDisplayClusterConfigurationViewport* Viewport, FName ParameterName, bool bOverride)
{
	DisplayClusterScriptTestUtils::FScriptCallParams Params(Subsystem, TEXT("SetUpscalerParameterOverride"));
	Params.Set<UDisplayClusterConfigurationViewport*>(TEXT("Viewport"), Viewport);
	Params.Set<FName>(TEXT("ParameterName"), ParameterName);
	Params.Set<bool>(TEXT("bOverride"), bOverride);

	FString Error;
	DisplayClusterScriptTestUtils::CallAndCaptureScriptError(Params, Error);
	return Error;
}

FString FUpscalerOverridesScriptSpec::CallGetOverrides(UDisplayClusterConfigurationViewport* Viewport, TArray<FName>& OutNames)
{
	DisplayClusterScriptTestUtils::FScriptCallParams Params(Subsystem, TEXT("GetUpscalerParameterOverrides"));
	Params.Set<UDisplayClusterConfigurationViewport*>(TEXT("Viewport"), Viewport);

	FString Error;
	DisplayClusterScriptTestUtils::CallAndCaptureScriptError(Params, Error);
	if (const TArray<FName>* Names = Params.Find<TArray<FName>>(TEXT("ReturnValue")))
	{
		OutNames = *Names;
	}
	return Error;
}

void FUpscalerOverridesScriptSpec::Define()
{
	using UE::DisplayCluster::Script::Tests::FUpscalerOverridesTestUpscaler;

	static const FName UpscalerName(TEXT("UpscalerOverridesTestUpscaler"));
	static const FName Sharpness(TEXT("Sharpness"));
	static const FName Strength(TEXT("Strength"));

	BeforeEach([this]()
	{
		Upscaler = MakeUnique<FUpscalerOverridesTestUpscaler>(UpscalerName);
		IModularFeatures::Get().RegisterModularFeature(UE::VirtualProduction::IUpscalerModularFeature::ModularFeatureName, Upscaler.Get());

		Subsystem = GEditor ? GEditor->GetEditorSubsystem<UDisplayClusterConfiguratorEditorSubsystem>() : nullptr;
		Blueprint = DisplayClusterScriptTestUtils::CreateTestConfigAsset(1, 2);
		World = DisplayClusterTestUtils::CreateWorld();
		Stage = DisplayClusterScriptTestUtils::PlaceTestStage(World, Blueprint);
		if (Subsystem == nullptr || Stage == nullptr || GetAssetConfig() == nullptr)
		{
			AddError(TEXT("Setup failed: no configurator subsystem, asset config or placed stage"));
			return;
		}

		// The viewports take the test upscaler from the stage settings, with its default values
		EditAssetStageSettings([](FDisplayClusterConfigurationICVFX_StageSettings& StageSettings)
		{
			StageSettings.OuterViewportUpscalerSettings.MethodName = UpscalerName;
		});
		DisplayClusterScriptTestUtils::ResetTransactions();
	});

	AfterEach([this]()
	{
		DisplayClusterScriptTestUtils::ResetTransactions();

		IModularFeatures::Get().UnregisterModularFeature(UE::VirtualProduction::IUpscalerModularFeature::ModularFeatureName, Upscaler.Get());
		Upscaler.Reset();

		Stage = nullptr;
		Subsystem = nullptr;
		if (Blueprint)
		{
			DisplayClusterTestUtils::CleanUpAssetAndPackage(Blueprint);
			Blueprint = nullptr;
		}

		if (World)
		{
			DisplayClusterTestUtils::CleanUpWorld(World);
			World = nullptr;
		}
	});

	Describe("Setup", [this]()
	{
		It("gives every viewport the stage's upscaler and parameters", [this]()
		{
			UDisplayClusterConfigurationViewport* AssetViewport = FindViewport(GetAssetConfig(), 0);
			UDisplayClusterConfigurationViewport* StageViewport = FindViewport(GetStageConfig(), 0);
			if (AssetViewport == nullptr || StageViewport == nullptr)
			{
				AddError(TEXT("Missing viewports"));
				return;
			}

			TestEqual(TEXT("The asset viewport uses the test upscaler"), AssetViewport->RenderSettings.UpscalerSettings.MethodName, UpscalerName);
			TestEqual(TEXT("The stage viewport uses the test upscaler"), StageViewport->RenderSettings.UpscalerSettings.MethodName, UpscalerName);
			TestEqual(TEXT("Sharpness starts at the upscaler's default"), GetViewportParameter(AssetViewport, Sharpness), 0.5f);
		});
	});

	Describe("SetUpscalerParameterOverride", [this]()
	{
		It("turns an override on in one undoable transaction, and the placed stage follows", [this]()
		{
			UDisplayClusterConfigurationViewport* AssetViewport = FindViewport(GetAssetConfig(), 0);
			if (AssetViewport == nullptr || Subsystem == nullptr)
			{
				AddError(TEXT("Missing asset viewport or subsystem"));
				return;
			}

			TArray<FName> Names;
			TestEqual(TEXT("GetUpscalerParameterOverrides doesn't raise"), CallGetOverrides(AssetViewport, Names), FString());
			TestEqual(TEXT("No override at first"), Names.Num(), 0);

			DisplayClusterScriptTestUtils::ExpectUndoRedo(*this,
				[this, AssetViewport]()
				{
					TestEqual(TEXT("SetUpscalerParameterOverride doesn't raise"), CallSetOverride(AssetViewport, Sharpness, true), FString());
				},
				[this, AssetViewport]()
				{
					TestEqual(TEXT("Undo removes the asset viewport's override"), Subsystem->GetUpscalerParameterOverrides(AssetViewport).Num(), 0);
					TestEqual(TEXT("Undo removes the stage viewport's override"), Subsystem->GetUpscalerParameterOverrides(FindViewport(GetStageConfig(), 0)).Num(), 0);
				},
				[this, AssetViewport]()
				{
					const TArray<FName> AssetOverrides = Subsystem->GetUpscalerParameterOverrides(AssetViewport);
					const TArray<FName> StageOverrides = Subsystem->GetUpscalerParameterOverrides(FindViewport(GetStageConfig(), 0));
					TestTrue(TEXT("The asset viewport overrides Sharpness only"), AssetOverrides.Num() == 1 && AssetOverrides.Contains(Sharpness));
					TestTrue(TEXT("The stage viewport follows the asset"), StageOverrides.Num() == 1 && StageOverrides.Contains(Sharpness));
					TestTrue(TEXT("The transaction records the stage viewport (Multi-User replicates it)"),
						DisplayClusterScriptTestUtils::LastTransactionContainsNonTemplateConfigObject(FindViewport(GetStageConfig(), 0)));
				});
		});

		It("keeps an overridden value when the stage's values change, while other parameters and viewports follow", [this]()
		{
			UDisplayClusterConfigurationViewport* Overriding = FindViewport(GetAssetConfig(), 0);
			UDisplayClusterConfigurationViewport* Following = FindViewport(GetAssetConfig(), 1);
			if (Overriding == nullptr || Following == nullptr || Subsystem == nullptr)
			{
				AddError(TEXT("Missing asset viewports or subsystem"));
				return;
			}

			TestEqual(TEXT("Override Sharpness"), CallSetOverride(Overriding, Sharpness, true), FString());
			SetViewportParameter(Overriding, Sharpness, 0.9f);
			TestEqual(TEXT("The placed stage takes the viewport's value"), GetViewportParameter(FindViewport(GetStageConfig(), 0), Sharpness), 0.9f);

			// A whole-StageSettings edit, as Python's edit_property("stage_settings") reports it
			EditAssetStageSettings([](FDisplayClusterConfigurationICVFX_StageSettings& StageSettings)
			{
				StageSettings.OuterViewportUpscalerSettings.EditingData.SetValueFloat(Sharpness, 0.1f);
				StageSettings.OuterViewportUpscalerSettings.EditingData.SetValueFloat(Strength, 0.75f);
			});

			TestEqual(TEXT("The stage settings changed"), GetStageParameter(GetAssetConfig(), Sharpness), 0.1f);
			TestEqual(TEXT("The placed stage's stage settings followed"), GetStageParameter(GetStageConfig(), Sharpness), 0.1f);
			TestEqual(TEXT("The overridden Sharpness keeps the viewport's value"), GetViewportParameter(Overriding, Sharpness), 0.9f);
			TestEqual(TEXT("The overriding viewport's Strength follows the stage"), GetViewportParameter(Overriding, Strength), 0.75f);
			TestEqual(TEXT("The other viewport's Sharpness follows the stage"), GetViewportParameter(Following, Sharpness), 0.1f);
			TestEqual(TEXT("The placed stage's other viewport follows too"), GetViewportParameter(FindViewport(GetStageConfig(), 1), Sharpness), 0.1f);
			TestEqual(TEXT("The placed stage keeps the overridden value"), GetViewportParameter(FindViewport(GetStageConfig(), 0), Sharpness), 0.9f);

			DisplayClusterScriptTestUtils::ExpectUndoRedo(*this,
				[this, Overriding]()
				{
					TestEqual(TEXT("Turning the override off doesn't raise"), CallSetOverride(Overriding, Sharpness, false), FString());
				},
				[this, Overriding]()
				{
					TestEqual(TEXT("Undo restores the overridden value"), GetViewportParameter(Overriding, Sharpness), 0.9f);
					TestEqual(TEXT("Undo restores the override"), Subsystem->GetUpscalerParameterOverrides(Overriding).Num(), 1);
				},
				[this, Overriding]()
				{
					TestEqual(TEXT("Without the override, the viewport takes the stage's value"), GetViewportParameter(Overriding, Sharpness), 0.1f);
					TestEqual(TEXT("No override is left"), Subsystem->GetUpscalerParameterOverrides(Overriding).Num(), 0);
					TestEqual(TEXT("The placed stage follows"), GetViewportParameter(FindViewport(GetStageConfig(), 0), Sharpness), 0.1f);
				});
		});

		It("does nothing when the override is already set that way", [this]()
		{
			UDisplayClusterConfigurationViewport* AssetViewport = FindViewport(GetAssetConfig(), 0);
			if (AssetViewport == nullptr)
			{
				AddError(TEXT("Missing asset viewport"));
				return;
			}

			const int32 NumTransactions = DisplayClusterScriptTestUtils::GetNumUndoableTransactions();
			TestEqual(TEXT("Turning off an override that isn't set doesn't raise"), CallSetOverride(AssetViewport, Sharpness, false), FString());
			TestEqual(TEXT("No transaction was recorded"), DisplayClusterScriptTestUtils::GetNumUndoableTransactions(), NumTransactions);
		});

		It("raises for a null viewport, a viewport outside a config and an unknown parameter, and changes nothing", [this]()
		{
			UDisplayClusterConfigurationViewport* AssetViewport = FindViewport(GetAssetConfig(), 0);
			UDisplayClusterConfigurationViewport* LooseViewport = NewObject<UDisplayClusterConfigurationViewport>(GetTransientPackage());
			if (AssetViewport == nullptr || Subsystem == nullptr)
			{
				AddError(TEXT("Missing asset viewport or subsystem"));
				return;
			}

			const int32 NumTransactions = DisplayClusterScriptTestUtils::GetNumUndoableTransactions();

			TestTrue(TEXT("SetUpscalerParameterOverride raises for a null viewport"), CallSetOverride(nullptr, Sharpness, true).Contains(TEXT("Viewport is null")));
			TestTrue(TEXT("SetUpscalerParameterOverride raises for a viewport outside a config"), CallSetOverride(LooseViewport, Sharpness, true).Contains(TEXT("isn't part of an nDisplay config")));

			const FString UnknownError = CallSetOverride(AssetViewport, TEXT("NoSuchParameter"), true);
			TestTrue(TEXT("SetUpscalerParameterOverride raises for an unknown parameter"), UnknownError.Contains(TEXT("has no parameter 'NoSuchParameter'")));
			TestTrue(TEXT("The error lists the parameters"), UnknownError.Contains(TEXT("Sharpness, Strength")));

			TArray<FName> Names;
			TestTrue(TEXT("GetUpscalerParameterOverrides raises for a null viewport"), CallGetOverrides(nullptr, Names).Contains(TEXT("Viewport is null")));

			TestEqual(TEXT("No override was added"), Subsystem->GetUpscalerParameterOverrides(AssetViewport).Num(), 0);
			TestEqual(TEXT("No transaction was recorded"), DisplayClusterScriptTestUtils::GetNumUndoableTransactions(), NumTransactions);
		});
	});
}

#endif
