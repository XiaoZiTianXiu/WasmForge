// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Passes/CompositePassSegmentation.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "NNEModelData.h"
#include "NNERuntimeRDG.h"
#include "Passes/CompositeCorePassProxy.h"
#include "UObject/StrongObjectPtr.h"

namespace UE::Composite::Tests::Segmentation
{

// No runtime or model weights are needed to verify cache ownership and invalidation.
class FTestModelInstance : public UE::NNE::IModelInstanceRDG
{
public:
	TConstArrayView<UE::NNE::FTensorDesc> GetInputTensorDescs() const override { return {}; }
	TConstArrayView<UE::NNE::FTensorDesc> GetOutputTensorDescs() const override { return {}; }
	TConstArrayView<UE::NNE::FTensorShape> GetInputTensorShapes() const override { return {}; }
	TConstArrayView<UE::NNE::FTensorShape> GetOutputTensorShapes() const override { return {}; }
	ESetInputTensorShapesStatus SetInputTensorShapes(TConstArrayView<UE::NNE::FTensorShape>) override
	{
		return ESetInputTensorShapesStatus::Ok;
	}
	EEnqueueRDGStatus EnqueueRDG(FRDGBuilder&, TConstArrayView<UE::NNE::FTensorBindingRDG>, TConstArrayView<UE::NNE::FTensorBindingRDG>) override
	{
		return EEnqueueRDGStatus::Fail;
	}
};

TSharedPtr<FSegmentationModelState, ESPMode::ThreadSafe> MakeTestModelState(TSharedPtr<FTestModelInstance> Instance)
{
	TSharedPtr<FSegmentationModelState, ESPMode::ThreadSafe> State = MakeShared<FSegmentationModelState, ESPMode::ThreadSafe>();
	State->Instance = MoveTemp(Instance);
	return State;
}

} // namespace UE::Composite::Tests::Segmentation

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCompositeSegmentationModelCacheTest, "Composite.UnitTests.Segmentation.ModelCache",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FCompositeSegmentationModelCacheTest::RunTest(const FString& Parameter)
{
	using namespace UE::Composite::Tests::Segmentation;
	using namespace UE::CompositeCore;

	TStrongObjectPtr<UCompositePassSegmentation> Pass(NewObject<UCompositePassSegmentation>());
	TStrongObjectPtr<UNNEModelData> FirstModel(NewObject<UNNEModelData>());
	TStrongObjectPtr<UNNEModelData> SecondModel(NewObject<UNNEModelData>());
	TestEqual(TEXT("RF-DETR confidence threshold defaults to 0.5"), Pass->RFDETRSettings.ConfidenceThreshold, 0.5f);
	TestEqual(TEXT("RF-DETR mask threshold defaults to 0.5"), Pass->RFDETRSettings.MaskThreshold, 0.5f);
	TestTrue(TEXT("RF-DETR target classes default to Person"),
		Pass->RFDETRSettings.TargetClasses.Num() == 1
		&& Pass->RFDETRSettings.TargetClasses.Contains(ECompositeSegClass::Person));
	TestFalse(TEXT("No model is inactive"), Pass->GetIsActive());

	// Direct writes follow the same path as the BlueprintReadWrite property.
	Pass->ModelData = FirstModel.Get();
	TestTrue(TEXT("Assigning a model activates the pass"), Pass->GetIsActive());
	{
		const TSet<ECompositeSegClass> SavedClasses = Pass->RFDETRSettings.TargetClasses;
		Pass->RFDETRSettings.TargetClasses = { ECompositeSegClass::None };
		TestFalse(TEXT("Only the hidden None class is inactive before the model loads"), Pass->GetIsActive());
		Pass->RFDETRSettings.TargetClasses = SavedClasses;
	}

	auto InstallFirstInstance = [&Pass](const TSharedPtr<FTestModelInstance>& Instance)
	{
		Pass->ModelState = MakeTestModelState(Instance);
		Pass->CachedModelWidth = 384;
		Pass->CachedModelHeight = 384;
		Pass->CachedNumQueries = 100;
		Pass->CachedNumClasses = 91;
		Pass->CachedMaskH = 96;
		Pass->CachedMaskW = 96;
	};

	TWeakPtr<FTestModelInstance> WeakFirstInstance;
	{
		const TSharedPtr<FTestModelInstance> FirstInstance = MakeShared<FTestModelInstance>();
		WeakFirstInstance = FirstInstance;
		InstallFirstInstance(FirstInstance);
	}

	TestTrue(TEXT("Unchanged model remains active"), Pass->GetIsActive());
	TestTrue(TEXT("Unchanged model reuses the instance"), Pass->ModelState.IsValid() && Pass->ModelState->Instance == WeakFirstInstance.Pin());
	TestEqual(TEXT("Unchanged model retains its dimensions"), Pass->CachedModelWidth, 384u);

	// An empty selection yields no proxy, so it must not report active (the plate picks its last pass by activity).
	const TSet<ECompositeSegClass> DefaultClasses = Pass->RFDETRSettings.TargetClasses;
	Pass->RFDETRSettings.TargetClasses.Reset();
	TestFalse(TEXT("No target classes is inactive"), Pass->GetIsActive());
	Pass->RFDETRSettings.TargetClasses = { ECompositeSegClass::None };
	TestFalse(TEXT("The hidden None class is not a target"), Pass->GetIsActive());
	Pass->RFDETRSettings.TargetClasses = DefaultClasses;
	TestTrue(TEXT("Restoring target classes reactivates the pass"), Pass->GetIsActive());

	{
		// A render proxy must keep the old instance alive after the pass drops it. Only the pass and the proxy
		// hold strong references here, so the weak pointer reports the proxy's ownership.
		FRenderWork RenderWork;
		FCompositeTraversalContext Context;
		const FCompositeCorePassProxy* Proxy = Pass->GetProxy(MakeExternalInput(ResourceId::BuiltInCRP), Context, *RenderWork.FrameAllocator);
		TestNotNull(TEXT("Loaded model with a valid class produces a proxy"), Proxy);

		Pass->ModelData = SecondModel.Get();
		TestTrue(TEXT("Changing a loaded model remains active"), Pass->GetIsActive());
		TestFalse(TEXT("Changing a loaded model drops the old instance"), Pass->ModelState.IsValid());
		TestTrue(TEXT("All dimensions are invalidated"),
			Pass->CachedModelWidth == 0 && Pass->CachedModelHeight == 0 && Pass->CachedNumQueries == 0
			&& Pass->CachedNumClasses == 0 && Pass->CachedMaskH == 0 && Pass->CachedMaskW == 0);
		TestTrue(TEXT("An existing render proxy retains the old instance"), WeakFirstInstance.IsValid());
	}
	TestFalse(TEXT("Releasing the proxy releases the old instance"), WeakFirstInstance.IsValid());

	Pass->bModelCreationFailed = true;
	TestFalse(TEXT("Failed model is not retried each frame"), Pass->GetIsActive());
	Pass->ModelData = FirstModel.Get();
	TestTrue(TEXT("Changing a failed model allows a new attempt"), Pass->GetIsActive());
	TestFalse(TEXT("Changing a failed model clears the failure"), Pass->bModelCreationFailed);

	// Reimporting replaces the asset's data in place: the pointer is unchanged but the file ID is not.
	const TSharedPtr<FTestModelInstance> ReimportInstance = MakeShared<FTestModelInstance>();
	InstallFirstInstance(ReimportInstance);
	TestTrue(TEXT("Unchanged data keeps the instance"), Pass->GetIsActive() && Pass->ModelState.IsValid());
	const TArray<uint8> ReimportBytes = { 0u };
	FirstModel->Init(TEXT("onnx"), ReimportBytes);
	TestTrue(TEXT("Reimported model remains active"), Pass->GetIsActive());
	TestFalse(TEXT("Reimported model drops the old instance"), Pass->ModelState.IsValid());

	Pass->bModelCreationFailed = true;
	FirstModel->Init(TEXT("onnx"), ReimportBytes);
	TestTrue(TEXT("Reimporting a failed model allows a new attempt"), Pass->GetIsActive());

	// Editing the asset's target runtimes keeps its file ID, but can make a failed runtime eligible.
	Pass->bModelCreationFailed = true;
	TestFalse(TEXT("Failed model stays inactive while unchanged"), Pass->GetIsActive());
	const TArray<FString> DmlOnly = { TEXT("NNERuntimeORTDml") };
	FirstModel->SetTargetRuntimes(DmlOnly);
	TestTrue(TEXT("Changing target runtimes allows a new attempt"), Pass->GetIsActive());
	TestFalse(TEXT("Changing target runtimes clears the failure"), Pass->bModelCreationFailed);

	Pass->ModelState = MakeTestModelState(ReimportInstance);
	Pass->SetIsEnabled(false);
	Pass->ModelData = nullptr;
	TestFalse(TEXT("Clearing a disabled pass remains inactive"), Pass->GetIsActive());
	TestFalse(TEXT("Clearing a disabled pass releases its cached instance"), Pass->ModelState.IsValid());
	Pass->ModelData = SecondModel.Get();
	Pass->SetIsEnabled(true);
	TestTrue(TEXT("Reassigning a model after clearing it activates the pass"), Pass->GetIsActive());

	return true;
}
#endif // WITH_DEV_AUTOMATION_TESTS
