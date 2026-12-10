// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "Animation/AnimSequence.h"
#include "Animation/BlendSpace.h"
#include "AssetRegistry/AssetData.h"
#include "Curves/CurveFloat.h"
#include "Curves/CurveLinearColor.h"
#include "Curves/CurveVector.h"
#include "Misc/ScopeExit.h"
#include "UAF/AnimNodes/UAFBlendSpacePlayerNode.h"
#include "UAF/AnimNodes/UAFSequencePlayerNode.h"
#include "UAF/AnimNodes/UAFSequenceSamplerNode.h"
#include "UAFAnimNodeDescFactory.h"
#include "UAFAnimTreeValidationTestTypes.h"
#include "UObject/Package.h"

// A unity build merges this suite's test files into one translation unit, where an anonymous namespace
// does not keep names apart. This file's own namespace keeps its helpers apart from those of the sibling files.
namespace UE::UAF::AnimNode::Tests::DescFactory
{
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimNodeDescFactory_IsAssetAllowed, "Animation.UAF.AnimNode.DescFactory.IsAssetAllowed", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	// An asset picker asks the factory which assets suit the slot it fills. A class registered with a filter must
	// hand the slot to that filter. A class registered with a fixed modifier type must stay out of a slot that
	// allows no modifier, and a class with no registration must never be offered.
	bool FAnimNodeDescFactory_IsAssetAllowed::RunTest(const FString& InParameters)
	{
		// Curve classes stand in for asset classes, because no UAF code registers them
		UCurveFloat* ChosenAsset = NewObject<UCurveFloat>(GetTransientPackage(), NAME_None, RF_Transient);
		UCurveVector* ModifierAsset = NewObject<UCurveVector>(GetTransientPackage(), NAME_None, RF_Transient);

		if (!TestFalse(TEXT("No UAF code registers the stand-in classes"),
			FUAFAnimNodeDataFactory::IsAssetRegistered(UCurveFloat::StaticClass()) || FUAFAnimNodeDataFactory::IsAssetRegistered(UCurveVector::StaticClass())))
		{
			return false;
		}

		TestFalse(TEXT("An unregistered class is never offered"),
			FUAFAnimNodeDataFactory::IsAssetAllowed(FAssetData(ChosenAsset), FUAFAnimNodeDataFactory::FAssetFilterContext()));

		// Records the slot the filter receives, and allows the asset only where modifiers are allowed, the way a Control
		// Rig filter refuses a modifier rig
		FUAFAnimNodeDataFactory::FAssetFilterContext ReceivedContext;
		ReceivedContext.bAllowModifiers = true;
		const FTopLevelAssetPath ChosenClassPath = FUAFAnimNodeDataFactory::RegisterAssetWithChosenDesc(
			FUAFAnimNodeDesc::StaticStruct(),
			UCurveFloat::StaticClass(),
			[](UObject* Object, const FUAFAnimNodeDataFactory::FAssetFilterContext& Context)
			{
				return TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFSequencePlayerNodeDesc>(FUAFSequencePlayerNodeDesc());
			},
			[&ReceivedContext](const FAssetData& AssetData, const FUAFAnimNodeDataFactory::FAssetFilterContext& Context, FText* OutReason)
			{
				ReceivedContext = Context;
				if (!Context.bAllowModifiers && OutReason != nullptr)
				{
					*OutReason = FText::FromString(TEXT("This test asset needs a slot that allows modifiers."));
				}
				return Context.bAllowModifiers;
			});

		const FTopLevelAssetPath ModifierClassPath = FUAFAnimNodeDataFactory::RegisterAsset<FUAFUpgradedTestNodeDesc, UCurveVector>(
			[](UCurveVector* Curve)
			{
				return FUAFUpgradedTestNodeDesc();
			});

		ON_SCOPE_EXIT
		{
			FUAFAnimNodeDataFactory::UnregisterAsset(ChosenClassPath);
			FUAFAnimNodeDataFactory::UnregisterAsset(ModifierClassPath);
		};

		FUAFAnimNodeDataFactory::FAssetFilterContext SlotWithoutModifiers;
		SlotWithoutModifiers.bAllowModifiers = false;

		TestFalse(TEXT("The filter refuses the asset where modifiers are not allowed"), FUAFAnimNodeDataFactory::IsAssetAllowed(FAssetData(ChosenAsset), SlotWithoutModifiers));
		TestFalse(TEXT("The filter receives whether the slot allows modifiers"), ReceivedContext.bAllowModifiers);

		TestTrue(TEXT("The filter allows the asset where modifiers are allowed"),
			FUAFAnimNodeDataFactory::IsAssetAllowed(FAssetData(ChosenAsset), FUAFAnimNodeDataFactory::FAssetFilterContext()));
		TestTrue(TEXT("A fixed modifier type is offered where modifiers are allowed"),
			FUAFAnimNodeDataFactory::IsAssetAllowed(FAssetData(ModifierAsset), FUAFAnimNodeDataFactory::FAssetFilterContext()));
		TestFalse(TEXT("A fixed modifier type is refused where modifiers are not allowed"),
			FUAFAnimNodeDataFactory::IsAssetAllowed(FAssetData(ModifierAsset), SlotWithoutModifiers));

		// A refusal gives the reason of the filter, or of the factory for a fixed type
		FText FilterReason;
		TestFalse(TEXT("The filter refuses the asset and gives a reason"), FUAFAnimNodeDataFactory::IsAssetAllowed(FAssetData(ChosenAsset), SlotWithoutModifiers, &FilterReason));
		TestEqual(TEXT("A refusal by the filter gives the reason of the filter"), FilterReason.ToString(), FString(TEXT("This test asset needs a slot that allows modifiers.")));

		FText FixedTypeReason;
		TestFalse(TEXT("The factory refuses a fixed modifier type and gives a reason"), FUAFAnimNodeDataFactory::IsAssetAllowed(FAssetData(ModifierAsset), SlotWithoutModifiers, &FixedTypeReason));
		TestFalse(TEXT("A refusal of a fixed modifier type gives a reason"), FixedTypeReason.IsEmpty());

		// A caller can reuse the text of an earlier refusal
		FText AllowedReason = FixedTypeReason;
		TestTrue(TEXT("The factory allows a fixed modifier type where modifiers are allowed"), FUAFAnimNodeDataFactory::IsAssetAllowed(FAssetData(ModifierAsset), FUAFAnimNodeDataFactory::FAssetFilterContext(), &AllowedReason));
		TestTrue(TEXT("An allowed asset clears the reason of an earlier refusal"), AllowedReason.IsEmpty());

		TestTrue(TEXT("The reason for a loaded asset of a fixed modifier type is the reason of the factory"),
			FUAFAnimNodeDataFactory::GetAssetRefusedReason(ModifierAsset, SlotWithoutModifiers).EqualTo(FixedTypeReason));
		TestTrue(TEXT("A loaded asset of a fixed modifier type has no reason where modifiers are allowed"),
			FUAFAnimNodeDataFactory::GetAssetRefusedReason(ModifierAsset, FUAFAnimNodeDataFactory::FAssetFilterContext()).IsEmpty());

		// The overload for a loaded asset skips the registry tags where it can, and must still give the same answers
		TestTrue(TEXT("The loaded overload asks the filter, which allows the asset where modifiers are allowed"),
			FUAFAnimNodeDataFactory::IsAssetAllowed(ChosenAsset, FUAFAnimNodeDataFactory::FAssetFilterContext()));
		TestFalse(TEXT("The loaded overload asks the filter, which refuses the asset where modifiers are not allowed"),
			FUAFAnimNodeDataFactory::IsAssetAllowed(ChosenAsset, SlotWithoutModifiers));
		TestTrue(TEXT("The loaded overload offers a fixed modifier type where modifiers are allowed"),
			FUAFAnimNodeDataFactory::IsAssetAllowed(ModifierAsset, FUAFAnimNodeDataFactory::FAssetFilterContext()));
		TestFalse(TEXT("The loaded overload refuses a fixed modifier type where modifiers are not allowed"),
			FUAFAnimNodeDataFactory::IsAssetAllowed(ModifierAsset, SlotWithoutModifiers));
		TestFalse(TEXT("The loaded overload refuses no asset"),
			FUAFAnimNodeDataFactory::IsAssetAllowed(static_cast<const UObject*>(nullptr), FUAFAnimNodeDataFactory::FAssetFilterContext()));

		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimNodeDescFactory_CreateForSlot, "Animation.UAF.AnimNode.DescFactory.CreateForSlot", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	// The asset registry data that a picker filters on can be out of date, so the creation of a descriptor checks
	// the slot again with the loaded asset. A refused asset gives an invalid struct, which leaves the slot as it was.
	bool FAnimNodeDescFactory_CreateForSlot::RunTest(const FString& InParameters)
	{
		UCurveFloat* ChosenAsset = NewObject<UCurveFloat>(GetTransientPackage(), NAME_None, RF_Transient);
		UCurveVector* ModifierAsset = NewObject<UCurveVector>(GetTransientPackage(), NAME_None, RF_Transient);

		if (!TestFalse(TEXT("No UAF code registers the stand-in classes"),
			FUAFAnimNodeDataFactory::IsAssetRegistered(UCurveFloat::StaticClass()) || FUAFAnimNodeDataFactory::IsAssetRegistered(UCurveVector::StaticClass())))
		{
			return false;
		}

		const FTopLevelAssetPath ChosenClassPath = FUAFAnimNodeDataFactory::RegisterAssetWithChosenDesc(
			FUAFAnimNodeDesc::StaticStruct(),
			UCurveFloat::StaticClass(),
			[](UObject* Object, const FUAFAnimNodeDataFactory::FAssetFilterContext& Context)
			{
				// Refuses a slot that allows no modifier. The stand-in makes a player, which the factory itself would
				// accept there, so only this initializer can refuse it
				if (!Context.bAllowModifiers)
				{
					return TInstancedStruct<FUAFAnimNodeDesc>();
				}

				return TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFSequencePlayerNodeDesc>(FUAFSequencePlayerNodeDesc());
			});

		const FTopLevelAssetPath ModifierClassPath = FUAFAnimNodeDataFactory::RegisterAsset<FUAFUpgradedTestNodeDesc, UCurveVector>(
			[](UCurveVector* Curve)
			{
				return FUAFUpgradedTestNodeDesc();
			});

		ON_SCOPE_EXIT
		{
			FUAFAnimNodeDataFactory::UnregisterAsset(ChosenClassPath);
			FUAFAnimNodeDataFactory::UnregisterAsset(ModifierClassPath);
		};

		const TInstancedStruct<FUAFAnimNodeDesc> NoDesc;
		const TInstancedStruct<FUAFAnimNodeDesc> PlayerDesc = TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFSequencePlayerNodeDesc>(FUAFSequencePlayerNodeDesc());

		TestTrue(TEXT("A chosen type is created where modifiers are allowed"),
			FUAFAnimNodeDataFactory::CreateUAFAnimNodeDescFromObjectForSlot(ChosenAsset, PlayerDesc, /*bAllowModifiers*/ true).IsValid());
		TestFalse(TEXT("The initializer refuses a chosen type where modifiers are not allowed"),
			FUAFAnimNodeDataFactory::CreateUAFAnimNodeDescFromObjectForSlot(ChosenAsset, NoDesc, /*bAllowModifiers*/ false).IsValid());

		TestTrue(TEXT("A fixed modifier type is created where modifiers are allowed"),
			FUAFAnimNodeDataFactory::CreateUAFAnimNodeDescFromObjectForSlot(ModifierAsset, NoDesc, /*bAllowModifiers*/ true).IsValid());
		TestFalse(TEXT("A fixed modifier type is refused where modifiers are not allowed"),
			FUAFAnimNodeDataFactory::CreateUAFAnimNodeDescFromObjectForSlot(ModifierAsset, NoDesc, /*bAllowModifiers*/ false).IsValid());

		TestTrue(TEXT("The settings variant keeps allowing modifiers"),
			FUAFAnimNodeDataFactory::CreateUAFAnimNodeDescFromObjectWithSettings(ModifierAsset, PlayerDesc).IsValid());
		return true;
	}
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimNodeDescFactory_CreateForSlotChecksTheResult, "Animation.UAF.AnimNode.DescFactory.CreateForSlotChecksTheResult", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	// The factory, not each initializer, keeps a modifier out of a slot that allows none. A chosen type whose
	// initializer ignores the slot must still be refused there.
	bool FAnimNodeDescFactory_CreateForSlotChecksTheResult::RunTest(const FString& InParameters)
	{
		UCurveLinearColor* ChosenAsset = NewObject<UCurveLinearColor>(GetTransientPackage(), NAME_None, RF_Transient);

		if (!TestFalse(TEXT("No UAF code registers the stand-in class"), FUAFAnimNodeDataFactory::IsAssetRegistered(UCurveLinearColor::StaticClass())))
		{
			return false;
		}

		const FTopLevelAssetPath ChosenClassPath = FUAFAnimNodeDataFactory::RegisterAssetWithChosenDesc(
			FUAFAnimNodeDesc::StaticStruct(),
			UCurveLinearColor::StaticClass(),
			[](UObject* Object, const FUAFAnimNodeDataFactory::FAssetFilterContext& Context)
			{
				return TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFUpgradedTestNodeDesc>(FUAFUpgradedTestNodeDesc());
			});

		ON_SCOPE_EXIT
		{
			FUAFAnimNodeDataFactory::UnregisterAsset(ChosenClassPath);
		};

		const TInstancedStruct<FUAFAnimNodeDesc> NoDesc;
		TestTrue(TEXT("A modifier from a chosen type is created where modifiers are allowed"),
			FUAFAnimNodeDataFactory::CreateUAFAnimNodeDescFromObjectForSlot(ChosenAsset, NoDesc, /*bAllowModifiers*/ true).IsValid());
		TestFalse(TEXT("A modifier from a chosen type is refused where modifiers are not allowed"),
			FUAFAnimNodeDataFactory::CreateUAFAnimNodeDescFromObjectForSlot(ChosenAsset, NoDesc, /*bAllowModifiers*/ false).IsValid());
		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimNodeDescFactory_LoadedAssetFilter, "Animation.UAF.AnimNode.DescFactory.LoadedAssetFilter", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	// A drag hover asks for a loaded asset on every mouse move. A class registered with a filter for a loaded asset
	// must not gather the registry tags for it, and the factory must report the reason that filter gives. A class
	// without a filter for a loaded asset gives the reason of its registry filter.
	bool FAnimNodeDescFactory_LoadedAssetFilter::RunTest(const FString& InParameters)
	{
		UCurveLinearColor* ChosenAsset = NewObject<UCurveLinearColor>(GetTransientPackage(), NAME_None, RF_Transient);
		UCurveFloat* RegistryOnlyAsset = NewObject<UCurveFloat>(GetTransientPackage(), NAME_None, RF_Transient);

		if (!TestFalse(TEXT("No UAF code registers the stand-in classes"),
			FUAFAnimNodeDataFactory::IsAssetRegistered(UCurveLinearColor::StaticClass()) || FUAFAnimNodeDataFactory::IsAssetRegistered(UCurveFloat::StaticClass())))
		{
			return false;
		}

		int32 NumAssetFilterCalls = 0;
		int32 NumLoadedFilterCalls = 0;
		const FText RefusedReason = FText::FromString(TEXT("This test asset needs a slot that allows modifiers."));

		const FTopLevelAssetPath ChosenClassPath = FUAFAnimNodeDataFactory::RegisterAssetWithChosenDesc(
			FUAFAnimNodeDesc::StaticStruct(),
			UCurveLinearColor::StaticClass(),
			[](UObject* Object, const FUAFAnimNodeDataFactory::FAssetFilterContext& Context)
			{
				return TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFSequencePlayerNodeDesc>(FUAFSequencePlayerNodeDesc());
			},
			[&NumAssetFilterCalls, &RefusedReason](const FAssetData& AssetData, const FUAFAnimNodeDataFactory::FAssetFilterContext& Context, FText* OutReason)
			{
				++NumAssetFilterCalls;
				if (!Context.bAllowModifiers && OutReason != nullptr)
				{
					*OutReason = RefusedReason;
				}
				return Context.bAllowModifiers;
			},
			[&NumLoadedFilterCalls, &RefusedReason](const UObject* Asset, const FUAFAnimNodeDataFactory::FAssetFilterContext& Context, FText* OutReason)
			{
				++NumLoadedFilterCalls;
				if (!Context.bAllowModifiers && OutReason != nullptr)
				{
					*OutReason = RefusedReason;
				}
				return Context.bAllowModifiers;
			});

		ON_SCOPE_EXIT
		{
			FUAFAnimNodeDataFactory::UnregisterAsset(ChosenClassPath);
		};

		FUAFAnimNodeDataFactory::FAssetFilterContext SlotWithoutModifiers;
		SlotWithoutModifiers.bAllowModifiers = false;

		TestTrue(TEXT("The loaded overload asks the loaded filter, which allows the asset"), FUAFAnimNodeDataFactory::IsAssetAllowed(ChosenAsset, FUAFAnimNodeDataFactory::FAssetFilterContext()));
		TestFalse(TEXT("The loaded overload asks the loaded filter, which refuses the asset"), FUAFAnimNodeDataFactory::IsAssetAllowed(ChosenAsset, SlotWithoutModifiers));
		TestEqual(TEXT("The loaded overload calls the loaded filter"), NumLoadedFilterCalls, 2);
		TestEqual(TEXT("The loaded overload gathers no registry data"), NumAssetFilterCalls, 0);

		TestTrue(TEXT("The registry overload still asks the registry filter"), FUAFAnimNodeDataFactory::IsAssetAllowed(FAssetData(ChosenAsset), FUAFAnimNodeDataFactory::FAssetFilterContext()));
		TestEqual(TEXT("The registry overload calls the registry filter"), NumAssetFilterCalls, 1);

		TestTrue(TEXT("A refusal gives the reason of the loaded filter"), FUAFAnimNodeDataFactory::GetAssetRefusedReason(ChosenAsset, SlotWithoutModifiers).EqualTo(RefusedReason));
		TestTrue(TEXT("An allowed asset has no refusal reason"), FUAFAnimNodeDataFactory::GetAssetRefusedReason(ChosenAsset, FUAFAnimNodeDataFactory::FAssetFilterContext()).IsEmpty());

		const FText RegistryReason = FText::FromString(TEXT("This test asset needs a slot that allows modifiers, says the registry."));
		const FTopLevelAssetPath RegistryOnlyClassPath = FUAFAnimNodeDataFactory::RegisterAssetWithChosenDesc(
			FUAFAnimNodeDesc::StaticStruct(),
			UCurveFloat::StaticClass(),
			[](UObject* Object, const FUAFAnimNodeDataFactory::FAssetFilterContext& Context)
			{
				return TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFSequencePlayerNodeDesc>(FUAFSequencePlayerNodeDesc());
			},
			[&RegistryReason](const FAssetData& AssetData, const FUAFAnimNodeDataFactory::FAssetFilterContext& Context, FText* OutReason)
			{
				if (!Context.bAllowModifiers && OutReason != nullptr)
				{
					*OutReason = RegistryReason;
				}
				return Context.bAllowModifiers;
			});

		ON_SCOPE_EXIT
		{
			FUAFAnimNodeDataFactory::UnregisterAsset(RegistryOnlyClassPath);
		};

		TestFalse(TEXT("The registry filter refuses the asset without a filter for a loaded asset"), FUAFAnimNodeDataFactory::IsAssetAllowed(RegistryOnlyAsset, SlotWithoutModifiers));
		TestTrue(TEXT("Without a filter for a loaded asset, a refusal gives the reason of the registry filter"), FUAFAnimNodeDataFactory::GetAssetRefusedReason(RegistryOnlyAsset, SlotWithoutModifiers).EqualTo(RegistryReason));
		return true;
	}
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimNodeDescFactory_KeepsTheTypeThatTakesTheAsset, "Animation.UAF.AnimNode.DescFactory.KeepsTheTypeThatTakesTheAsset", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	// A sequence makes a Sequence Player, but a Sequence Sampler takes a sequence too. Picking a sequence for a sampler
	// must leave it a sampler with its settings, and only change its sequence. A node that does not take the asset
	// still becomes the type the asset makes.
	bool FAnimNodeDescFactory_KeepsTheTypeThatTakesTheAsset::RunTest(const FString& InParameters)
	{
		if (!TestTrue(TEXT("The editor module registers sequences and blend spaces"),
			FUAFAnimNodeDataFactory::IsAssetRegistered(UAnimSequence::StaticClass()) && FUAFAnimNodeDataFactory::IsAssetRegistered(UBlendSpace::StaticClass())))
		{
			return false;
		}

		TestTrue(TEXT("A sequence makes a Sequence Player"),
			FUAFAnimNodeDataFactory::GetRegisteredDescType(UAnimSequence::StaticClass()) == FUAFSequencePlayerNodeDesc::StaticStruct());
		TestTrue(TEXT("A Sequence Sampler is not a type that a sequence makes"),
			!FUAFSequenceSamplerNodeDesc::StaticStruct()->IsChildOf(FUAFAnimNodeDataFactory::GetRegisteredDescType(UAnimSequence::StaticClass())));
		TestNull(TEXT("An unregistered class makes no type"), FUAFAnimNodeDataFactory::GetRegisteredDescType(UCurveFloat::StaticClass()));
		TestNull(TEXT("No class makes no type"), FUAFAnimNodeDataFactory::GetRegisteredDescType(nullptr));

		UAnimSequence* FirstSequence = NewObject<UAnimSequence>(GetTransientPackage(), NAME_None, RF_Transient);
		UAnimSequence* SecondSequence = NewObject<UAnimSequence>(GetTransientPackage(), NAME_None, RF_Transient);
		UBlendSpace* BlendSpace = NewObject<UBlendSpace>(GetTransientPackage(), NAME_None, RF_Transient);

		FUAFSequenceSamplerNodeDesc Sampler;
		Sampler.Sequence.SetConstantValue(FirstSequence);
		Sampler.SampleMode = EUAFSequenceSampleMode::Keyframe;
		Sampler.KeyframeIndex = 12;
		const TInstancedStruct<FUAFAnimNodeDesc> SamplerDesc = TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFSequenceSamplerNodeDesc>(Sampler);

		const auto TestKeptSampler = [this, SecondSequence](const TCHAR* What, const TInstancedStruct<FUAFAnimNodeDesc>& Result)
		{
			// An explicit null check rather than TestTrue, which static analysis cannot see through
			const FUAFSequenceSamplerNodeDesc* Kept = Result.GetPtr<FUAFSequenceSamplerNodeDesc>();
			if (Kept == nullptr || Result.GetScriptStruct() != FUAFSequenceSamplerNodeDesc::StaticStruct())
			{
				AddError(FString::Printf(TEXT("%ls: the node stays a Sequence Sampler"), What));
				return;
			}
			TestTrue(*FString::Printf(TEXT("%ls: the sampler takes the new sequence"), What), Kept->Sequence.GetConstantValue() == SecondSequence);
			TestTrue(*FString::Printf(TEXT("%ls: the sampler keeps its settings"), What),
				Kept->SampleMode == EUAFSequenceSampleMode::Keyframe && Kept->KeyframeIndex.GetValue(nullptr) == 12);
		};

		TestKeptSampler(TEXT("A slot that allows modifiers"), FUAFAnimNodeDataFactory::CreateUAFAnimNodeDescFromObjectForSlot(SecondSequence, SamplerDesc, /*bAllowModifiers*/ true));
		TestKeptSampler(TEXT("A slot that allows no modifiers"), FUAFAnimNodeDataFactory::CreateUAFAnimNodeDescFromObjectForSlot(SecondSequence, SamplerDesc, /*bAllowModifiers*/ false));
		TestKeptSampler(TEXT("The settings variant"), FUAFAnimNodeDataFactory::CreateUAFAnimNodeDescFromObjectWithSettings(SecondSequence, SamplerDesc));

		const TInstancedStruct<FUAFAnimNodeDesc> FromBlendSpace = FUAFAnimNodeDataFactory::CreateUAFAnimNodeDescFromObjectWithSettings(BlendSpace, SamplerDesc);
		TestTrue(TEXT("A sampler given an asset it does not take becomes the type the asset makes"),
			FromBlendSpace.GetScriptStruct() == FUAFBlendSpacePlayerNodeDesc::StaticStruct());

		FUAFSequencePlayerNodeDesc Player;
		Player.Sequence = FirstSequence;
		const TInstancedStruct<FUAFAnimNodeDesc> FromPlayer = FUAFAnimNodeDataFactory::CreateUAFAnimNodeDescFromObjectWithSettings(SecondSequence,
			TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFSequencePlayerNodeDesc>(Player));
		const FUAFSequencePlayerNodeDesc* NewPlayer = FromPlayer.GetPtr<FUAFSequencePlayerNodeDesc>();
		TestTrue(TEXT("A player given a sequence stays a player with the new sequence"), NewPlayer != nullptr && NewPlayer->Sequence == SecondSequence);

		const TInstancedStruct<FUAFAnimNodeDesc> NoDesc;
		TestTrue(TEXT("An empty slot given a sequence gets a Sequence Player"),
			FUAFAnimNodeDataFactory::CreateUAFAnimNodeDescFromObjectWithSettings(SecondSequence, NoDesc).GetScriptStruct() == FUAFSequencePlayerNodeDesc::StaticStruct());
		return true;
	}
}

#endif // WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
