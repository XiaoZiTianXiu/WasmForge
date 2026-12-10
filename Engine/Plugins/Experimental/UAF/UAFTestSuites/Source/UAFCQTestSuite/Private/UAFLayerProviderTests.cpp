// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS
#if WITH_EDITOR

#include "CQTest.h"

#include "AnimNode/UAFRunAnimNodeComponent.h"
#include "AnimNodes/UAFCacheLayerInputNode.h"
#include "AnimNodes/UAFLayerAnimNode.h"
#include "AnimNodes/UAFReadCachedLayerInputNode.h"
#include "AssetRegistry/AssetData.h"
#include "Layers/UAFBaseLayer.h"
#include "Layers/UAFExternalPoseProvider.h"
#include "Layers/UAFLayer.h"
#include "Layers/UAFLayerAssetProvider.h"
#include "Layers/UAFLayerContentProviderBase.h"
#include "Layers/UAFLayerDefaultBlendProvider.h"
#include "Layers/UAFMontageProvider.h"
#include "LayeringUncookedOnlyTypes.h"
#include "Logging/TokenizedMessage.h"
#include "Misc/AssertionMacros.h"
#include "RigVMCompiler/RigVMCompiler.h"
#include "StructUtils/InstancedStruct.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDesc.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDescEx.h"
#include "UAF/AnimNodeCore/UAFAnimTree.h"
#include "UAF/AnimNodeCore/UAFModifierAnimNodeDesc.h"
#include "UAF/AnimNodes/Montage/UAFMontageSlotNode.h"
#include "UAF/AnimNodes/UAFMakeAndCacheAdditivePoseNode.h"
#include "UAF/AnimNodes/UAFMakeDynamicAdditiveNode.h"
#include "UAF/AnimNodes/UAFSequencePlayerNode.h"
#include "UAF/AnimNodes/UAFUseExternalPoseNode.h"
#include "UAF/AnimNodes/UAFWritePoseToCacheNode.h"
#include "UAF/AnimOps/UAFBlendRotationSpace.h"
#include "UAF/AnimOps/UAFRetargetMethodDesc.h"
#include "UAF/AnimOps/UAFTranslationRetargetAnimOp.h"
#include "UAF/UAFAssetFactory.h"
#include "UAFAnimNodeDescFactory.h"
#include "UAFAnimTreeTestHelpers.h"
#include "UAFAssetDataTests.h"
#include "UAFLayerStack.h"
#include "UAFLayerStack_EditorData.h"
#include "UAFLayerStackFactory.h"
#include "UAFTestsUtilities.h"
#include "UncookedOnlyUtils.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UnrealType.h"
#include "Variables/UAFInputVariableReference.h"

namespace UE::UAF::Tests
{

namespace ExternalPoseProviderHelpers
{
	TInstancedStruct<FUAFLayerContentProviderBase> MakeExternalPoseProvider()
	{
		TInstancedStruct<FUAFLayerContentProviderBase> Provider;
		Provider.InitializeAsScriptStruct(FUAFExternalPoseProvider::StaticStruct());
		return Provider;
	}

	template<typename MemberType>
	MemberType& GetProviderMember(TInstancedStruct<FUAFLayerContentProviderBase>& InProvider, FName InMemberName)
	{
		const FProperty* Property = FUAFExternalPoseProvider::StaticStruct()->FindPropertyByName(InMemberName);
		check(Property != nullptr);
		return *Property->ContainerPtrToValuePtr<MemberType>(InProvider.GetMutableMemory());
	}

	TInstancedStruct<FUAFModifierAnimNodeDesc> MakeModifier(const UScriptStruct* InModifierStruct)
	{
		TInstancedStruct<FUAFModifierAnimNodeDesc> Modifier;
		Modifier.InitializeAsScriptStruct(InModifierStruct);
		return Modifier;
	}

	// Compile settings that collect what the provider reports rather than letting it reach the message log,
	// so a test can assert on the exact diagnostics a compile would surface to the author.
	struct FCompileReportScope
	{
		FCompileReportScope()
		{
			Settings.ASTSettings.ReportDelegate.BindRaw(this, &FCompileReportScope::OnReport);
		}

		FCompileReportScope(const FCompileReportScope&) = delete;
		FCompileReportScope& operator=(const FCompileReportScope&) = delete;

		FRigVMCompileSettings Settings;
		TArray<FString> Errors;
		TArray<FString> Warnings;

