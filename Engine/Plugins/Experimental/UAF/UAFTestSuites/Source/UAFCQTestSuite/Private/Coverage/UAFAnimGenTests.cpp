// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

// Coverage tests for AnimGen + UAFAnimGen. Pre-training checks only: nothing here needs a GPU or a trained network.

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "CQTest.h"

#include "AnimNextTest.h"
#include "AnimGenBehavior.h"
#include "AnimGenControl.h"
#include "Animation/TrajectoryTypes.h"
#include "UObject/StrongObjectPtr.h"
#include "Factories/Factory.h"
#include "Interfaces/IPluginManager.h"
#include "Modules/ModuleManager.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDesc.h"
#include "UObject/UObjectIterator.h"

namespace UE::UAF::Coverage::AnimGen
{
	// Finds the editor factory whose SupportedClass is InClass
	inline UFactory* FindFactoryFor(const UClass* InClass)
	{
		for (TObjectIterator<UClass> It; It; ++It)
		{
			if (It->IsChildOf(UFactory::StaticClass()) && !It->HasAnyClassFlags(CLASS_Abstract))
			{
				UFactory* Factory = It->GetDefaultObject<UFactory>();
				if (Factory != nullptr && Factory->GetSupportedClass() == InClass)
				{
					return Factory;
				}
			}
		}
		return nullptr;
	}
}

TEST_CLASS(FUAFAnimGenTests, "Animation.UAF.Coverage.AnimGen")
{
	AFTER_EACH()
	{
		UE::UAF::Tests::FUtils::CleanupAfterTests();
	}

	// CovID: G4-069 - AnimGen + AnimGenEditor + UAFAnimGen enable cleanly: plugins enabled, modules loaded, types and
	// asset factories (the "Add" menu entries) registered
	TEST_METHOD(PluginsEnabledModulesLoadedAndTypesRegistered)
	{
		using namespace UE::UAF;
		using namespace UE::UAF::Coverage::AnimGen;

		for (const TCHAR* PluginName : { TEXT("AnimGen"), TEXT("UAFAnimGen"), TEXT("AnimDatabase") })
		{
			const TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(PluginName);
			ASSERT_THAT(IsTrue(Plugin.IsValid() && Plugin->IsEnabled(), FString::Printf(TEXT("Plugin %s is enabled"), PluginName)));
		}

		for (const TCHAR* ModuleName : { TEXT("AnimGen"), TEXT("AnimGenEditor"), TEXT("UAFAnimGen") })
		{
			ASSERT_THAT(IsTrue(FModuleManager::Get().IsModuleLoaded(ModuleName), FString::Printf(TEXT("Module %s is loaded"), ModuleName)));
		}

		// UAFAnimGen's anim node is a UAF anim node desc
		const UScriptStruct* ControllerNode = FindObject<UScriptStruct>(nullptr, TEXT("/Script/UAFAnimGen.UAFAnimGenControllerNodeDesc"));
		ASSERT_THAT(IsNotNull(ControllerNode, TEXT("FUAFAnimGenControllerNodeDesc is registered")));
		ASSERT_THAT(IsTrue(ControllerNode->IsChildOf(FUAFAnimNodeDesc::StaticStruct()), TEXT("AnimGen Controller is a UAF anim node")));

		// Each AnimGen asset type has a creatable editor factory
		for (const TCHAR* ClassPath : { TEXT("/Script/AnimGen.AnimGenAutoEncoder"), TEXT("/Script/AnimGen.AnimGenController"), TEXT("/Script/AnimDatabase.AnimDatabase") })
		{
			const UClass* AssetClass = FindObject<UClass>(nullptr, ClassPath);
			ASSERT_THAT(IsNotNull(AssetClass, FString::Printf(TEXT("%s is registered"), ClassPath)));
			UFactory* Factory = FindFactoryFor(AssetClass);
			ASSERT_THAT(IsNotNull(Factory, FString::Printf(TEXT("%s has an editor factory"), ClassPath)));
			ASSERT_THAT(IsTrue(Factory->CanCreateNew() && Factory->ShouldShowInNewMenu(), FString::Printf(TEXT("%s can be created from the Add menu"), ClassPath)));
		}
	}

	// CovID: G4-086 - Make Control Object + Make Trajectory Follow Behavior Control build a non-empty control every frame that
	// matches the Trajectory Follow behaviour's schema (the half of the row that needs no trained network); a control built
	// for a different behaviour (Move to Target) does not match it (the precondition of the G4-087 freeze)
	TEST_METHOD(MakeTrajectoryFollowControlEachFrameMatchesBehaviorSchema)
	{
		TStrongObjectPtr<UAnimGenBehavior_TrajectoryFollow> Behavior(NewObject<UAnimGenBehavior_TrajectoryFollow>(GetTransientPackage(), NAME_None, RF_Transient));
		FAnimGenControlSchema Schema = UAnimGenControls::MakeControlSchema();
		const FAnimGenControlSchemaElement SchemaElement = Behavior->SpecifyControl(Schema);
		ASSERT_THAT(IsTrue(UAnimGenControls::IsControlSchemaValid(Schema), TEXT("Trajectory Follow specifies a valid control schema")));

		for (int32 Frame = 0; Frame < 5; ++Frame)
		{
			FTransformTrajectory Trajectory;
			for (int32 Sample = 0; Sample < 8; ++Sample)
			{
				FTransformTrajectorySample& TrajectorySample = Trajectory.Samples.AddDefaulted_GetRef();
				TrajectorySample.TimeInSeconds = -0.5f + 0.25f * Sample;
				TrajectorySample.Position = FVector(100.0 * TrajectorySample.TimeInSeconds + Frame, 0.0, 0.0);
			}

			// Rebuilt from scratch every frame, as the docs require (the node clears the object on read)
			FAnimGenControlObject Object = UAnimGenControls::MakeControlObject();
			const FAnimGenControlObjectElement Element = UAnimGenBehaviorLibrary::MakeTrajectoryFollowBehaviorControl(Object, Trajectory, FTransform::Identity);
			ASSERT_THAT(IsTrue(UAnimGenControls::IsControlObjectValid(Object), FString::Printf(TEXT("Frame %d: control object is non-empty"), Frame)));
			ASSERT_THAT(IsTrue(UAnimGenControls::ValidateControlObjectMatchesSchema(Schema, SchemaElement, Object, Element), FString::Printf(TEXT("Frame %d: control matches the Trajectory Follow schema"), Frame)));
		}

		// The mismatch is reported once per process (UE_ANIMGEN_LOG_ONCE, AnimGenControl.cpp), so a re-run in the same process logs nothing: tolerate either
		TestRunner->AddExpectedMessagePlain(TEXT("ValidateControlObjectMatchesSchema: Control"), EAutomationExpectedMessageFlags::Contains, -1);
		FAnimGenControlObject Mismatched = UAnimGenControls::MakeControlObject();
		const FAnimGenControlObjectElement MismatchedElement = UAnimGenBehaviorLibrary::MakeMoveToTargetBehaviorControl(Mismatched, FVector(100.0, 0.0, 0.0), FVector::ForwardVector, true, FTransform::Identity);
		ASSERT_THAT(IsFalse(UAnimGenControls::ValidateControlObjectMatchesSchema(Schema, SchemaElement, Mismatched, MismatchedElement), TEXT("A Move to Target control does not match the Trajectory Follow schema")));
	}
};

#endif // WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
