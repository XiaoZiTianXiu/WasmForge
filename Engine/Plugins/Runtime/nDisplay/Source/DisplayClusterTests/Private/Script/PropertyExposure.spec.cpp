// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Blueprints/DisplayClusterBlueprint.h"
#include "DisplayClusterConfigurationTypes.h"
#include "DisplayClusterConfigurationTypes_Upscaler.h"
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
#include "UObject/UnrealType.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::DisplayCluster::Script::Tests
{
	/** A registered upscaler whose settings are one float property, for the upscaler EditingData tests. */
	class FPropertyExposureTestUpscaler : public UE::VirtualProduction::IUpscalerModularFeature
	{
	public:
		FPropertyExposureTestUpscaler(const FName& InName, const FName& InSettingName)
			: Name(InName)
			, SettingName(InSettingName)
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
			OutSettings.AddProperty(SettingName, EPropertyBagPropertyType::Float);
			OutSettings.SetValueFloat(SettingName, 0.5f);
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
		FName SettingName;
		FText DisplayName;
	};

	/** Python checks of the properties exposed with PythonReadWrite/PythonReadOnly; sets _p6_failures to the failures. */
	static const TCHAR* const PropertyExposureChecks[] = {
		TEXT("import unreal"),
		TEXT("F = []"),
		TEXT("def chk(n, f):"),
		TEXT("    try:"),
		TEXT("        r = f()"),
		TEXT("        if r is not True:"),
		TEXT("            F.append(n + \": \" + str(r))"),
		TEXT("    except Exception as e:"),
		TEXT("        F.append(n + \": \" + str(e))"),
		TEXT("def sp(o, path, v):"),
		TEXT("    if len(path) == 1:"),
		TEXT("        o.set_editor_property(path[0], v)"),
		TEXT("        return"),
		TEXT("    c = o.get_editor_property(path[0])"),
		TEXT("    sp(c, path[1:], v)"),
		TEXT("    o.set_editor_property(path[0], c)"),
		TEXT("def gp(o, path):"),
		TEXT("    for p in path:"),
		TEXT("        o = o.get_editor_property(p)"),
		TEXT("    return o"),
		TEXT("def rtp(o, path, v):"),
		TEXT("    sp(o, path, v)"),
		TEXT("    g = gp(o, path)"),
		TEXT("    return True if g == v else repr(g)"),
		TEXT("def raises(f):"),
		TEXT("    try:"),
		TEXT("        f()"),
		TEXT("    except Exception:"),
		TEXT("        return True"),
		TEXT("    return \"did not raise\""),
		TEXT("def tile(t):"),
		TEXT("    t.position = unreal.IntPoint(1, 0)"),
		TEXT("    return True if t.position == unreal.IntPoint(1, 0) else repr(t.position)"),
		TEXT("bp = unreal.load_object(None, \"%BLUEPRINT%\")"),
		TEXT("cfg = unreal.get_default_object(bp.generated_class()).current_config_data"),
		TEXT("vp = cfg.get_viewport(\"Node_0\", \"VP_0\")"),
		TEXT("chk(\"render_target_ratio\", lambda: rtp(vp, [\"render_settings\", \"render_target_ratio\"], 0.5))"),
		TEXT("chk(\"render_family_group\", lambda: rtp(vp, [\"render_settings\", \"render_family_group\"], 3))"),
		TEXT("chk(\"custom_postprocess.start\", lambda: rtp(vp, [\"render_settings\", \"custom_postprocess\", \"start\", \"is_enabled\"], True))"),
		TEXT("chk(\"custom_postprocess.final\", lambda: rtp(vp, [\"render_settings\", \"custom_postprocess\", \"final\", \"blend_weight\"], 0.25))"),
		TEXT("chk(\"remap_regions\", lambda: (sp(vp, [\"viewport_remap\", \"remap_regions\"], [unreal.DisplayClusterConfigurationViewport_RemapData()]), len(gp(vp, [\"viewport_remap\", \"remap_regions\"])) == 1)[1])"),
		TEXT("chk(\"allow_render_target_atlasing\", lambda: rtp(cfg, [\"render_frame_settings\", \"allow_render_target_atlasing\"], True))"),
		TEXT("chk(\"should_use_parent_viewport_render_family\", lambda: rtp(cfg, [\"render_frame_settings\", \"should_use_parent_viewport_render_family\"], True))"),
		TEXT("chk(\"view_family_mode readable\", lambda: gp(cfg, [\"render_frame_settings\", \"view_family_mode\"]) is not None)"),
		TEXT("chk(\"enable_outer_viewport_color_grading\", lambda: rtp(cfg, [\"stage_settings\", \"lightcard\", \"enable_outer_viewport_color_grading\"], True))"),
		TEXT("chk(\"lightcard postprocess_blur\", lambda: rtp(cfg, [\"stage_settings\", \"lightcard\", \"render_settings\", \"postprocess_blur\", \"kernel_radius\"], 7))"),
		TEXT("chk(\"lightcard render_family_group\", lambda: rtp(cfg, [\"stage_settings\", \"lightcard\", \"render_settings\", \"advanced_render_settings\", \"render_family_group\"], 2))"),
		TEXT("chk(\"camera custom_postprocess\", lambda: rtp(unreal.DisplayClusterConfigurationICVFX_CameraRenderSettings(), [\"custom_postprocess\", \"override\", \"is_enabled\"], True))"),
		TEXT("chk(\"camera postprocess_blur\", lambda: rtp(unreal.DisplayClusterConfigurationICVFX_CameraRenderSettings(), [\"postprocess_blur\", \"kernel_radius\"], 9))"),
		TEXT("chk(\"camera render_family_group\", lambda: rtp(unreal.DisplayClusterConfigurationICVFX_CameraAdvancedRenderSettings(), [\"render_family_group\"], 4))"),
		TEXT("chk(\"color grading blend_weight\", lambda: rtp(unreal.DisplayClusterConfigurationViewport_ColorGradingRenderingSettings(), [\"blend_weight\"], 0.5))"),
		TEXT("chk(\"path_to_config readable\", lambda: isinstance(cfg.get_editor_property(\"path_to_config\"), str))"),
		TEXT("chk(\"imported_path readable\", lambda: isinstance(cfg.get_editor_property(\"imported_path\"), str))"),
		TEXT("chk(\"imported_path read-only\", lambda: raises(lambda: cfg.set_editor_property(\"imported_path\", \"x\")))"),
		TEXT("chk(\"info.version readable\", lambda: isinstance(gp(cfg, [\"info\", \"version\"]), str))"),
		TEXT("chk(\"host is_visible\", lambda: rtp(unreal.DisplayClusterConfigurationHostDisplayData(), [\"is_visible\"], True))"),
		TEXT("chk(\"host is_unlocked\", lambda: rtp(unreal.DisplayClusterConfigurationHostDisplayData(), [\"is_unlocked\"], True))"),
		TEXT("chk(\"ports\", lambda: rtp(unreal.DisplayClusterConfigurationPrimaryNodePorts(), [\"cluster_events_json\"], 41004))"),
		TEXT("chk(\"diagnostics wrapper\", lambda: hasattr(unreal, \"DisplayClusterConfigurationDiagnostics\"))"),
		TEXT("chk(\"tile output position\", lambda: tile(unreal.DisplayClusterConfigurationMediaUniformTileOutput()))"),
		TEXT("chk(\"tile input position\", lambda: tile(unreal.DisplayClusterConfigurationMediaUniformTileInput()))"),
		TEXT("chk(\"get_upscaler_methods\", lambda: \"TSR\" in [str(m) for m in unreal.get_editor_subsystem(unreal.DisplayClusterConfiguratorEditorSubsystem).get_upscaler_methods()])"),
		TEXT("_p6_failures = F"),
	};

	/** Python that sets the outer viewport upscaling method of the asset with edit_property, as a script would. */
	static const TCHAR* const SetOuterUpscalingMethod[] = {
		TEXT("import unreal"),
		TEXT("bp = unreal.load_object(None, \"%BLUEPRINT%\")"),
		TEXT("cfg = unreal.get_default_object(bp.generated_class()).current_config_data"),
		TEXT("with cfg.edit_property(\"stage_settings\") as e:"),
		TEXT("    u = e.value.get_editor_property(\"outer_viewport_upscaler_settings\")"),
		TEXT("    u.set_editor_property(\"method_name\", \"%METHOD%\")"),
		TEXT("    e.value.set_editor_property(\"outer_viewport_upscaler_settings\", u)"),
		TEXT("_p6_failures = []"),
	};

	/** Python that sets the projection policy type and parameters of the asset's viewport, as a script would. */
	static const TCHAR* const SetProjectionPolicy[] = {
		TEXT("import unreal"),
		TEXT("bp = unreal.load_object(None, \"%BLUEPRINT%\")"),
		TEXT("cfg = unreal.get_default_object(bp.generated_class()).current_config_data"),
		TEXT("vp = cfg.get_viewport(\"Node_0\", \"VP_0\")"),
		TEXT("pp = vp.get_editor_property(\"projection_policy\")"),
		TEXT("pp.set_editor_property(\"type\", \"%TYPE%\")"),
		TEXT("pp.set_editor_property(\"parameters\", {\"%KEY%\": \"%VALUE%\"})"),
		TEXT("vp.set_editor_property(\"projection_policy\", pp)"),
		TEXT("_p6_failures = []"),
	};

	/** A Python expression that runs Lines (no single quotes or backslashes) and evaluates to _p6_failures. */
	template <int32 NumLines>
	static FString MakePythonExpression(const TCHAR* const (&Lines)[NumLines], const TMap<FString, FString>& Replacements)
	{
		FString Code;
		for (int32 Index = 0; Index < NumLines; ++Index)
		{
			Code += Index > 0 ? TEXT("\\n") : TEXT("");
			Code += Lines[Index];
		}

		for (const TPair<FString, FString>& Replacement : Replacements)
		{
			Code.ReplaceInline(*Replacement.Key, *Replacement.Value, ESearchCase::CaseSensitive);
		}

		return FString::Printf(TEXT("(exec('%s', globals()), globals().get('_p6_failures'))[1]"), *Code);
	}
}