	private:
		void OnReport(EMessageSeverity::Type InSeverity, UObject* /*InSubject*/, const FString& InMessage)
		{
			if (InSeverity == EMessageSeverity::Error)
			{
				Errors.Add(InMessage);
			}
			else if (InSeverity == EMessageSeverity::Warning)
			{
				Warnings.Add(InMessage);
			}
		}
	};
}

// The external pose layer is the seam through which a layer stack consumes a pose produced outside of it.
TEST_CLASS(FUAFExternalPoseProviderTests, "Animation.UAF.Layering")
{
	TStrongObjectPtr<UUAFLayer> Layer;

	BEFORE_EACH()
	{
		Layer = TStrongObjectPtr<UUAFLayer>(NewObject<UUAFLayer>(GetTransientPackage()));
		Layer->RenameLayer("ExternalPoseLayer");
	}

	AFTER_EACH()
	{
		Layer.Reset();
	}

	// The authored variable must land on the generated node unchanged, because the node and whoever writes the pose have to agree on the same reference.
	TEST_METHOD(AnimNodeDesc_EmitsUseExternalPoseNodeCarryingTheExternalPoseVariable)
	{
		TInstancedStruct<FUAFLayerContentProviderBase> Provider = ExternalPoseProviderHelpers::MakeExternalPoseProvider();
		const FUAFInputVariableReference InputPoseReference = FUAFRunAnimNodeData::GetInputPoseVariableReference();
		ExternalPoseProviderHelpers::GetProviderMember<FUAFInputVariableReference>(Provider, "ExternalPose") = InputPoseReference;

		ExternalPoseProviderHelpers::FCompileReportScope Reports;
		Layering::FLayerAnimNodeCreationContext Context(Reports.Settings);
		Context.Layer = Layer.Get();

		FUAFAnimNodeDescEx AnimNodeData;
		ASSERT_THAT(IsTrue(Provider.GetMutable().CreateLayerContentAnimNodeDesc(Context, AnimNodeData)));
		ASSERT_THAT(IsTrue(AnimNodeData.IsValid(), TEXT("A configured external pose layer must produce a baked anim node")));

		const FUAFUseExternalPoseNodeDesc* ExternalPoseDesc = AnimNodeData.Get().GetPtr<FUAFUseExternalPoseNodeDesc>();
		ASSERT_THAT(IsNotNull(ExternalPoseDesc, TEXT("The external pose layer must generate a Use External Pose node")));
		ASSERT_THAT(IsTrue(ExternalPoseDesc->InputPose == InputPoseReference,
			TEXT("The authored variable reference must be copied onto the node - the reader and the writer of the pose bind by reference")));

		ASSERT_THAT(AreEqual(0, Reports.Errors.Num(), TEXT("A fully configured layer must compile without errors")));
		ASSERT_THAT(AreEqual(0, Reports.Warnings.Num(), TEXT("A fully configured layer must compile without warnings")));
	}

	// An unset variable is legal authoring: the node falls back to the reference pose at runtime.
	// It must still compile, and it must emit a warning.
	TEST_METHOD(AnimNodeDesc_UnsetExternalPoseStillEmitsNodeAndWarns)
	{
		TInstancedStruct<FUAFLayerContentProviderBase> Provider = ExternalPoseProviderHelpers::MakeExternalPoseProvider();

		ExternalPoseProviderHelpers::FCompileReportScope Reports;
		Layering::FLayerAnimNodeCreationContext Context(Reports.Settings);
		Context.Layer = Layer.Get();

		FUAFAnimNodeDescEx AnimNodeData;
		ASSERT_THAT(IsTrue(Provider.GetMutable().CreateLayerContentAnimNodeDesc(Context, AnimNodeData),
			TEXT("An unset external pose must still compile - the node falls back to the reference pose at runtime")));

		const FUAFUseExternalPoseNodeDesc* ExternalPoseDesc = AnimNodeData.Get().GetPtr<FUAFUseExternalPoseNodeDesc>();
		ASSERT_THAT(IsNotNull(ExternalPoseDesc, TEXT("An unset external pose must still generate a Use External Pose node")));
		ASSERT_THAT(IsTrue(ExternalPoseDesc->InputPose.IsNone(), TEXT("The node's variable reference must stay unset")));
		ASSERT_THAT(IsTrue(Reports.Warnings.Num() > 0, TEXT("An unset external pose must warn")));
	}

	// Retargeting is chosen on the layer but applied by the node, so the authored method has to survive the hand off.
	TEST_METHOD(AnimNodeDesc_CarriesRetargetMethod)
	{
		TInstancedStruct<FUAFLayerContentProviderBase> Provider = ExternalPoseProviderHelpers::MakeExternalPoseProvider();
		ExternalPoseProviderHelpers::GetProviderMember<FUAFInputVariableReference>(Provider, "ExternalPose") = FUAFRunAnimNodeData::GetInputPoseVariableReference();
		ExternalPoseProviderHelpers::GetProviderMember<TInstancedStruct<FUAFRetargetMethodDesc>>(Provider, "RetargetMethod")
			.InitializeAsScriptStruct(FUAFTranslationRetargetMethodDesc::StaticStruct());

		ExternalPoseProviderHelpers::FCompileReportScope Reports;
		Layering::FLayerAnimNodeCreationContext Context(Reports.Settings);
		Context.Layer = Layer.Get();

		FUAFAnimNodeDescEx AnimNodeData;
		ASSERT_THAT(IsTrue(Provider.GetMutable().CreateLayerContentAnimNodeDesc(Context, AnimNodeData)));

		const FUAFUseExternalPoseNodeDesc* ExternalPoseDesc = AnimNodeData.Get().GetPtr<FUAFUseExternalPoseNodeDesc>();
		ASSERT_THAT(IsNotNull(ExternalPoseDesc, TEXT("The external pose layer must generate a Use External Pose node")));
		ASSERT_THAT(IsTrue(ExternalPoseDesc->RetargetMethod.GetScriptStruct() == FUAFTranslationRetargetMethodDesc::StaticStruct(),
			TEXT("The authored retarget method must be copied onto the node")));
	}

	// An unset method means plain remapping. Leaving it unset must reach the node as unset.
	TEST_METHOD(AnimNodeDesc_LeavesRetargetMethodUnsetForPlainRemapping)
	{
		TInstancedStruct<FUAFLayerContentProviderBase> Provider = ExternalPoseProviderHelpers::MakeExternalPoseProvider();
		ExternalPoseProviderHelpers::GetProviderMember<FUAFInputVariableReference>(Provider, "ExternalPose") = FUAFRunAnimNodeData::GetInputPoseVariableReference();

		ExternalPoseProviderHelpers::FCompileReportScope Reports;
		Layering::FLayerAnimNodeCreationContext Context(Reports.Settings);
		Context.Layer = Layer.Get();

		FUAFAnimNodeDescEx AnimNodeData;
		ASSERT_THAT(IsTrue(Provider.GetMutable().CreateLayerContentAnimNodeDesc(Context, AnimNodeData)));

		const FUAFUseExternalPoseNodeDesc* ExternalPoseDesc = AnimNodeData.Get().GetPtr<FUAFUseExternalPoseNodeDesc>();
		ASSERT_THAT(IsNotNull(ExternalPoseDesc, TEXT("The external pose layer must generate a Use External Pose node")));
		ASSERT_THAT(IsFalse(ExternalPoseDesc->RetargetMethod.IsValid(),
			TEXT("An unset retarget method must stay unset - the node reads that as plain remapping")));
	}

	// Modifiers are authored as a flat list but compiled into a chain.
	// The order is a behavioral contract: swapping two modifiers changes the pose that comes out of the layer.
	TEST_METHOD(AnimNodeDesc_ModifiersWrapTheExternalPoseInAuthoredOrder)
	{
		TInstancedStruct<FUAFLayerContentProviderBase> Provider = ExternalPoseProviderHelpers::MakeExternalPoseProvider();
		ExternalPoseProviderHelpers::GetProviderMember<FUAFInputVariableReference>(Provider, "ExternalPose") = FUAFRunAnimNodeData::GetInputPoseVariableReference();

		TArray<TInstancedStruct<FUAFModifierAnimNodeDesc>>& Modifiers =
			ExternalPoseProviderHelpers::GetProviderMember<TArray<TInstancedStruct<FUAFModifierAnimNodeDesc>>>(Provider, "ModifierNodes");
		Modifiers.Add(ExternalPoseProviderHelpers::MakeModifier(FUAFWritePoseToCacheNodeDesc::StaticStruct()));
		Modifiers.Add(ExternalPoseProviderHelpers::MakeModifier(FUAFMakeAndCacheAdditivePoseNodeDesc::StaticStruct()));

		ExternalPoseProviderHelpers::FCompileReportScope Reports;
		Layering::FLayerAnimNodeCreationContext Context(Reports.Settings);
		Context.Layer = Layer.Get();

		FUAFAnimNodeDescEx AnimNodeData;
		ASSERT_THAT(IsTrue(Provider.GetMutable().CreateLayerContentAnimNodeDesc(Context, AnimNodeData)));

		const FUAFMakeAndCacheAdditivePoseNodeDesc* OuterModifier = AnimNodeData.Get().GetPtr<FUAFMakeAndCacheAdditivePoseNodeDesc>();
		ASSERT_THAT(IsNotNull(OuterModifier, TEXT("The last authored modifier must end up outermost")));

		const FUAFWritePoseToCacheNodeDesc* InnerModifier = OuterModifier->Input.GetPtr<FUAFWritePoseToCacheNodeDesc>();
		ASSERT_THAT(IsNotNull(InnerModifier, TEXT("The first authored modifier must sit between the outer modifier and the external pose")));

		ASSERT_THAT(IsNotNull(InnerModifier->Input.GetPtr<FUAFUseExternalPoseNodeDesc>(),
			TEXT("The Use External Pose node must remain the innermost node of the chain")));
	}

	// There is no trait equivalent of the Use External Pose node, so the provider has to fail.
	TEST_METHOD(Trait_RefusesTraitGeneration)
	{
		TInstancedStruct<FUAFLayerContentProviderBase> Provider = ExternalPoseProviderHelpers::MakeExternalPoseProvider();
		ExternalPoseProviderHelpers::GetProviderMember<FUAFInputVariableReference>(Provider, "ExternalPose") = FUAFRunAnimNodeData::GetInputPoseVariableReference();

		ExternalPoseProviderHelpers::FCompileReportScope Reports;
		Layering::FLayerTraitCreationContext Context(Reports.Settings);
		Context.Layer = Layer.Get();

		ASSERT_THAT(IsNull(Provider.GetMutable().CreateLayerContentTrait(Context),
			TEXT("Trait generation is unsupported and must not produce an output pin")));
	}
};

// Content that consumes its layer input must not depend on when it evaluates that input,
// e.g. an override slot evaluates its fallback after the override while blending back to it.
TEST_CLASS(FUAFLayerContentProviderWithInputTests, "Animation.UAF.Layering")
{
	static constexpr int32 TestLayerIndex = 2;

	// A montage layer reads its layer input by default
	static TInstancedStruct<FUAFLayerContentProviderBase> MakeMontageProvider()
	{
		TInstancedStruct<FUAFLayerContentProviderBase> Provider;
		Provider.InitializeAsScriptStruct(FUAFMontageProvider::StaticStruct());
		return Provider;
	}

	TEST_METHOD(AnimNodeDesc_LayerCachesPreviousLayerOutputAroundItsContent)
	{
		TStrongObjectPtr<UUAFLayer> Layer(NewObject<UUAFLayer>(GetTransientPackage()));
		Layer->RenameLayer("MontageLayer");
		TInstancedStruct<FUAFLayerContentProviderBase> Provider = MakeMontageProvider();

		ExternalPoseProviderHelpers::FCompileReportScope Reports;
		Layering::FLayerAnimNodeCreationContext Context(Reports.Settings);
		Context.Layer = Layer.Get();
		Context.LayerIndex = TestLayerIndex;

		FUAFAnimNodeDescEx AnimNodeData;
		ASSERT_THAT(IsTrue(Provider.GetMutable().CreateLayerContentAnimNodeDesc(Context, AnimNodeData)));

		const Layering::FUAFCacheLayerInputNodeDesc* CacheDesc = AnimNodeData.Get().GetPtr<Layering::FUAFCacheLayerInputNodeDesc>();
		ASSERT_THAT(IsNotNull(CacheDesc, TEXT("The cache node must wrap the content, so it runs before any of the content's AnimOps")));
		ASSERT_THAT(AreEqual(TestLayerIndex, CacheDesc->LayerIndex, TEXT("The cache node must key the pose by the layer that reads it")));

		const FUAFMontageSlotNodeDesc* SlotDesc = CacheDesc->Input.GetPtr<FUAFMontageSlotNodeDesc>();
		ASSERT_THAT(IsNotNull(SlotDesc, TEXT("The montage slot must sit directly inside the cache node")));

		const Layering::FUAFReadCachedLayerInputNodeDesc* ReadDesc = SlotDesc->Input.Get().GetPtr<Layering::FUAFReadCachedLayerInputNodeDesc>();
		ASSERT_THAT(IsNotNull(ReadDesc, TEXT("The slot input must read the cached pose instead of copying the top of the stack")));
		ASSERT_THAT(AreEqual(CacheDesc->LayerIndex, ReadDesc->LayerIndex, TEXT("The reader and the cache node must derive the same key")));

		ASSERT_THAT(AreEqual(0, Reports.Errors.Num()));
	}

	// Without a valid layer index no key can be derived for the cached pose, which must fail the compile instead of producing a broken node
	TEST_METHOD(AnimNodeDesc_InvalidLayerIndexReportsCompileError)
	{
		TStrongObjectPtr<UUAFLayer> Layer(NewObject<UUAFLayer>(GetTransientPackage()));
		Layer->RenameLayer("MontageLayer");
		TInstancedStruct<FUAFLayerContentProviderBase> Provider = MakeMontageProvider();

		ExternalPoseProviderHelpers::FCompileReportScope Reports;
		Layering::FLayerAnimNodeCreationContext Context(Reports.Settings);
		Context.Layer = Layer.Get();

		FUAFAnimNodeDescEx AnimNodeData;
		ASSERT_THAT(IsFalse(Provider.GetMutable().CreateLayerContentAnimNodeDesc(Context, AnimNodeData),
			TEXT("A layer that reads its layer input without a layer index must not compile")));
		ASSERT_THAT(AreEqual(1, Reports.Errors.Num(), TEXT("The invalid layer index must be reported as a compile error")));
	}

	// The base layer caches the pose handed to the layer stack the same way every other layer caches the previous layer output
	TEST_METHOD(AnimNodeDesc_BaseLayerCachesPoseHandedToLayerStack)
	{
		TStrongObjectPtr<UUAFBaseLayer> BaseLayer(NewObject<UUAFBaseLayer>(GetTransientPackage()));
		TInstancedStruct<FUAFLayerContentProviderBase> Provider = MakeMontageProvider();

		ExternalPoseProviderHelpers::FCompileReportScope Reports;
		Layering::FLayerAnimNodeCreationContext Context(Reports.Settings);
		Context.Layer = BaseLayer.Get();
		Context.LayerIndex = 0;

		FUAFAnimNodeDescEx AnimNodeData;
		ASSERT_THAT(IsTrue(Provider.GetMutable().CreateLayerContentAnimNodeDesc(Context, AnimNodeData)));

		const Layering::FUAFCacheLayerInputNodeDesc* CacheDesc = AnimNodeData.Get().GetPtr<Layering::FUAFCacheLayerInputNodeDesc>();
		ASSERT_THAT(IsNotNull(CacheDesc, TEXT("The base layer must wrap its content in a cache node")));
		ASSERT_THAT(AreEqual(0, CacheDesc->LayerIndex, TEXT("The base layer input must be keyed by the base layer index")));

		const FUAFMontageSlotNodeDesc* SlotDesc = CacheDesc->Input.GetPtr<FUAFMontageSlotNodeDesc>();
		ASSERT_THAT(IsNotNull(SlotDesc, TEXT("The montage slot must sit directly inside the cache node")));

		const Layering::FUAFReadCachedLayerInputNodeDesc* ReadDesc = SlotDesc->Input.Get().GetPtr<Layering::FUAFReadCachedLayerInputNodeDesc>();
		ASSERT_THAT(IsNotNull(ReadDesc, TEXT("The base layer must read the cached pose instead of copying the top of the stack")));
		ASSERT_THAT(AreEqual(0, ReadDesc->LayerIndex, TEXT("The reader and the cache node must derive the same key")));
		ASSERT_THAT(AreEqual(0, Reports.Errors.Num()));
	}
};

// The additive space authored on a layer is only honoured at runtime if it reaches the node that makes the dynamic additive.
TEST_CLASS(FUAFLayerAdditiveSpaceTests, "Animation.UAF.Layering")
{
	TStrongObjectPtr<UUAFLayer> Layer;

	// The pose caching settings are protected, authoring goes through the details panel.
	template<typename MemberType>
	MemberType& GetLayerMember(FName InMemberName)
	{
		const FProperty* Property = UUAFLayer::StaticClass()->FindPropertyByName(InMemberName);
		check(Property != nullptr);
		return *Property->ContainerPtrToValuePtr<MemberType>(Layer.Get());
	}

	BEFORE_EACH()
	{
		Layer = TStrongObjectPtr<UUAFLayer>(NewObject<UUAFLayer>(GetTransientPackage()));
		Layer->RenameLayer("AdditiveSourceLayer");

		TInstancedStruct<FUAFLayerContentProviderBase> Provider = ExternalPoseProviderHelpers::MakeExternalPoseProvider();
		ExternalPoseProviderHelpers::GetProviderMember<FUAFInputVariableReference>(Provider, "ExternalPose") = FUAFRunAnimNodeData::GetInputPoseVariableReference();
		Layer->SetLayerContentProvider(Provider);

		// Both names are required for the layer to make a dynamic additive.
		GetLayerMember<FBindableName>("AdditiveLayerCachedPoseName").SetConstantValue("AdditivePose");
		GetLayerMember<FBindableName>("AdditiveCounterCachedPoseName").SetConstantValue("CounterpartPose");
	}

	AFTER_EACH()
	{
		Layer.Reset();
	}

	const FUAFMakeAndCacheAdditivePoseNodeDesc* CompileMakeAndCacheDesc(FUAFAnimNodeDescEx& OutAnimNodeData)
	{
		ExternalPoseProviderHelpers::FCompileReportScope Reports;
		Layering::FLayerAnimNodeCreationContext Context(Reports.Settings);
		Context.Layer = Layer.Get();

		if (!Layer->CreateLayerContentAnimNodeDesc(Context, OutAnimNodeData) || !OutAnimNodeData.IsValid())
		{
			return nullptr;
		}

		return OutAnimNodeData.Get().GetPtr<FUAFMakeAndCacheAdditivePoseNodeDesc>();
	}

	TEST_METHOD(AnimNodeDesc_AdditiveSpaceReachesMakeAndCacheDesc)
	{
		for (const EUAFAdditiveSpace AdditiveSpace : { EUAFAdditiveSpace::Local, EUAFAdditiveSpace::Mesh, EUAFAdditiveSpace::Root })
		{
			GetLayerMember<EUAFAdditiveSpace>("DynamicAdditiveSpace") = AdditiveSpace;

			FUAFAnimNodeDescEx AnimNodeData;
			const FUAFMakeAndCacheAdditivePoseNodeDesc* MakeAndCacheDesc = CompileMakeAndCacheDesc(AnimNodeData);
			ASSERT_THAT(IsNotNull(MakeAndCacheDesc, TEXT("A layer with both additive pose names must make a dynamic additive")));
			ASSERT_THAT(IsTrue(MakeAndCacheDesc->AdditiveSpace == AdditiveSpace, TEXT("The authored additive space must reach the node making the additive")));
		}
	}

	TEST_METHOD(AnimNodeDesc_DefaultLayerCreatesLocalSpaceAdditive)
	{
		FUAFAnimNodeDescEx AnimNodeData;
		const FUAFMakeAndCacheAdditivePoseNodeDesc* MakeAndCacheDesc = CompileMakeAndCacheDesc(AnimNodeData);
		ASSERT_THAT(IsNotNull(MakeAndCacheDesc));
		ASSERT_THAT(IsTrue(MakeAndCacheDesc->AdditiveSpace == EUAFAdditiveSpace::Local, TEXT("Existing layers must keep creating local space additives")));
	}

	// Layers saved with the mesh space bool must keep creating mesh space additives.
	TEST_METHOD(PostLoad_UpgradesDeprecatedMeshSpaceFlag)
	{
		// Deprecated properties keep the saved name without the suffix, so old data loads into them.
		GetLayerMember<bool>("bCreateMeshSpaceAdditive") = true;
		Layer->PostLoad();

		ASSERT_THAT(IsTrue(GetLayerMember<EUAFAdditiveSpace>("DynamicAdditiveSpace") == EUAFAdditiveSpace::Mesh));
		ASSERT_THAT(IsFalse(GetLayerMember<bool>("bCreateMeshSpaceAdditive"), TEXT("The deprecated flag must be cleared once converted")));
	}

	TEST_METHOD(Upgrade_ConvertsDeprecatedMeshSpaceFlagsOnDescs)
	{
		FUAFMakeDynamicAdditiveNodeDesc MakeDynamicAdditiveDesc;
		ASSERT_THAT(IsFalse(MakeDynamicAdditiveDesc.Upgrade({}).IsValid(), TEXT("A descriptor without the deprecated flag holds nothing to convert")));

		MakeDynamicAdditiveDesc.bMeshSpaceAdditive_DEPRECATED = true;
		const TInstancedStruct<FUAFAnimNodeDesc> UpgradedMakeDynamicAdditive = MakeDynamicAdditiveDesc.Upgrade({});
		const FUAFMakeDynamicAdditiveNodeDesc* UpgradedMakeDynamicAdditiveDesc = UpgradedMakeDynamicAdditive.GetPtr<FUAFMakeDynamicAdditiveNodeDesc>();
		ASSERT_THAT(IsNotNull(UpgradedMakeDynamicAdditiveDesc));
		ASSERT_THAT(IsTrue(UpgradedMakeDynamicAdditiveDesc->AdditiveSpace == EUAFAdditiveSpace::Mesh));
		ASSERT_THAT(IsFalse(UpgradedMakeDynamicAdditiveDesc->bMeshSpaceAdditive_DEPRECATED));

		FUAFMakeAndCacheAdditivePoseNodeDesc MakeAndCacheDesc;
		ASSERT_THAT(IsFalse(MakeAndCacheDesc.Upgrade({}).IsValid(), TEXT("A descriptor without the deprecated flag holds nothing to convert")));

		MakeAndCacheDesc.bCreateMeshSpaceAdditive_DEPRECATED = true;
		const TInstancedStruct<FUAFAnimNodeDesc> UpgradedMakeAndCache = MakeAndCacheDesc.Upgrade({});
		const FUAFMakeAndCacheAdditivePoseNodeDesc* UpgradedMakeAndCacheDesc = UpgradedMakeAndCache.GetPtr<FUAFMakeAndCacheAdditivePoseNodeDesc>();
		ASSERT_THAT(IsNotNull(UpgradedMakeAndCacheDesc));
		ASSERT_THAT(IsTrue(UpgradedMakeAndCacheDesc->AdditiveSpace == EUAFAdditiveSpace::Mesh));
		ASSERT_THAT(IsFalse(UpgradedMakeAndCacheDesc->bCreateMeshSpaceAdditive_DEPRECATED));
	}
};

namespace LayerStackHelpers
{
	// The mode is a private property that the details panel edits.
	static void SetGenerationMode(UUAFLayerStack_EditorData& EditorData, Layering::ELayerDataGenerationMode Mode)
	{
		const FProperty* Property = UUAFLayerStack_EditorData::StaticClass()->FindPropertyByName(TEXT("GenerationMode"));
		check(Property != nullptr);
		*Property->ContainerPtrToValuePtr<Layering::ELayerDataGenerationMode>(&EditorData) = Mode;
	}
}

// The picker and SetLayerAsset apply one rule. A class can be known to the anim node factory and to the trait data
// factory, and the filter of the trait data factory can refuse an asset that the anim node factory takes. No class has
// such rules today, so a test class stands in for one
TEST_CLASS(FUAFLayerAssetProviderFilterTests, "Animation.UAF.Layering")
{
	FTopLevelAssetPath TraitDataClassPath;
	FTopLevelAssetPath AnimNodeClassPath;

	BEFORE_EACH()
	{
		TraitDataClassPath = FAssetDataFactory::RegisterAsset<FUAFGraphFactoryAsset_Test, UUAFAssetDataTestObject>(
			TFunction<TInstancedStruct<FUAFGraphFactoryAsset_Test>(const UUAFAssetDataTestObject*)>([](const UUAFAssetDataTestObject*)
				{
					return TInstancedStruct<FUAFGraphFactoryAsset_Test>();
				}),
			[](const FAssetData&)
				{
					return false;
				});

		AnimNodeClassPath = FUAFAnimNodeDataFactory::RegisterAsset<FUAFSequencePlayerNodeDesc, UUAFAssetDataTestObject>(
			[](UUAFAssetDataTestObject*)
				{
					return FUAFSequencePlayerNodeDesc();
				});
	}

	AFTER_EACH()
	{
		FAssetDataFactory::UnregisterAsset(TraitDataClassPath);
		FUAFAnimNodeDataFactory::UnregisterAsset(AnimNodeClassPath);
	}

	TEST_METHOD(CanUseAsLayerAsset_AgreesWithSetLayerAsset_WhenTheTraitDataFilterRefuses)
	{
		struct FCase
		{
			const TCHAR* Name;
			Layering::ELayerDataGenerationMode Mode;
			bool bAllowed;
		};

		// A stack that creates trait data must not take an asset that the trait data factory refuses
		const FCase Cases[] =
		{
			{ TEXT("AnimNodeOnly"), Layering::ELayerDataGenerationMode::AnimNodeOnly, true },
			{ TEXT("TraitAndAnimNode"), Layering::ELayerDataGenerationMode::TraitAndAnimNode, false },
			{ TEXT("TraitOnly"), Layering::ELayerDataGenerationMode::TraitOnly, false },
		};

		UUAFAssetDataTestObject* Asset = NewObject<UUAFAssetDataTestObject>(GetTransientPackage(), NAME_None, RF_Transient);
		const FAssetData AssetData(Asset);

		// The module exports only the provider functions that the test calls, so the test makes the provider through
		// reflection
		const UScriptStruct* ProviderStruct = FindObject<UScriptStruct>(nullptr, TEXT("/Script/UAFLayeringUncookedOnly.UAFLayerAssetProvider"));
		ASSERT_THAT(IsNotNull(ProviderStruct));

		for (const FCase& Case : Cases)
		{
			// SetLayerAsset broadcasts a change, which needs an asset with its editor data, as the factory makes it
			UUAFLayerStack* LayerStack = Cast<UUAFLayerStack>(UAFTestsUtilities::CreateFactoryObject(
				NewObject<UUAFLayerStackFactory>(GetTransientPackage()), UUAFLayerStack::StaticClass(),
				*FString::Printf(TEXT("LayerFilterTest_%s_%s"), Case.Name, *FGuid::NewGuid().ToString())));
			ASSERT_THAT(IsNotNull(LayerStack));
			UUAFLayerStack_EditorData* EditorData = Cast<UUAFLayerStack_EditorData>(UncookedOnly::FUtils::GetEditorData(LayerStack));
			ASSERT_THAT(IsNotNull(EditorData));
			LayerStackHelpers::SetGenerationMode(*EditorData, Case.Mode);
			UUAFLayer* Layer = EditorData->AddDefaultAssetBasedLayer(FAssetData());
			ASSERT_THAT(IsNotNull(Layer));

			ASSERT_THAT(AreEqual(Case.bAllowed, FUAFLayerAssetProvider::CanUseAsLayerAsset(AssetData, EditorData),
				FString::Printf(TEXT("The picker of a %s stack"), Case.Name)));

			FInstancedStruct ProviderInstance;
			ProviderInstance.InitializeAs(ProviderStruct);
			FUAFLayerAssetProvider& Provider = *reinterpret_cast<FUAFLayerAssetProvider*>(ProviderInstance.GetMutableMemory());
			Provider.SetOwningLayer(Layer);
			ASSERT_THAT(AreEqual(Case.bAllowed, Provider.SetLayerAsset(Asset),
				FString::Printf(TEXT("SetLayerAsset in a %s stack"), Case.Name)));
		}

		// Without editor data, the trait data factory decides
		ASSERT_THAT(IsFalse(FUAFLayerAssetProvider::CanUseAsLayerAsset(AssetData, nullptr)));
	}
};

// The layer content is the base of a node list, and the base gets no input pose.
// So a layer refuses an anim tree that only a Modifier Tree node can play, and an anim tree that no node can play.
TEST_CLASS(FUAFLayerAssetProviderTests, "Animation.UAF.Layering")
{
	TEST_METHOD(CanUseAsLayerAsset_RefusesModifierAndInvalidTrees)
	{
		using UE::UAF::EUAFAnimTreeInputKind;

		// A layer stack that creates anim node data, which is the default generation mode.
		UUAFLayerStack* LayerStack = NewObject<UUAFLayerStack>(GetTransientPackage(), NAME_None, RF_Transient);
		UUAFLayerStack_EditorData* EditorData = NewObject<UUAFLayerStack_EditorData>(LayerStack, NAME_None, RF_Transient);
		ASSERT_THAT(IsTrue(EditorData->ShouldCreateAnimNodeData()));

		const FAssetData StandaloneTree(MakeAnimTreeOfKind(EUAFAnimTreeInputKind::Standalone));
		const FAssetData ModifierTree(MakeAnimTreeOfKind(EUAFAnimTreeInputKind::Modifier));
		const FAssetData InvalidTree(MakeAnimTreeOfKind(EUAFAnimTreeInputKind::Invalid));

		ASSERT_THAT(IsTrue(FUAFLayerAssetProvider::CanUseAsLayerAsset(StandaloneTree, EditorData)));
		ASSERT_THAT(IsFalse(FUAFLayerAssetProvider::CanUseAsLayerAsset(ModifierTree, EditorData)));
		ASSERT_THAT(IsFalse(FUAFLayerAssetProvider::CanUseAsLayerAsset(InvalidTree, EditorData)));

		// The trait data factory plays an anim tree in an Anim Tree node too.
		// So the same rule holds for a stack that only creates trait data.
		UUAFLayerStack_EditorData* TraitEditorData = NewObject<UUAFLayerStack_EditorData>(LayerStack, NAME_None, RF_Transient);
		LayerStackHelpers::SetGenerationMode(*TraitEditorData, Layering::ELayerDataGenerationMode::TraitOnly);
		ASSERT_THAT(IsFalse(TraitEditorData->ShouldCreateAnimNodeData()));

		ASSERT_THAT(IsTrue(FUAFLayerAssetProvider::CanUseAsLayerAsset(StandaloneTree, TraitEditorData)));
		ASSERT_THAT(IsFalse(FUAFLayerAssetProvider::CanUseAsLayerAsset(ModifierTree, TraitEditorData)));
		ASSERT_THAT(IsFalse(FUAFLayerAssetProvider::CanUseAsLayerAsset(InvalidTree, TraitEditorData)));

		// The same rule holds without editor data, where the trait data factory also decides.
		ASSERT_THAT(IsTrue(FUAFLayerAssetProvider::CanUseAsLayerAsset(StandaloneTree, nullptr)));
		ASSERT_THAT(IsFalse(FUAFLayerAssetProvider::CanUseAsLayerAsset(ModifierTree, nullptr)));
		ASSERT_THAT(IsFalse(FUAFLayerAssetProvider::CanUseAsLayerAsset(InvalidTree, nullptr)));
	}

	TEST_METHOD(SetLayerAsset_RefusesModifierAndInvalidTrees)
	{
		using UE::UAF::EUAFAnimTreeInputKind;

		// The module exports only the provider functions that the test calls, so the test makes the provider through reflection.
		const UScriptStruct* ProviderStruct = FindObject<UScriptStruct>(nullptr, TEXT("/Script/UAFLayeringUncookedOnly.UAFLayerAssetProvider"));
		ASSERT_THAT(IsNotNull(ProviderStruct));

		UUAFAnimTree* StandaloneTree = MakeAnimTreeOfKind(EUAFAnimTreeInputKind::Standalone);
		UUAFAnimTree* ModifierTree = MakeAnimTreeOfKind(EUAFAnimTreeInputKind::Modifier);
		UUAFAnimTree* InvalidTree = MakeAnimTreeOfKind(EUAFAnimTreeInputKind::Invalid);

		const Layering::ELayerDataGenerationMode Modes[] = { Layering::ELayerDataGenerationMode::AnimNodeOnly, Layering::ELayerDataGenerationMode::TraitOnly };
		for (const Layering::ELayerDataGenerationMode Mode : Modes)
		{
			// SetLayerAsset broadcasts a change, which needs an asset with its editor data, as the factory makes it.
			UUAFLayerStack* LayerStack = Cast<UUAFLayerStack>(UAFTestsUtilities::CreateFactoryObject(
				NewObject<UUAFLayerStackFactory>(GetTransientPackage()), UUAFLayerStack::StaticClass(),
				*FString::Printf(TEXT("LayerAnimTreeTest_%d_%s"), static_cast<int32>(Mode), *FGuid::NewGuid().ToString())));
			ASSERT_THAT(IsNotNull(LayerStack));
			UUAFLayerStack_EditorData* EditorData = Cast<UUAFLayerStack_EditorData>(UncookedOnly::FUtils::GetEditorData(LayerStack));
			ASSERT_THAT(IsNotNull(EditorData));
			LayerStackHelpers::SetGenerationMode(*EditorData, Mode);
			UUAFLayer* Layer = EditorData->AddDefaultAssetBasedLayer(FAssetData());
			ASSERT_THAT(IsNotNull(Layer));

			FInstancedStruct ProviderInstance;
			ProviderInstance.InitializeAs(ProviderStruct);
			FUAFLayerAssetProvider& Provider = *reinterpret_cast<FUAFLayerAssetProvider*>(ProviderInstance.GetMutableMemory());
			Provider.SetOwningLayer(Layer);

			ASSERT_THAT(IsFalse(Provider.SetLayerAsset(ModifierTree), TEXT("SetLayerAsset refuses a modifier tree")));
			ASSERT_THAT(IsFalse(Provider.SetLayerAsset(InvalidTree), TEXT("SetLayerAsset refuses an invalid tree")));
			ASSERT_THAT(IsTrue(Provider.SetLayerAsset(StandaloneTree), TEXT("SetLayerAsset takes a standalone tree")));
		}
	}
};

// The rotation space authored on a layer's Default Blend provider is only honoured at runtime if it reaches the compiled layer.
TEST_CLASS(FUAFDefaultBlendProviderTests, "Animation.UAF.Layering")
{
	TStrongObjectPtr<UUAFLayer> Layer;

	BEFORE_EACH()
	{
		// A new layer starts with a Default Blend provider.
		Layer = TStrongObjectPtr<UUAFLayer>(NewObject<UUAFLayer>(GetTransientPackage()));
		Layer->RenameLayer("BlendLayer");
	}

	AFTER_EACH()
	{
		Layer.Reset();
	}

	FBindableEnum& GetProviderRotationSpace()
	{
		const FProperty* Property = FUAFDefaultBlendProvider::StaticStruct()->FindPropertyByName("BlendRotationSpace");
		check(Property != nullptr);
		return *Property->ContainerPtrToValuePtr<FBindableEnum>(Layer->GetLayerBlendProvider().GetMutableMemory());
	}

	// Unset when the provider fails to create the layer desc.
	TOptional<EUAFBlendRotationSpace> CompileRotationSpace()
	{
		ExternalPoseProviderHelpers::FCompileReportScope Reports;
		Layering::FLayerAnimNodeCreationContext Context(Reports.Settings);
		Context.Layer = Layer.Get();

		TInstancedStruct<Layering::FUAFDefaultLayerNodeDesc> LayerDesc;
		if (!Layer->GetLayerBlendProvider().GetMutable().CreateLayerBlendAnimNodeDesc(Context, LayerDesc) || !LayerDesc.IsValid())
		{
			return {};
		}
		return LayerDesc.Get().LayerProperties.BlendRotationSpace.GetConstantValue<EUAFBlendRotationSpace>();
	}

	TEST_METHOD(AnimNodeDesc_BlendRotationSpaceReachesLayerProperties)
	{
		for (const EUAFBlendRotationSpace RotationSpace : { EUAFBlendRotationSpace::Local, EUAFBlendRotationSpace::Mesh, EUAFBlendRotationSpace::Root })
		{
			GetProviderRotationSpace() = FBindableEnum(RotationSpace);
			const TOptional<EUAFBlendRotationSpace> Compiled = CompileRotationSpace();
			ASSERT_THAT(IsTrue(Compiled.IsSet(), TEXT("A Default Blend provider must create a layer desc")));
			ASSERT_THAT(IsTrue(Compiled.GetValue() == RotationSpace, TEXT("The authored rotation space must reach the compiled layer")));
		}
	}

	TEST_METHOD(AnimNodeDesc_DefaultLayerBlendsInAutoSpace)
	{
		const TOptional<EUAFBlendRotationSpace> Compiled = CompileRotationSpace();
		ASSERT_THAT(IsTrue(Compiled.IsSet(), TEXT("A Default Blend provider must create a layer desc")));
		ASSERT_THAT(IsTrue(Compiled.GetValue() == EUAFBlendRotationSpace::Auto, TEXT("Existing layers must keep blending in Auto")));
	}
};

} // namespace UE::UAF::Tests

#endif // WITH_EDITOR
#endif // WITH_DEV_AUTOMATION_TESTS
