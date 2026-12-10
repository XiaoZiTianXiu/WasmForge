// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "CQTest.h"
#include "UAFTestsUtilities.h"

#include "AnimNextTest.h"
#include "AnimNode/RigUnit_RunAnimNode_v2.h"
#include "Animation/AnimSequence.h"
#include "Misc/ScopeExit.h"
#include "Module/AnimNextModule.h"
#include "Module/AnimNextModuleFactory.h"
#include "Module/AnimNextModule_EditorData.h"
#include "ObjectTools.h"
#include "RigVMCore/RigVMStruct.h"
#include "RigVMFunctions/Math/RigVMFunction_MathVector.h"
#include "RigVMModel/RigVMClient.h"
#include "RigVMModel/RigVMController.h"
#include "RigVMModel/Nodes/RigVMUnitNode.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDescEx.h"
#include "UAF/AnimNodes/UAFScalePlayRateNode.h"
#include "UAF/AnimNodes/UAFSequencePlayerNode.h"
#include "UncookedOnlyUtils.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

// A struct pin stores its value on its sub-pins.
// When its property gains HideSubPins, such as FRigUnit_RunAnimNode_v2::AnimNode, a node saved before the change loses its sub-pins on load.
// The pin keeps the value that its sub-pins held.
// RepopulatePinsOnNode runs the same pin rebuild as RefreshAllModels does on load.
TEST_CLASS(FRigVMHideSubPinsUpgradeTests, "Animation.UAF.RigVM.HideSubPinsUpgrade")
{
	TStrongObjectPtr<UUAFSystem> System;
	URigVMController* Controller = nullptr;

	BEFORE_EACH()
	{
		System.Reset(Cast<UUAFSystem>(
			UAFTestsUtilities::CreateFactoryObject(NewObject<UUAFSystemFactory>(GetTransientPackage()), UUAFSystem::StaticClass())));
		ASSERT_THAT(IsNotNull(System.Get()));

		UUAFSystem_EditorData* EditorData = Cast<UUAFSystem_EditorData>(UE::UAF::UncookedOnly::FUtils::GetEditorData(System.Get()));
		IRigVMClientHost* ClientHost = Cast<IRigVMClientHost>(EditorData);
		ASSERT_THAT(IsNotNull(ClientHost));

		Controller = ClientHost->GetControllerByName(TEXT("RigVMGraph"));
		ASSERT_THAT(IsNotNull(Controller));
	}

	AFTER_EACH()
	{
		Controller = nullptr;
		if (UUAFSystem* SystemToDelete = System.Get())
		{
			System.Reset();
			ObjectTools::DeleteSingleObject(SystemToDelete);
		}
		UE::UAF::Tests::FUtils::CleanupAfterTests();
	}

	// Adds or removes HideSubPins on InProperty, and returns whether it had the metadata before.
	static bool SetHideSubPins(FProperty* InProperty, bool bInHideSubPins)
	{
		const bool bHadHideSubPins = InProperty->HasMetaData(FRigVMStruct::HideSubPinsMetaName);
		if (bInHideSubPins)
		{
			InProperty->SetMetaData(FRigVMStruct::HideSubPinsMetaName, FString());
		}
		else
		{
			InProperty->RemoveMetaData(FRigVMStruct::HideSubPinsMetaName);
		}
		return bHadHideSubPins;
	}

	TEST_METHOD(VectorPin_KeepsItsValue_WhenItsSubPinsAreHidden)
	{
		FProperty* Property = FRigVMFunction_MathVectorAdd::StaticStruct()->FindPropertyByName(TEXT("A"));
		ASSERT_THAT(IsNotNull(Property));
		const bool bHadHideSubPins = SetHideSubPins(Property, false);
		ON_SCOPE_EXIT
		{
			SetHideSubPins(Property, bHadHideSubPins);
		};

		URigVMUnitNode* Node = Controller->AddUnitNode(FRigVMFunction_MathVectorAdd::StaticStruct(), TEXT("Execute"), FVector2D::ZeroVector, FString(), false);
		ASSERT_THAT(IsNotNull(Node));
		const FString PinPath = Node->GetName() + TEXT(".A");
		ASSERT_THAT(IsTrue(Controller->SetPinDefaultValue(PinPath, TEXT("(X=1.000000,Y=2.000000,Z=3.000000)"), true, false, false, false)));

		URigVMPin* Pin = Node->FindPin(TEXT("A"));
		ASSERT_THAT(IsNotNull(Pin));
		ASSERT_THAT(AreEqual(3, Pin->GetSubPins().Num()));

		SetHideSubPins(Property, true);
		Controller->RepopulatePinsOnNode(Node, true, true, true);

		Pin = Node->FindPin(TEXT("A"));
		ASSERT_THAT(IsNotNull(Pin));
		ASSERT_THAT(AreEqual(0, Pin->GetSubPins().Num()));

		FVector Value = FVector::ZeroVector;
		TBaseStructure<FVector>::Get()->ImportText(*Pin->GetDefaultValue(), &Value, nullptr, PPF_None, GLog, TEXT("FVector"));
		ASSERT_THAT(AreEqual(FVector(1.0, 2.0, 3.0), Value));
	}

	TEST_METHOD(RunAnimNodePin_KeepsItsAnimNode_WhenItsSubPinsAreHidden)
	{
		FProperty* Property = FRigUnit_RunAnimNode_v2::StaticStruct()->FindPropertyByName(TEXT("AnimNode"));
		ASSERT_THAT(IsNotNull(Property));
		const bool bHadHideSubPins = SetHideSubPins(Property, false);
		ON_SCOPE_EXIT
		{
			SetHideSubPins(Property, bHadHideSubPins);
		};

		URigVMUnitNode* Node = Controller->AddUnitNode(FRigUnit_RunAnimNode_v2::StaticStruct(), TEXT("Execute"), FVector2D::ZeroVector, FString(), false);
		ASSERT_THAT(IsNotNull(Node));

		UPackage* Package = GetTransientPackage();
		TStrongObjectPtr<UAnimSequence> Sequence(NewObject<UAnimSequence>(Package,
			MakeUniqueObjectName(Package, UAnimSequence::StaticClass(), TEXT("RigVMHideSubPinsUpgrade_Sequence")), RF_Transient));

		TInstancedStruct<UE::UAF::FUAFAnimNodeDesc> Player;
		Player.InitializeAs<UE::UAF::FUAFSequencePlayerNodeDesc>();
		Player.GetMutable<UE::UAF::FUAFSequencePlayerNodeDesc>().Sequence = Sequence.Get();
		TArray<TInstancedStruct<UE::UAF::FUAFModifierAnimNodeDesc>> Modifiers;
		Modifiers.Emplace_GetRef().InitializeAs<UE::UAF::FUAFScalePlayRateNodeDesc>();
		const UE::UAF::FUAFAnimNodeDescEx AnimNodeDescEx = UE::UAF::FUAFAnimNodeDescEx::Make(Player, Modifiers);

		FString DefaultValue;
		UE::UAF::FUAFAnimNodeDescEx::StaticStruct()->ExportText(DefaultValue, &AnimNodeDescEx, nullptr, nullptr, PPF_None, nullptr);
		ASSERT_THAT(IsTrue(Controller->SetPinDefaultValue(Node->GetName() + TEXT(".AnimNode"), DefaultValue, true, false, false, false)));

		URigVMPin* Pin = Node->FindPin(TEXT("AnimNode"));
		ASSERT_THAT(IsNotNull(Pin));
		ASSERT_THAT(IsTrue(Pin->GetSubPins().Num() > 0));

		SetHideSubPins(Property, true);
		Controller->RepopulatePinsOnNode(Node, true, true, true);

		Pin = Node->FindPin(TEXT("AnimNode"));
		ASSERT_THAT(IsNotNull(Pin));
		ASSERT_THAT(AreEqual(0, Pin->GetSubPins().Num()));

		UE::UAF::FUAFAnimNodeDescEx Loaded;
		UE::UAF::FUAFAnimNodeDescEx::StaticStruct()->ImportText(*Pin->GetDefaultValue(), &Loaded, nullptr, PPF_None, GLog, TEXT("FUAFAnimNodeDescEx"));

		const UE::UAF::FUAFSequencePlayerNodeDesc* LoadedPlayer = Loaded.GetBase().GetPtr<UE::UAF::FUAFSequencePlayerNodeDesc>();
		ASSERT_THAT(IsNotNull(LoadedPlayer));
		ASSERT_THAT(AreEqual(static_cast<UObject*>(Sequence.Get()), static_cast<UObject*>(LoadedPlayer->Sequence.Get())));
		ASSERT_THAT(AreEqual(1, Loaded.GetModifiers().Num()));
	}
};

#endif // WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