BEGIN_DEFINE_SPEC(FPropertyExposureScriptSpec, "DisplayCluster.Script.PropertyExposure", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

	UDisplayClusterBlueprint* Blueprint = nullptr;
	UWorld* World = nullptr;
	ADisplayClusterRootActor* Stage = nullptr;
	TUniquePtr<UE::DisplayCluster::Script::Tests::FPropertyExposureTestUpscaler> UpscalerA;
	TUniquePtr<UE::DisplayCluster::Script::Tests::FPropertyExposureTestUpscaler> UpscalerB;

	/** Runs a Python expression that evaluates to a list of failures; skips (with a warning) when Python isn't available. */
	void ExpectNoPythonFailures(const TCHAR* What, const FString& Expression);

	/** Sets MethodName of the asset's outer viewport upscaler settings the way the details panel's script equivalent does: PreEditChange, set, PostEditChangeChainProperty with the full chain. */
	void SetOuterUpscalingMethodInCpp(const FName& MethodName);

	/** Whether a bag has a property named Name. */
	static bool BagHas(const FInstancedPropertyBag& Bag, const FName& Name)
	{
		return Bag.FindPropertyDescByName(Name) != nullptr;
	}

END_DEFINE_SPEC(FPropertyExposureScriptSpec)

void FPropertyExposureScriptSpec::ExpectNoPythonFailures(const TCHAR* What, const FString& Expression)
{
	FString Result;
	bool bPythonAvailable = false;
	const bool bSucceeded = DisplayClusterScriptTestUtils::EvaluatePython(Expression, Result, bPythonAvailable);
	if (!bPythonAvailable)
	{
		AddWarning(FString::Printf(TEXT("Python isn't available; skipped: %s"), What));
		return;
	}

	if (TestTrue(FString::Printf(TEXT("The Python check ran: %s"), What), bSucceeded))
	{
		TestEqual(FString::Printf(TEXT("No Python failures: %s"), What), Result, FString(TEXT("[]")));
	}
}

void FPropertyExposureScriptSpec::SetOuterUpscalingMethodInCpp(const FName& MethodName)
{
	UDisplayClusterConfigurationData* AssetConfig = Blueprint ? Blueprint->GetOrLoadConfig() : nullptr;
	if (AssetConfig == nullptr)
	{
		AddError(TEXT("Missing asset config"));
		return;
	}

	FProperty* StageSettingsProperty = FindFProperty<FProperty>(UDisplayClusterConfigurationData::StaticClass(), GET_MEMBER_NAME_CHECKED(UDisplayClusterConfigurationData, StageSettings));
	FProperty* UpscalerProperty = FindFProperty<FProperty>(FDisplayClusterConfigurationICVFX_StageSettings::StaticStruct(), GET_MEMBER_NAME_CHECKED(FDisplayClusterConfigurationICVFX_StageSettings, OuterViewportUpscalerSettings));
	FProperty* MethodNameProperty = FindFProperty<FProperty>(FDisplayClusterConfigurationUpscalerSettings::StaticStruct(), GET_MEMBER_NAME_CHECKED(FDisplayClusterConfigurationUpscalerSettings, MethodName));
	if (StageSettingsProperty == nullptr || UpscalerProperty == nullptr || MethodNameProperty == nullptr)
	{
		AddError(TEXT("Missing upscaler properties"));
		return;
	}

	FEditPropertyChain PropertyChain;
	PropertyChain.AddTail(StageSettingsProperty);
	PropertyChain.AddTail(UpscalerProperty);
	PropertyChain.AddTail(MethodNameProperty);
	PropertyChain.SetActiveMemberPropertyNode(StageSettingsProperty);
	PropertyChain.SetActivePropertyNode(MethodNameProperty);

	FScopedTransaction Transaction(NSLOCTEXT("PropertyExposureScriptSpec", "SetMethod", "Set upscaling method"));
	AssetConfig->PreEditChange(PropertyChain);
	AssetConfig->StageSettings.OuterViewportUpscalerSettings.MethodName = MethodName;
	FPropertyChangedEvent ChangedEvent(MethodNameProperty, EPropertyChangeType::ValueSet);
	FPropertyChangedChainEvent ChainEvent(PropertyChain, ChangedEvent);
	AssetConfig->PostEditChangeChainProperty(ChainEvent);
}

void FPropertyExposureScriptSpec::Define()
{
	using UE::DisplayCluster::Script::Tests::FPropertyExposureTestUpscaler;

	static const FName UpscalerAName(TEXT("PropertyExposureTestUpscalerA"));
	static const FName UpscalerBName(TEXT("PropertyExposureTestUpscalerB"));
	static const FName SettingAName(TEXT("Sharpness"));
	static const FName SettingBName(TEXT("Strength"));

	BeforeEach([this]()
	{
		UpscalerA = MakeUnique<FPropertyExposureTestUpscaler>(UpscalerAName, SettingAName);
		UpscalerB = MakeUnique<FPropertyExposureTestUpscaler>(UpscalerBName, SettingBName);
		IModularFeatures::Get().RegisterModularFeature(UE::VirtualProduction::IUpscalerModularFeature::ModularFeatureName, UpscalerA.Get());
		IModularFeatures::Get().RegisterModularFeature(UE::VirtualProduction::IUpscalerModularFeature::ModularFeatureName, UpscalerB.Get());

		Blueprint = DisplayClusterScriptTestUtils::CreateTestConfigAsset(1, 1);
		World = DisplayClusterTestUtils::CreateWorld();
		Stage = DisplayClusterScriptTestUtils::PlaceTestStage(World, Blueprint);
	});

	AfterEach([this]()
	{
		DisplayClusterScriptTestUtils::ResetTransactions();

		IModularFeatures::Get().UnregisterModularFeature(UE::VirtualProduction::IUpscalerModularFeature::ModularFeatureName, UpscalerA.Get());
		IModularFeatures::Get().UnregisterModularFeature(UE::VirtualProduction::IUpscalerModularFeature::ModularFeatureName, UpscalerB.Get());
		UpscalerA.Reset();
		UpscalerB.Reset();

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

	Describe("Reflection", [this]()
	{
		It("exposes the bare fields to Python only (no details panel row or Blueprint pin)", [this]()
		{
#if WITH_METADATA
			struct FExpectedField
			{
				const UStruct* Owner;
				FName Name;
				const TCHAR* MetaData;
			};

			const TArray<FExpectedField> Fields = {
				{ FDisplayClusterConfigurationViewport_RenderSettings::StaticStruct(), GET_MEMBER_NAME_CHECKED(FDisplayClusterConfigurationViewport_RenderSettings, RenderTargetRatio), TEXT("PythonReadWrite") },
				{ FDisplayClusterConfigurationViewport_RenderSettings::StaticStruct(), GET_MEMBER_NAME_CHECKED(FDisplayClusterConfigurationViewport_RenderSettings, CustomPostprocess), TEXT("PythonReadWrite") },
				{ FDisplayClusterConfigurationViewport_RenderSettings::StaticStruct(), GET_MEMBER_NAME_CHECKED(FDisplayClusterConfigurationViewport_RenderSettings, RenderFamilyGroup), TEXT("PythonReadWrite") },
				{ FDisplayClusterConfigurationRenderFrame::StaticStruct(), GET_MEMBER_NAME_CHECKED(FDisplayClusterConfigurationRenderFrame, bAllowRenderTargetAtlasing), TEXT("PythonReadWrite") },
				{ FDisplayClusterConfigurationRenderFrame::StaticStruct(), GET_MEMBER_NAME_CHECKED(FDisplayClusterConfigurationRenderFrame, ViewFamilyMode), TEXT("PythonReadWrite") },
				{ FDisplayClusterConfigurationRenderFrame::StaticStruct(), GET_MEMBER_NAME_CHECKED(FDisplayClusterConfigurationRenderFrame, bShouldUseParentViewportRenderFamily), TEXT("PythonReadWrite") },
				{ FDisplayClusterConfigurationViewport_CustomPostprocess::StaticStruct(), GET_MEMBER_NAME_CHECKED(FDisplayClusterConfigurationViewport_CustomPostprocess, Start), TEXT("PythonReadWrite") },
				{ FDisplayClusterConfigurationViewport_CustomPostprocess::StaticStruct(), GET_MEMBER_NAME_CHECKED(FDisplayClusterConfigurationViewport_CustomPostprocess, Override), TEXT("PythonReadWrite") },
				{ FDisplayClusterConfigurationViewport_CustomPostprocess::StaticStruct(), GET_MEMBER_NAME_CHECKED(FDisplayClusterConfigurationViewport_CustomPostprocess, Final), TEXT("PythonReadWrite") },
				{ FDisplayClusterConfigurationViewport_ColorGradingRenderingSettings::StaticStruct(), GET_MEMBER_NAME_CHECKED(FDisplayClusterConfigurationViewport_ColorGradingRenderingSettings, BlendWeight), TEXT("PythonReadWrite") },
				{ FDisplayClusterConfigurationViewport_Remap::StaticStruct(), GET_MEMBER_NAME_CHECKED(FDisplayClusterConfigurationViewport_Remap, RemapRegions), TEXT("PythonReadWrite") },
				{ FDisplayClusterConfigurationICVFX_LightcardSettings::StaticStruct(), GET_MEMBER_NAME_CHECKED(FDisplayClusterConfigurationICVFX_LightcardSettings, bEnableOuterViewportColorGrading), TEXT("PythonReadWrite") },
				{ FDisplayClusterConfigurationICVFX_LightcardRenderSettings::StaticStruct(), GET_MEMBER_NAME_CHECKED(FDisplayClusterConfigurationICVFX_LightcardRenderSettings, PostprocessBlur), TEXT("PythonReadWrite") },
				{ FDisplayClusterConfigurationICVFX_CameraRenderSettings::StaticStruct(), GET_MEMBER_NAME_CHECKED(FDisplayClusterConfigurationICVFX_CameraRenderSettings, PostprocessBlur), TEXT("PythonReadWrite") },
				{ FDisplayClusterConfigurationICVFX_CameraRenderSettings::StaticStruct(), GET_MEMBER_NAME_CHECKED(FDisplayClusterConfigurationICVFX_CameraRenderSettings, CustomPostprocess), TEXT("PythonReadWrite") },
				{ FDisplayClusterConfigurationICVFX_OverlayAdvancedRenderSettings::StaticStruct(), GET_MEMBER_NAME_CHECKED(FDisplayClusterConfigurationICVFX_OverlayAdvancedRenderSettings, RenderFamilyGroup), TEXT("PythonReadWrite") },
				{ FDisplayClusterConfigurationICVFX_CameraAdvancedRenderSettings::StaticStruct(), GET_MEMBER_NAME_CHECKED(FDisplayClusterConfigurationICVFX_CameraAdvancedRenderSettings, RenderFamilyGroup), TEXT("PythonReadWrite") },
				{ UDisplayClusterConfigurationHostDisplayData::StaticClass(), GET_MEMBER_NAME_CHECKED(UDisplayClusterConfigurationHostDisplayData, bIsVisible), TEXT("PythonReadWrite") },
				{ UDisplayClusterConfigurationHostDisplayData::StaticClass(), GET_MEMBER_NAME_CHECKED(UDisplayClusterConfigurationHostDisplayData, bIsUnlocked), TEXT("PythonReadWrite") },
				{ UDisplayClusterConfigurationData::StaticClass(), GET_MEMBER_NAME_CHECKED(UDisplayClusterConfigurationData, PathToConfig), TEXT("PythonReadOnly") },
				{ UDisplayClusterConfigurationData::StaticClass(), GET_MEMBER_NAME_CHECKED(UDisplayClusterConfigurationData, ImportedPath), TEXT("PythonReadOnly") },
			};

			for (const FExpectedField& Field : Fields)
			{
				const FProperty* Property = Field.Owner ? FindFProperty<FProperty>(Field.Owner, Field.Name) : nullptr;
				if (Property == nullptr)
				{
					AddError(FString::Printf(TEXT("No property %s"), *Field.Name.ToString()));
					continue;
				}

				TestTrue(FString::Printf(TEXT("%s has %s"), *Field.Name.ToString(), Field.MetaData), Property->HasMetaData(Field.MetaData));
				TestFalse(FString::Printf(TEXT("%s has no editor or Blueprint flags (Python rejects the metadata otherwise)"), *Field.Name.ToString()),
					Property->HasAnyPropertyFlags(CPF_Edit | CPF_BlueprintVisible | CPF_BlueprintAssignable));
			}

			const FProperty* TilePosition = FindFProperty<FProperty>(FDisplayClusterConfigurationMediaUniformTileOutput::StaticStruct(), GET_MEMBER_NAME_CHECKED(FDisplayClusterConfigurationMediaUniformTileOutput, Position));
			TestTrue(TEXT("Tile position is BlueprintReadWrite"), TilePosition && TilePosition->HasAnyPropertyFlags(CPF_BlueprintVisible) && !TilePosition->HasAnyPropertyFlags(CPF_BlueprintReadOnly));
			TestTrue(TEXT("Ports struct is BlueprintType"), FDisplayClusterConfigurationPrimaryNodePorts::StaticStruct()->GetBoolMetaData(TEXT("BlueprintType")));
			TestTrue(TEXT("Custom postprocess struct is BlueprintType"), FDisplayClusterConfigurationViewport_CustomPostprocess::StaticStruct()->GetBoolMetaData(TEXT("BlueprintType")));
#else
			AddWarning(TEXT("Metadata isn't available in this build"));
#endif
		});
	});

	Describe("Python", [this]()
	{
		It("reads and writes every newly exposed field", [this]()
		{
			if (Blueprint == nullptr)
			{
				AddError(TEXT("Missing asset"));
				return;
			}

			ExpectNoPythonFailures(TEXT("newly exposed fields"),
				UE::DisplayCluster::Script::Tests::MakePythonExpression(UE::DisplayCluster::Script::Tests::PropertyExposureChecks, { { TEXT("%BLUEPRINT%"), Blueprint->GetPathName() } }));
		});

		It("rebuilds the upscaler settings when edit_property changes the method", [this]()
		{
			UDisplayClusterConfigurationData* AssetConfig = Blueprint ? Blueprint->GetOrLoadConfig() : nullptr;
			if (AssetConfig == nullptr)
			{
				AddError(TEXT("Missing asset config"));
				return;
			}

			FString Result;
			bool bPythonAvailable = false;
			DisplayClusterScriptTestUtils::EvaluatePython(TEXT("1"), Result, bPythonAvailable);
			if (!bPythonAvailable)
			{
				AddWarning(TEXT("Python isn't available; skipped the edit_property upscaler check"));
				return;
			}

			auto SetMethod = [this](const FName& MethodName)
			{
				ExpectNoPythonFailures(*FString::Printf(TEXT("set method %s"), *MethodName.ToString()),
					UE::DisplayCluster::Script::Tests::MakePythonExpression(UE::DisplayCluster::Script::Tests::SetOuterUpscalingMethod,
						{ { TEXT("%BLUEPRINT%"), Blueprint->GetPathName() }, { TEXT("%METHOD%"), MethodName.ToString() } }));
			};

			SetMethod(UpscalerAName);
			const FDisplayClusterConfigurationUpscalerSettings& Outer = AssetConfig->StageSettings.OuterViewportUpscalerSettings;
			TestEqual(TEXT("The method is set"), Outer.MethodName, UpscalerAName);
			TestTrue(TEXT("EditingData has upscaler A's settings"), BagHas(Outer.EditingData, SettingAName));

			UDisplayClusterConfigurationClusterNode* Node = AssetConfig->Cluster ? AssetConfig->Cluster->Nodes.FindRef(TEXT("Node_0")).Get() : nullptr;
			UDisplayClusterConfigurationViewport* Viewport = Node ? Node->Viewports.FindRef(TEXT("VP_0")).Get() : nullptr;
			TestTrue(TEXT("The asset's viewport follows the method"), Viewport && Viewport->RenderSettings.UpscalerSettings.MethodName == UpscalerAName
				&& BagHas(Viewport->RenderSettings.UpscalerSettings.EditingData, SettingAName));

			UDisplayClusterConfigurationData* StageConfig = Stage ? Stage->GetConfigData() : nullptr;
			TestTrue(TEXT("The stage follows the method and settings"), StageConfig && StageConfig->StageSettings.OuterViewportUpscalerSettings.MethodName == UpscalerAName
				&& BagHas(StageConfig->StageSettings.OuterViewportUpscalerSettings.EditingData, SettingAName));

			SetMethod(UpscalerBName);
			TestTrue(TEXT("EditingData has upscaler B's settings"), BagHas(Outer.EditingData, SettingBName) && !BagHas(Outer.EditingData, SettingAName));

			SetMethod(TEXT("TSR"));
			TestEqual(TEXT("A built-in method has no settings"), Outer.EditingData.GetNumPropertiesInBag(), 0);
		});
		It("sets a viewport's projection policy type and parameters in one undoable transaction", [this]()
		{
			UDisplayClusterConfigurationData* AssetConfig = Blueprint ? Blueprint->GetOrLoadConfig() : nullptr;
			UDisplayClusterConfigurationClusterNode* Node = AssetConfig && AssetConfig->Cluster ? AssetConfig->Cluster->Nodes.FindRef(TEXT("Node_0")).Get() : nullptr;
			UDisplayClusterConfigurationViewport* Viewport = Node ? Node->Viewports.FindRef(TEXT("VP_0")).Get() : nullptr;
			if (Viewport == nullptr)
			{
				AddError(TEXT("Missing the asset's viewport"));
				return;
			}

			FString Result;
			bool bPythonAvailable = false;
			DisplayClusterScriptTestUtils::EvaluatePython(TEXT("1"), Result, bPythonAvailable);
			if (!bPythonAvailable)
			{
				AddWarning(TEXT("Python isn't available; skipped the projection policy check"));
				return;
			}

			static const FString NewType = TEXT("camera");
			static const FString ParameterKey = TEXT("camera_component");
			static const FString ParameterValue = TEXT("ScriptTestCamera");
			const FDisplayClusterConfigurationProjection OriginalPolicy = Viewport->ProjectionPolicy;
			if (!TestNotEqual(TEXT("The test type differs from the default"), OriginalPolicy.Type, NewType))
			{
				return;
			}

			DisplayClusterScriptTestUtils::ExpectUndoRedo(*this,
				[this]()
				{
					FScopedTransaction Transaction(NSLOCTEXT("PropertyExposureScriptSpec", "SetProjectionPolicy", "Set projection policy"));
					ExpectNoPythonFailures(TEXT("set the projection policy"),
						UE::DisplayCluster::Script::Tests::MakePythonExpression(UE::DisplayCluster::Script::Tests::SetProjectionPolicy,
							{ { TEXT("%BLUEPRINT%"), Blueprint->GetPathName() }, { TEXT("%TYPE%"), NewType }, { TEXT("%KEY%"), ParameterKey }, { TEXT("%VALUE%"), ParameterValue } }));
				},
				[this, Viewport, OriginalPolicy]()
				{
					TestEqual(TEXT("Undo restores the type"), Viewport->ProjectionPolicy.Type, OriginalPolicy.Type);
					TestTrue(TEXT("Undo restores the parameters"), Viewport->ProjectionPolicy.Parameters.OrderIndependentCompareEqual(OriginalPolicy.Parameters));
				},
				[this, Viewport]()
				{
					TestEqual(TEXT("The type is set"), Viewport->ProjectionPolicy.Type, NewType);
					TestEqual(TEXT("The parameter is set"), Viewport->ProjectionPolicy.Parameters.FindRef(ParameterKey), ParameterValue);
					TestEqual(TEXT("The parameters hold only the new entry"), Viewport->ProjectionPolicy.Parameters.Num(), 1);
				});
		});
	});

	Describe("Upscaler settings", [this]()
	{
		It("are rebuilt when MethodName changes, in one undoable transaction", [this]()
		{
			UDisplayClusterConfigurationData* AssetConfig = Blueprint ? Blueprint->GetOrLoadConfig() : nullptr;
			if (AssetConfig == nullptr)
			{
				AddError(TEXT("Missing asset config"));
				return;
			}

			const FName OriginalMethod = AssetConfig->StageSettings.OuterViewportUpscalerSettings.MethodName;
			DisplayClusterScriptTestUtils::ExpectUndoRedo(*this,
				[this]()
				{
					SetOuterUpscalingMethodInCpp(UpscalerAName);
				},
				[this, AssetConfig, OriginalMethod]()
				{
					TestEqual(TEXT("Undo restores the method"), AssetConfig->StageSettings.OuterViewportUpscalerSettings.MethodName, OriginalMethod);
					TestFalse(TEXT("Undo restores the settings"), BagHas(AssetConfig->StageSettings.OuterViewportUpscalerSettings.EditingData, SettingAName));
				},
				[this, AssetConfig]()
				{
					TestTrue(TEXT("EditingData has the method's settings"), BagHas(AssetConfig->StageSettings.OuterViewportUpscalerSettings.EditingData, SettingAName));
				});
		});

		It("keep their values while the method doesn't change", [this]()
		{
			UDisplayClusterConfigurationData* AssetConfig = Blueprint ? Blueprint->GetOrLoadConfig() : nullptr;
			if (AssetConfig == nullptr)
			{
				AddError(TEXT("Missing asset config"));
				return;
			}

			SetOuterUpscalingMethodInCpp(UpscalerAName);
			FDisplayClusterConfigurationUpscalerSettings& Outer = AssetConfig->StageSettings.OuterViewportUpscalerSettings;
			Outer.EditingData.SetValueFloat(SettingAName, 0.9f);

			TestFalse(TEXT("RefreshEditingData keeps a bag of the same method"), Outer.RefreshEditingData());
			const TValueOrError<float, EPropertyBagResult> Value = Outer.EditingData.GetValueFloat(SettingAName);
			TestTrue(TEXT("The value is kept"), Value.HasValue() && FMath::IsNearlyEqual(Value.GetValue(), 0.9f));

			TestTrue(TEXT("RefreshEditingData(true) resets the values"), Outer.RefreshEditingData(true));
			const TValueOrError<float, EPropertyBagResult> ResetValue = Outer.EditingData.GetValueFloat(SettingAName);
			TestTrue(TEXT("The value is the default"), ResetValue.HasValue() && FMath::IsNearlyEqual(ResetValue.GetValue(), 0.5f));
		});

		It("aren't touched for a method that isn't available", [this]()
		{
			FDisplayClusterConfigurationUpscalerSettings Settings;
			Settings.MethodName = UpscalerAName;
			TestTrue(TEXT("Filled for upscaler A"), Settings.RefreshEditingData());

			Settings.MethodName = TEXT("NotARegisteredUpscaler");
			TestFalse(TEXT("An unknown method keeps the bag"), Settings.RefreshEditingData(true));
			TestTrue(TEXT("The bag is unchanged"), BagHas(Settings.EditingData, SettingAName));
		});

		It("lists registered upscalers in GetUpscalerMethods", [this]()
		{
			UDisplayClusterConfiguratorEditorSubsystem* Subsystem = GEditor ? GEditor->GetEditorSubsystem<UDisplayClusterConfiguratorEditorSubsystem>() : nullptr;
			if (Subsystem == nullptr)
			{
				AddError(TEXT("Missing subsystem"));
				return;
			}

			const TArray<FName> Methods = Subsystem->GetUpscalerMethods();
			TestTrue(TEXT("TSR"), Methods.Contains(FName(TEXT("TSR"))));
			TestTrue(TEXT("A registered upscaler"), Methods.Contains(UpscalerAName));
		});
	});
}

#endif
