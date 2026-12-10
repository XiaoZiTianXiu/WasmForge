// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Blueprints/DisplayClusterBlueprint.h"
#include "Blueprints/DisplayClusterBlueprintGeneratedClass.h"
#include "DisplayClusterConfigurationTypes.h"
#include "DisplayClusterConfiguratorEditorSubsystem.h"
#include "DisplayClusterRootActor.h"
#include "DisplayClusterScriptTestUtils.h"
#include "DisplayClusterTestUtils.h"
#include "Editor.h"
#include "Engine/World.h"
#include "Misc/AutomationTest.h"
#include "ScopedTransaction.h"
#include "UObject/UnrealType.h"

#if WITH_DEV_AUTOMATION_TESTS

BEGIN_DEFINE_SPEC(FPropagationScriptSpec, "DisplayCluster.Script.Propagation", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

	UDisplayClusterBlueprint* Blueprint = nullptr;
	UWorld* World = nullptr;
	ADisplayClusterRootActor* Stage = nullptr;
	UDisplayClusterConfiguratorEditorSubsystem* Subsystem = nullptr;

	/** The asset's config (the template). */
	UDisplayClusterConfigurationData* GetAssetConfig() const;

	/** The placed stage's config (the archetype instance). */
	UDisplayClusterConfigurationData* GetStageConfig() const;

	/** A node's viewport in a config, or null. */
	static UDisplayClusterConfigurationViewport* FindViewport(UDisplayClusterConfigurationData* Config, const FString& NodeId, const FString& ViewportId);

	/**
	 * Changes a property of Object the way Python's edit_property/set_editor_property does: in a transaction,
	 * PreEditChange with the property chain, the write, then PostEditChangeChainProperty. FieldPath starts at a member of
	 * Object's class; only its first entry is in the chain when bMemberOnlyChain is set (as Python reports a whole-member write).
	 */
	bool ScriptStyleEdit(UObject* Object, const TArray<FName>& FieldPath, TFunctionRef<void()> SetValue, bool bMemberOnlyChain = false);

	/** Calls ResetStageConfigToAsset through a script frame and returns the raised error (empty if none). */
	FString CallResetStageConfigToAsset(ADisplayClusterRootActor* RootActor, const TArray<FString>& Paths);

	/** Calls GetStageConfigOverrides through a script frame and returns the raised error (empty if none). */
	FString CallGetStageConfigOverrides(ADisplayClusterRootActor* RootActor);

END_DEFINE_SPEC(FPropagationScriptSpec)

UDisplayClusterConfigurationData* FPropagationScriptSpec::GetAssetConfig() const
{
	return Blueprint ? Blueprint->GetOrLoadConfig() : nullptr;
}

UDisplayClusterConfigurationData* FPropagationScriptSpec::GetStageConfig() const
{
	return Stage ? Stage->GetConfigData() : nullptr;
}

UDisplayClusterConfigurationViewport* FPropagationScriptSpec::FindViewport(UDisplayClusterConfigurationData* Config, const FString& NodeId, const FString& ViewportId)
{
	UDisplayClusterConfigurationClusterNode* Node = (Config && Config->Cluster) ? Config->Cluster->Nodes.FindRef(NodeId).Get() : nullptr;
	return Node ? Node->Viewports.FindRef(ViewportId).Get() : nullptr;
}

bool FPropagationScriptSpec::ScriptStyleEdit(UObject* Object, const TArray<FName>& FieldPath, TFunctionRef<void()> SetValue, bool bMemberOnlyChain)
{
	if (Object == nullptr || FieldPath.IsEmpty())
	{
		AddError(TEXT("ScriptStyleEdit: no object or field path"));
		return false;
	}

	FEditPropertyChain PropertyChain;
	TArray<FProperty*> Properties;
	const UStruct* Struct = Object->GetClass();
	for (const FName& FieldName : FieldPath)
	{
		FProperty* Property = Struct ? FindFProperty<FProperty>(Struct, FieldName) : nullptr;
		if (Property == nullptr)
		{
			AddError(FString::Printf(TEXT("ScriptStyleEdit: %s has no field %s"), Struct ? *Struct->GetName() : TEXT("<none>"), *FieldName.ToString()));
			return false;
		}

		Properties.Add(Property);
		const FStructProperty* StructProperty = CastField<FStructProperty>(Property);
		Struct = StructProperty ? StructProperty->Struct.Get() : nullptr;
	}

	const int32 NumChainProperties = bMemberOnlyChain ? 1 : Properties.Num();
	for (int32 Index = 0; Index < NumChainProperties; ++Index)
	{
		PropertyChain.AddTail(Properties[Index]);
	}
	PropertyChain.SetActiveMemberPropertyNode(Properties[0]);
	PropertyChain.SetActivePropertyNode(Properties[NumChainProperties - 1]);

	FScopedTransaction Transaction(NSLOCTEXT("PropagationScriptSpec", "ScriptStyleEdit", "Script-style edit"));
	Object->PreEditChange(PropertyChain);
	SetValue();
	FPropertyChangedEvent ChangedEvent(Properties[NumChainProperties - 1], EPropertyChangeType::ValueSet);
	FPropertyChangedChainEvent ChainEvent(PropertyChain, ChangedEvent);
	Object->PostEditChangeChainProperty(ChainEvent);
	return true;
}

FString FPropagationScriptSpec::CallResetStageConfigToAsset(ADisplayClusterRootActor* RootActor, const TArray<FString>& Paths)
{
	DisplayClusterScriptTestUtils::FScriptCallParams Params(Subsystem, TEXT("ResetStageConfigToAsset"));
	Params.Set<ADisplayClusterRootActor*>(TEXT("RootActor"), RootActor);
	Params.Set<TArray<FString>>(TEXT("PropertyPaths"), Paths);

	FString Error;
	DisplayClusterScriptTestUtils::CallAndCaptureScriptError(Params, Error);
	return Error;
}

FString FPropagationScriptSpec::CallGetStageConfigOverrides(ADisplayClusterRootActor* RootActor)
{
	DisplayClusterScriptTestUtils::FScriptCallParams Params(Subsystem, TEXT("GetStageConfigOverrides"));
	Params.Set<ADisplayClusterRootActor*>(TEXT("RootActor"), RootActor);

	FString Error;
	DisplayClusterScriptTestUtils::CallAndCaptureScriptError(Params, Error);
	return Error;
}

void FPropagationScriptSpec::Define()
{
	BeforeEach([this]()
	{
		Subsystem = GEditor ? GEditor->GetEditorSubsystem<UDisplayClusterConfiguratorEditorSubsystem>() : nullptr;
		Blueprint = DisplayClusterScriptTestUtils::CreateTestConfigAsset(2, 1);
		World = DisplayClusterTestUtils::CreateWorld();
		Stage = DisplayClusterScriptTestUtils::PlaceTestStage(World, Blueprint);

		if (Subsystem == nullptr || Stage == nullptr)
		{
			AddError(TEXT("Setup failed: no configurator subsystem or no placed stage"));
			return;
		}
		TestTrue(TEXT("The stage has its own config"), GetStageConfig() != nullptr && GetStageConfig() != GetAssetConfig());
	});

	AfterEach([this]()
	{
		DisplayClusterScriptTestUtils::ResetTransactions();

		Stage = nullptr;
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

	Describe("Asset edits", [this]()
	{
		It("reach the stage in the same transaction (StageSettings field)", [this]()
		{
			UDisplayClusterConfigurationData* AssetConfig = GetAssetConfig();
			UDisplayClusterConfigurationData* StageConfig = GetStageConfig();
			if (AssetConfig == nullptr || StageConfig == nullptr)
			{
				AddError(TEXT("Missing asset or stage config"));
				return;
			}

			const bool bOriginal = AssetConfig->StageSettings.bEnableInnerFrustums;
			TestEqual(TEXT("The stage starts with the asset's value"), StageConfig->StageSettings.bEnableInnerFrustums, bOriginal);

			DisplayClusterScriptTestUtils::ExpectUndoRedo(*this,
				[this, AssetConfig, bOriginal]()
				{
					ScriptStyleEdit(AssetConfig,
						{ GET_MEMBER_NAME_CHECKED(UDisplayClusterConfigurationData, StageSettings), GET_MEMBER_NAME_CHECKED(FDisplayClusterConfigurationICVFX_StageSettings, bEnableInnerFrustums) },
						[AssetConfig, bOriginal]() { AssetConfig->StageSettings.bEnableInnerFrustums = !bOriginal; });
				},
				[this, AssetConfig, bOriginal]()
				{
					TestEqual(TEXT("Undo reverts the asset"), AssetConfig->StageSettings.bEnableInnerFrustums, bOriginal);
					TestEqual(TEXT("Undo reverts the stage"), GetStageConfig() ? GetStageConfig()->StageSettings.bEnableInnerFrustums : !bOriginal, bOriginal);
				},
				[this, AssetConfig, bOriginal]()
				{
					TestEqual(TEXT("The asset changed"), AssetConfig->StageSettings.bEnableInnerFrustums, !bOriginal);
					TestEqual(TEXT("The stage followed"), GetStageConfig() ? GetStageConfig()->StageSettings.bEnableInnerFrustums : bOriginal, !bOriginal);
					TestTrue(TEXT("The transaction records the stage config (Multi-User replicates it)"),
						DisplayClusterScriptTestUtils::LastTransactionContainsNonTemplateConfigObject(GetStageConfig()));
				});
		});

		It("reach the stage for an EditDefaultsOnly field (Cluster.Sync.RenderSyncPolicy.Type)", [this]()
		{
			UDisplayClusterConfigurationData* AssetConfig = GetAssetConfig();
			UDisplayClusterConfigurationCluster* AssetCluster = AssetConfig ? AssetConfig->Cluster.Get() : nullptr;
			if (AssetCluster == nullptr || GetStageConfig() == nullptr || GetStageConfig()->Cluster == nullptr)
			{
				AddError(TEXT("Missing asset or stage cluster"));
				return;
			}

			const FString Original = AssetCluster->Sync.RenderSyncPolicy.Type;
			const FString NewType = Original == TEXT("ethernet") ? TEXT("none") : TEXT("ethernet");

			DisplayClusterScriptTestUtils::ExpectUndoRedo(*this,
				[this, AssetCluster, NewType]()
				{
					ScriptStyleEdit(AssetCluster,
						{ GET_MEMBER_NAME_CHECKED(UDisplayClusterConfigurationCluster, Sync), GET_MEMBER_NAME_CHECKED(FDisplayClusterConfigurationClusterSync, RenderSyncPolicy),
							GET_MEMBER_NAME_CHECKED(FDisplayClusterConfigurationRenderSyncPolicy, Type) },
						[AssetCluster, NewType]() { AssetCluster->Sync.RenderSyncPolicy.Type = NewType; });
				},
				[this, Original]()
				{
					UDisplayClusterConfigurationCluster* StageCluster = GetStageConfig() ? GetStageConfig()->Cluster.Get() : nullptr;
					TestEqual(TEXT("Undo reverts the stage"), StageCluster ? StageCluster->Sync.RenderSyncPolicy.Type : FString(), Original);
				},
				[this, NewType]()
				{
					UDisplayClusterConfigurationCluster* StageCluster = GetStageConfig() ? GetStageConfig()->Cluster.Get() : nullptr;
					TestEqual(TEXT("The stage followed"), StageCluster ? StageCluster->Sync.RenderSyncPolicy.Type : FString(), NewType);
					TestTrue(TEXT("The transaction records the stage cluster"), DisplayClusterScriptTestUtils::LastTransactionContainsNonTemplateConfigObject(StageCluster));
				});
		});

		It("reach the stage for an EditDefaultsOnly viewport field (ProjectionPolicy)", [this]()
		{
			UDisplayClusterConfigurationViewport* AssetViewport = FindViewport(GetAssetConfig(), TEXT("Node_0"), TEXT("VP_0"));
			if (AssetViewport == nullptr || FindViewport(GetStageConfig(), TEXT("Node_0"), TEXT("VP_0")) == nullptr)
			{
				AddError(TEXT("Missing asset or stage viewport VP_0"));
				return;
			}

			const FString Original = AssetViewport->ProjectionPolicy.Type;
			const FString NewType = Original == TEXT("manual") ? TEXT("camera") : TEXT("manual");

			DisplayClusterScriptTestUtils::ExpectUndoRedo(*this,
				[this, AssetViewport, NewType]()
				{
					ScriptStyleEdit(AssetViewport,
						{ GET_MEMBER_NAME_CHECKED(UDisplayClusterConfigurationViewport, ProjectionPolicy), GET_MEMBER_NAME_CHECKED(FDisplayClusterConfigurationProjection, Type) },
						[AssetViewport, NewType]() { AssetViewport->ProjectionPolicy.Type = NewType; });
				},
				[this, Original]()
				{
					UDisplayClusterConfigurationViewport* StageViewport = FindViewport(GetStageConfig(), TEXT("Node_0"), TEXT("VP_0"));
					TestEqual(TEXT("Undo reverts the stage"), StageViewport ? StageViewport->ProjectionPolicy.Type : FString(), Original);
				},
				[this, NewType]()
				{
					UDisplayClusterConfigurationViewport* StageViewport = FindViewport(GetStageConfig(), TEXT("Node_0"), TEXT("VP_0"));
					TestEqual(TEXT("The stage followed"), StageViewport ? StageViewport->ProjectionPolicy.Type : FString(), NewType);
					TestTrue(TEXT("The transaction records the stage viewport"), DisplayClusterScriptTestUtils::LastTransactionContainsNonTemplateConfigObject(StageViewport));
				});
		});

		It("reach the stage for a nested struct field (Cluster.Network.ConnectRetriesAmount)", [this]()
		{
			UDisplayClusterConfigurationCluster* AssetCluster = GetAssetConfig() ? GetAssetConfig()->Cluster.Get() : nullptr;
			if (AssetCluster == nullptr)
			{
				AddError(TEXT("Missing asset cluster"));
				return;
			}

			const int32 Original = AssetCluster->Network.ConnectRetriesAmount;
			const int32 NewValue = Original + 7;

			DisplayClusterScriptTestUtils::ExpectUndoRedo(*this,
				[this, AssetCluster, NewValue]()
				{
					ScriptStyleEdit(AssetCluster,
						{ GET_MEMBER_NAME_CHECKED(UDisplayClusterConfigurationCluster, Network), GET_MEMBER_NAME_CHECKED(FDisplayClusterConfigurationNetworkSettings, ConnectRetriesAmount) },
						[AssetCluster, NewValue]() { AssetCluster->Network.ConnectRetriesAmount = NewValue; });
				},
				[this, Original]()
				{
					UDisplayClusterConfigurationCluster* StageCluster = GetStageConfig() ? GetStageConfig()->Cluster.Get() : nullptr;
					TestEqual(TEXT("Undo reverts the stage"), StageCluster ? StageCluster->Network.ConnectRetriesAmount : -1, Original);
				},
				[this, NewValue]()
				{
					UDisplayClusterConfigurationCluster* StageCluster = GetStageConfig() ? GetStageConfig()->Cluster.Get() : nullptr;
					TestEqual(TEXT("The stage followed"), StageCluster ? StageCluster->Network.ConnectRetriesAmount : -1, NewValue);
				});
		});

		It("keep a stage's overridden field and follow the others of the same member", [this]()
		{
			UDisplayClusterConfigurationData* AssetConfig = GetAssetConfig();
			UDisplayClusterConfigurationData* StageConfig = GetStageConfig();
			if (AssetConfig == nullptr || StageConfig == nullptr)
			{
				AddError(TEXT("Missing asset or stage config"));
				return;
			}

			// Override one field on the stage
			const bool bAssetInnerFrustums = AssetConfig->StageSettings.bEnableInnerFrustums;
			{
				FScopedTransaction Transaction(NSLOCTEXT("PropagationScriptSpec", "Override", "Override on the stage"));
				StageConfig->Modify();
				StageConfig->StageSettings.bEnableInnerFrustums = !bAssetInnerFrustums;
			}

			// Python writes the whole member (edit_property("stage_settings")) with one changed field; the overridden one is unchanged
			const bool bOriginalFreeze = AssetConfig->StageSettings.bFreezeRenderOuterViewports;
			ScriptStyleEdit(AssetConfig, { GET_MEMBER_NAME_CHECKED(UDisplayClusterConfigurationData, StageSettings) },
				[AssetConfig, bOriginalFreeze]()
				{
					AssetConfig->StageSettings.bFreezeRenderOuterViewports = !bOriginalFreeze;
				},
				/*bMemberOnlyChain*/ true);

			TestEqual(TEXT("The stage follows the field it doesn't override"), StageConfig->StageSettings.bFreezeRenderOuterViewports, !bOriginalFreeze);
			TestEqual(TEXT("The stage keeps the overridden value"), StageConfig->StageSettings.bEnableInnerFrustums, !bAssetInnerFrustums);

			// An asset edit that makes the asset's value equal to the stage's ends the override (the three-way merge can't tell them
			// apart), so the next asset edit of that field reaches the stage
			ScriptStyleEdit(AssetConfig,
				{ GET_MEMBER_NAME_CHECKED(UDisplayClusterConfigurationData, StageSettings), GET_MEMBER_NAME_CHECKED(FDisplayClusterConfigurationICVFX_StageSettings, bEnableInnerFrustums) },
				[AssetConfig, bAssetInnerFrustums]() { AssetConfig->StageSettings.bEnableInnerFrustums = !bAssetInnerFrustums; });
			ScriptStyleEdit(AssetConfig,
				{ GET_MEMBER_NAME_CHECKED(UDisplayClusterConfigurationData, StageSettings), GET_MEMBER_NAME_CHECKED(FDisplayClusterConfigurationICVFX_StageSettings, bEnableInnerFrustums) },
				[AssetConfig, bAssetInnerFrustums]() { AssetConfig->StageSettings.bEnableInnerFrustums = bAssetInnerFrustums; });

			TestEqual(TEXT("The stage follows a field once its value matched the asset's"), StageConfig->StageSettings.bEnableInnerFrustums, bAssetInnerFrustums);
		});

		It("aren't applied twice by the details panel route", [this]()
		{
			UDisplayClusterConfigurationData* AssetConfig = GetAssetConfig();
			if (AssetConfig == nullptr || GetStageConfig() == nullptr)
			{
				AddError(TEXT("Missing asset or stage config"));
				return;
			}

			const bool bOriginal = AssetConfig->StageSettings.bEnableInnerFrustumChromakeyOverlap;

			// ExpectUndoRedo asserts a single transaction
			DisplayClusterScriptTestUtils::ExpectUndoRedo(*this,
				[this, AssetConfig, bOriginal]()
				{
					const bool bSet = DisplayClusterTestUtils::SetBlueprintPropertyValue(AssetConfig, nullptr,
						{ GET_MEMBER_NAME_CHECKED(UDisplayClusterConfigurationData, StageSettings), GET_MEMBER_NAME_CHECKED(FDisplayClusterConfigurationICVFX_StageSettings, bEnableInnerFrustumChromakeyOverlap) },
						!bOriginal);
					TestTrue(TEXT("The details panel set the value"), bSet);
				},
				[this, bOriginal]()
				{
					TestEqual(TEXT("Undo reverts the stage"), GetStageConfig() ? GetStageConfig()->StageSettings.bEnableInnerFrustumChromakeyOverlap : !bOriginal, bOriginal);
				},
				[this, AssetConfig, bOriginal]()
				{
					TestEqual(TEXT("The asset changed"), AssetConfig->StageSettings.bEnableInnerFrustumChromakeyOverlap, !bOriginal);
					TestEqual(TEXT("The stage has the same value"), GetStageConfig() ? GetStageConfig()->StageSettings.bEnableInnerFrustumChromakeyOverlap : bOriginal, !bOriginal);
				});
		});

		It("don't propagate during undo", [this]()
		{
			UDisplayClusterConfigurationData* AssetConfig = GetAssetConfig();
			UDisplayClusterConfigurationData* StageConfig = GetStageConfig();
			if (AssetConfig == nullptr || StageConfig == nullptr || GEditor == nullptr)
			{
				AddError(TEXT("Missing asset or stage config"));
				return;
			}

			const bool bOriginal = AssetConfig->StageSettings.bEnableInnerFrustums;
			ScriptStyleEdit(AssetConfig,
				{ GET_MEMBER_NAME_CHECKED(UDisplayClusterConfigurationData, StageSettings), GET_MEMBER_NAME_CHECKED(FDisplayClusterConfigurationICVFX_StageSettings, bEnableInnerFrustums) },
				[AssetConfig, bOriginal]() { AssetConfig->StageSettings.bEnableInnerFrustums = !bOriginal; });

			const int32 NumTransactions = DisplayClusterScriptTestUtils::GetNumUndoableTransactions();
			TestTrue(TEXT("Undo succeeded"), GEditor->UndoTransaction());
			TestEqual(TEXT("Undo added no transaction"), DisplayClusterScriptTestUtils::GetNumUndoableTransactions(), NumTransactions - 1);
			TestEqual(TEXT("The stage is back to the original"), StageConfig->StageSettings.bEnableInnerFrustums, bOriginal);
		});
	});

	Describe("GetStageConfigOverrides and ResetStageConfigToAsset", [this]()
	{
		It("list and reset an overridden stage value", [this]()
		{
			UDisplayClusterConfigurationData* AssetConfig = GetAssetConfig();
			UDisplayClusterConfigurationData* StageConfig = GetStageConfig();
			if (AssetConfig == nullptr || StageConfig == nullptr || Subsystem == nullptr)
			{
				AddError(TEXT("Missing asset config, stage config or subsystem"));
				return;
			}

			const FString OverridePath = TEXT("StageSettings.bEnableInnerFrustums");
			const TArray<FString> InitialOverrides = Subsystem->GetStageConfigOverrides(Stage);
			if (!InitialOverrides.IsEmpty())
			{
				AddInfo(FString::Printf(TEXT("A new stage differs from its asset at: %s"), *FString::Join(InitialOverrides, TEXT(", "))));
			}
			TestTrue(TEXT("A new stage matches its asset"), InitialOverrides.IsEmpty());

			const bool bAssetValue = AssetConfig->StageSettings.bEnableInnerFrustums;
			{
				FScopedTransaction Transaction(NSLOCTEXT("PropagationScriptSpec", "Override", "Override on the stage"));
				StageConfig->Modify();
				StageConfig->StageSettings.bEnableInnerFrustums = !bAssetValue;
			}

			const TArray<FString> Overrides = Subsystem->GetStageConfigOverrides(Stage);
			TestTrue(FString::Printf(TEXT("The override is listed (%s)"), *FString::Join(Overrides, TEXT(", "))), Overrides.Contains(OverridePath));

			DisplayClusterScriptTestUtils::ExpectUndoRedo(*this,
				[this, OverridePath]()
				{
					TestTrue(TEXT("Reset didn't raise"), CallResetStageConfigToAsset(Stage, { OverridePath }).IsEmpty());
				},
				[StageConfig, bAssetValue, this]()
				{
					TestEqual(TEXT("Undo restores the override"), StageConfig->StageSettings.bEnableInnerFrustums, !bAssetValue);
				},
				[StageConfig, bAssetValue, this]()
				{
					TestEqual(TEXT("The stage has the asset's value"), StageConfig->StageSettings.bEnableInnerFrustums, bAssetValue);
					TestTrue(TEXT("The transaction records the stage config"), DisplayClusterScriptTestUtils::LastTransactionContainsNonTemplateConfigObject(StageConfig));
				});

			TestFalse(TEXT("The override is no longer listed"), Subsystem->GetStageConfigOverrides(Stage).Contains(OverridePath));
		});

		It("lists nested overrides by node and viewport key", [this]()
		{
			UDisplayClusterConfigurationViewport* StageViewport = FindViewport(GetStageConfig(), TEXT("Node_0"), TEXT("VP_0"));
			if (StageViewport == nullptr || Subsystem == nullptr)
			{
				AddError(TEXT("Missing stage viewport or subsystem"));
				return;
			}

			StageViewport->ProjectionPolicy.Parameters.Add(TEXT("PropagationSpecKey"), TEXT("1"));

			const TArray<FString> Overrides = Subsystem->GetStageConfigOverrides(Stage);
			TestTrue(FString::Printf(TEXT("The viewport override is listed (%s)"), *FString::Join(Overrides, TEXT(", "))),
				Overrides.Contains(TEXT("Cluster.Nodes.Node_0.Viewports.VP_0.ProjectionPolicy.Parameters")));
		});

		It("accept C++ names, snake_case names, map keys and array indices", [this]()
		{
			UDisplayClusterConfigurationData* StageConfig = GetStageConfig();
			UDisplayClusterConfigurationViewport* AssetViewport = FindViewport(GetAssetConfig(), TEXT("Node_0"), TEXT("VP_0"));
			UDisplayClusterConfigurationViewport* StageViewport = FindViewport(StageConfig, TEXT("Node_0"), TEXT("VP_0"));
			if (StageConfig == nullptr || AssetViewport == nullptr || StageViewport == nullptr || GetAssetConfig() == nullptr)
			{
				AddError(TEXT("Missing configs or viewports"));
				return;
			}

			// Give both sides one remap region, then override fields on the stage
			AssetViewport->ViewportRemap.RemapRegions.SetNum(1);
			StageViewport->ViewportRemap.RemapRegions.SetNum(1);

			const bool bAssetInnerFrustums = GetAssetConfig()->StageSettings.bEnableInnerFrustums;
			const bool bAssetOverlap = GetAssetConfig()->StageSettings.bEnableInnerFrustumChromakeyOverlap;
			const FString AssetProjectionType = AssetViewport->ProjectionPolicy.Type;
			const bool bAssetFlipH = AssetViewport->ViewportRemap.RemapRegions[0].bFlipH;
			const bool bAssetFlipV = AssetViewport->ViewportRemap.RemapRegions[0].bFlipV;

			StageConfig->StageSettings.bEnableInnerFrustums = !bAssetInnerFrustums;
			StageConfig->StageSettings.bEnableInnerFrustumChromakeyOverlap = !bAssetOverlap;
			StageViewport->ProjectionPolicy.Type = AssetProjectionType + TEXT("_override");
			StageViewport->ViewportRemap.RemapRegions[0].bFlipH = !bAssetFlipH;
			StageViewport->ViewportRemap.RemapRegions[0].bFlipV = !bAssetFlipV;

			const FString Error = CallResetStageConfigToAsset(Stage, {
				TEXT("StageSettings.bEnableInnerFrustums"),
				TEXT("stage_settings.enable_inner_frustum_chromakey_overlap"),
				TEXT("Cluster.Nodes.Node_0.Viewports.VP_0.ProjectionPolicy.Type"),
				TEXT("cluster.nodes.Node_0.viewports.VP_0.viewport_remap.remap_regions[0].flip_h"),
				TEXT("Cluster.Nodes.Node_0.Viewports.VP_0.ViewportRemap.RemapRegions.0.bFlipV") });

			TestTrue(FString::Printf(TEXT("Reset didn't raise (%s)"), *Error), Error.IsEmpty());
			TestEqual(TEXT("C++ name"), StageConfig->StageSettings.bEnableInnerFrustums, bAssetInnerFrustums);
			TestEqual(TEXT("snake_case name"), StageConfig->StageSettings.bEnableInnerFrustumChromakeyOverlap, bAssetOverlap);
			TestEqual(TEXT("Map keys"), StageViewport->ProjectionPolicy.Type, AssetProjectionType);
			TestEqual(TEXT("[index]"), StageViewport->ViewportRemap.RemapRegions[0].bFlipH, bAssetFlipH);
			TestEqual(TEXT(".index"), StageViewport->ViewportRemap.RemapRegions[0].bFlipV, bAssetFlipV);
		});

		It("raise on invalid arguments without recording a transaction", [this]()
		{
			if (Stage == nullptr || Subsystem == nullptr || Blueprint == nullptr || Blueprint->GetGeneratedClass() == nullptr)
			{
				AddError(TEXT("Missing stage, subsystem or asset class"));
				return;
			}

			const int32 NumTransactions = DisplayClusterScriptTestUtils::GetNumUndoableTransactions();
			ADisplayClusterRootActor* AssetDefaultObject = Cast<ADisplayClusterRootActor>(Blueprint->GetGeneratedClass()->GetDefaultObject());
			ADisplayClusterRootActor* NativeRootActor = World ? World->SpawnActor<ADisplayClusterRootActor>() : nullptr;

			struct FRaiseCase
			{
				const TCHAR* What;
				ADisplayClusterRootActor* RootActor;
				TArray<FString> Paths;
				const TCHAR* ExpectedText;
			};

			const TArray<FRaiseCase> Cases = {
				{ TEXT("null stage"), nullptr, { TEXT("StageSettings") }, TEXT("RootActor is null") },
				{ TEXT("asset default object"), AssetDefaultObject, { TEXT("StageSettings") }, TEXT("not a placed stage") },
				{ TEXT("native root actor"), NativeRootActor, { TEXT("StageSettings") }, TEXT("not an instance of an nDisplay asset") },
				{ TEXT("empty paths"), Stage, {}, TEXT("PropertyPaths is empty") },
				{ TEXT("unknown property"), Stage, { TEXT("StageSettings.Nope") }, TEXT("Nope") },
				{ TEXT("unknown map key"), Stage, { TEXT("Cluster.Nodes.Node_9.Host") }, TEXT("Node_9") },
				{ TEXT("out-of-range index"), Stage, { TEXT("Cluster.Nodes.Node_0.Viewports.VP_0.ViewportRemap.RemapRegions[5]") }, TEXT("5") },
				{ TEXT("path ending at a subobject"), Stage, { TEXT("Cluster.Nodes.Node_0") }, TEXT("config object") },
				{ TEXT("one bad path among good ones"), Stage, { TEXT("StageSettings.bEnableInnerFrustums"), TEXT("StageSettings.Nope") }, TEXT("Nope") },
			};

			for (const FRaiseCase& Case : Cases)
			{
				if (Case.RootActor == nullptr && FCString::Strcmp(Case.What, TEXT("null stage")) != 0)
				{
					AddError(FString::Printf(TEXT("Couldn't set up the case: %s"), Case.What));
					continue;
				}

				const FString Error = CallResetStageConfigToAsset(Case.RootActor, Case.Paths);
				TestTrue(FString::Printf(TEXT("ResetStageConfigToAsset raises for %s: '%s' contains '%s'"), Case.What, *Error, Case.ExpectedText), Error.Contains(Case.ExpectedText));
			}

			TestTrue(TEXT("GetStageConfigOverrides raises for a null stage"), CallGetStageConfigOverrides(nullptr).Contains(TEXT("RootActor is null")));
			TestTrue(TEXT("GetStageConfigOverrides raises for a native root actor"), NativeRootActor && CallGetStageConfigOverrides(NativeRootActor).Contains(TEXT("not an instance of an nDisplay asset")));

			TestEqual(TEXT("No transaction was recorded"), DisplayClusterScriptTestUtils::GetNumUndoableTransactions(), NumTransactions);
		});
	});

	Describe("GetUpscalerMethods", [this]()
	{
		It("lists the built-in methods", [this]()
		{
			if (Subsystem == nullptr)
			{
				AddError(TEXT("Missing subsystem"));
				return;
			}

			const TArray<FName> Methods = Subsystem->GetUpscalerMethods();
			TestTrue(TEXT("TSR"), Methods.Contains(FName(TEXT("TSR"))));
			TestTrue(TEXT("Default"), Methods.Contains(FName(TEXT("Default"))));
			TestFalse(TEXT("No _MAX entry"), Methods.ContainsByPredicate([](const FName& Name) { return Name.ToString().EndsWith(TEXT("MAX")); }));
		});
	});
}

#endif
