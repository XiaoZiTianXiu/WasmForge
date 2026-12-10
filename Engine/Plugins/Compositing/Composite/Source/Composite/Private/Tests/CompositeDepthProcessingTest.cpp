// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "CQTest.h"
#include "Camera/CameraActor.h"
#include "Components/ActorTestSpawner.h"
#include "Components/CompositeDepthMeshComponent.h"
#include "CompositeActor.h"
#include "CompositeDepthMeshActor.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Layers/CompositeLayerPlate.h"
#include "MaterialDomain.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "MediaTexture.h"
#include "Passes/CompositePassColorGrading.h"
#include "Passes/CompositePassDistortion.h"
#include "Passes/CompositePassMasking.h"
#include "Passes/CompositePassMaterial.h"
#include "UObject/UnrealType.h"

TEST_CLASS_WITH_FLAGS(FCompositeDepthProcessingTests, "Composite.UnitTests.DepthProcessing",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter | EAutomationTestFlags::NonNullRHI)
{
	TUniquePtr<FActorTestSpawner> Spawner;
	ACompositeActor* Actor = nullptr;
	ACompositeDepthMeshActor* MeshActor = nullptr;
	UCompositeDepthMeshComponent* Mesh = nullptr;
	UCompositeLayerPlate* Plate = nullptr;
	UTextureRenderTarget2D* Source = nullptr;

	BEFORE_EACH()
	{
		Spawner = MakeUnique<FActorTestSpawner>();
		Actor = &Spawner->SpawnActor<ACompositeActor>();
		Actor->SetIsActive(true);
		MeshActor = &Spawner->SpawnActor<ACompositeDepthMeshActor>();
		Mesh = MeshActor->FindComponentByClass<UCompositeDepthMeshComponent>();
		Plate = NewObject<UCompositeLayerPlate>(Actor);
		Actor->SetCompositeLayers({ Plate });
		Plate->SetCompositeMeshes({ MeshActor });
		Source = NewObject<UTextureRenderTarget2D>(Mesh);
		Source->RenderTargetFormat = RTF_RGBA16f;
		Source->bForceLinearGamma = true;
		Source->InitAutoFormat(64, 32);
		Mesh->SetDepthTexture(Source);
	}

	AFTER_EACH()
	{
		Mesh->ResetDepthProcessing();
		Actor->SetCompositeLayers({});
		Spawner.Reset();
	}

	UCompositePassMaterial* AddMaterialPass()
	{
		UCompositePassMaterial* Pass = NewObject<UCompositePassMaterial>(Mesh);
		Pass->PostProcessMaterial = UMaterial::GetDefaultMaterial(MD_PostProcess);
		Mesh->DepthPasses.Add(Pass);
		return Pass;
	}

	UTexture* GetBoundTexture()
	{
		UTexture* Bound = nullptr;
		if (UMaterialInstanceDynamic* Material = Cast<UMaterialInstanceDynamic>(Mesh->GetMaterial(0)))
		{
			Material->GetTextureParameterValue(FMaterialParameterInfo(TEXT("CompositeDepthTexture")), Bound);
		}
		return Bound;
	}

	TEST_METHOD(OnlyExplicitlyCompatiblePassesAreOffered)
	{
		ASSERT_THAT(IsTrue(Mesh->DepthPasses.IsEmpty()));
		ASSERT_THAT(AreEqual(ECompositeDepthPrecision::HalfFloat, Mesh->DepthPrecision));
		ASSERT_THAT(AreEqual(ECompositeDepthTextureFilter::Nearest, Mesh->DepthTextureFilter));
		const TArray<UClass*> Allowed = Mesh->GetAllowedDepthPassClasses();
		ASSERT_THAT(IsTrue(Allowed.Contains(UCompositePassDistortion::StaticClass())));
		ASSERT_THAT(IsTrue(Allowed.Contains(UCompositePassMaterial::StaticClass())));
		ASSERT_THAT(IsFalse(Allowed.Contains(UCompositePassMasking::StaticClass())));
		ASSERT_THAT(IsFalse(Allowed.Contains(UCompositePassColorGrading::StaticClass())));
		ASSERT_THAT(IsFalse(UCompositeDepthMeshComponent::IsDepthPassClassSupported(UCompositePassBase::StaticClass())));
	}

	TEST_METHOD(ActiveCompositeSuppliesCameraWithoutPlateAssociation)
	{
		ASSERT_THAT(AreEqual(Actor, Mesh->ResolveCompositeActor()));
		ACameraActor* Camera = &Spawner->SpawnActor<ACameraActor>();
		Actor->SetCameraActor(Camera);
		ASSERT_THAT(AreEqual(static_cast<AActor*>(Camera), Mesh->ResolveCompositeActor()->GetCameraActor().Get()));
		Actor->ClearCameraActor();
		ASSERT_THAT(IsTrue(Mesh->ResolveCompositeActor()->GetCameraActor().IsNull()));
		Plate->SetCompositeMeshes({});
		ASSERT_THAT(AreEqual(Actor, Mesh->ResolveCompositeActor()));
	}

	TEST_METHOD(UnsafeMaterialSettingsRestoreTheSource)
	{
		UCompositePassMaterial* Pass = AddMaterialPass();
		UMaterial* Material = NewObject<UMaterial>(Pass);
		Material->MaterialDomain = MD_PostProcess;
		Material->BlendableLocation = BL_SceneColorBeforeDOF;
		Material->bDisablePreExposureScale = false;
		Pass->PostProcessMaterial = Material;
		FCompositeTraversalContext Context;
		FSceneRenderingBulkObjectAllocator Allocator;
		ASSERT_THAT(IsFalse(Pass->CanProcessDepth()));
		Mesh->AddPreprocessingPasses(Context, Allocator);
		ASSERT_THAT(IsTrue(Context.PreprocessingPasses.IsEmpty()));
		ASSERT_THAT(AreEqual(static_cast<UTexture*>(Source), GetBoundTexture()));
		ASSERT_THAT(IsTrue(Mesh->GetDepthProcessingWarning().ToString().Contains(TEXT("pre-exposure"))));

		Material->bDisablePreExposureScale = true;
		ASSERT_THAT(IsTrue(Pass->CanProcessDepth()));
		Mesh->AddPreprocessingPasses(Context, Allocator);
		ASSERT_THAT(IsTrue(GetBoundTexture() != Source));

		Material->BlendableLocation = BL_TranslucencyAfterDOF;
		ASSERT_THAT(IsFalse(Pass->CanProcessDepth()));
		FCompositeTraversalContext InvalidContext;
		Mesh->AddPreprocessingPasses(InvalidContext, Allocator);
		ASSERT_THAT(IsTrue(InvalidContext.PreprocessingPasses.IsEmpty()));
		ASSERT_THAT(AreEqual(static_cast<UTexture*>(Source), GetBoundTexture()));
	}

	TEST_METHOD(SwitchingActiveCompositeUpdatesCameraAndReleasesOnlyItsOwnOutput)
	{
		AddMaterialPass();
		{
			FCompositeTraversalContext Context;
			FSceneRenderingBulkObjectAllocator Allocator;
			Mesh->AddPreprocessingPasses(Context, Allocator);
			ASSERT_THAT(IsTrue(GetBoundTexture() != Source));
		}
		ACompositeActor* Other = &Spawner->SpawnActor<ACompositeActor>();
		ACameraActor* OtherCamera = &Spawner->SpawnActor<ACameraActor>();
		Other->SetCameraActor(OtherCamera);
		Other->SetIsActive(true);
		ASSERT_THAT(IsFalse(Actor->GetIsActive()));
		// The mesh is still on the old actor's plate, but processing follows the active actor.
		ASSERT_THAT(AreEqual(Other, Mesh->ResolveCompositeActor()));
		ASSERT_THAT(AreEqual(static_cast<AActor*>(OtherCamera), Mesh->ResolveCompositeActor()->GetCameraActor().Get()));
		ASSERT_THAT(AreEqual(static_cast<UTexture*>(Source), GetBoundTexture()));
		{
			FCompositeTraversalContext Context;
			FSceneRenderingBulkObjectAllocator Allocator;
			Mesh->AddPreprocessingPasses(Context, Allocator);
			UTexture* OtherOutput = GetBoundTexture();
			ASSERT_THAT(IsTrue(OtherOutput != Source));
			Actor->SetIsEnabled(false); // A late inactive actor update must not clear the new output.
			ASSERT_THAT(AreEqual(OtherOutput, GetBoundTexture()));
		}
		Other->SetIsActive(false);
		ASSERT_THAT(IsNull(Mesh->ResolveCompositeActor()));
		ASSERT_THAT(AreEqual(static_cast<UTexture*>(Source), GetBoundTexture()));
		Actor->SetIsEnabled(true);
		Actor->SetIsActive(true);
		ASSERT_THAT(AreEqual(Actor, Mesh->ResolveCompositeActor()));
	}

	TEST_METHOD(NoActiveCompositeBypassesProcessingWithoutAnInactiveFallback)
	{
		AddMaterialPass();
		Actor->SetIsActive(false);
		ASSERT_THAT(IsNull(Mesh->ResolveCompositeActor()));
		FCompositeTraversalContext Context;
		FSceneRenderingBulkObjectAllocator Allocator;
		Mesh->AddPreprocessingPasses(Context, Allocator);
		ASSERT_THAT(IsTrue(Context.PreprocessingPasses.IsEmpty()));
		ASSERT_THAT(AreEqual(static_cast<UTexture*>(Source), GetBoundTexture()));
		ASSERT_THAT(IsTrue(Mesh->GetDepthProcessingWarning().ToString().Contains(TEXT("active Composite"))));
		Actor->SetIsActive(true);
		Actor->SetIsEnabled(false);
		ASSERT_THAT(AreEqual(Actor, Mesh->ResolveCompositeActor()));
		Mesh->AddPreprocessingPasses(Context, Allocator);
		ASSERT_THAT(IsTrue(Context.PreprocessingPasses.IsEmpty()));
	}

	TEST_METHOD(ConflictingSerializedActiveFlagsNeverSelectByRegistrationOrder)
	{
		ACompositeActor* Other = &Spawner->SpawnActor<ACompositeActor>();
		Actor->SetIsActive(true);
		// Simulate deserialization bypassing the normal setter's exclusivity guarantee.
		FBoolProperty* ActiveProperty = FindFProperty<FBoolProperty>(ACompositeActor::StaticClass(), TEXT("bIsActive"));
		ASSERT_THAT(IsNotNull(ActiveProperty));
		ActiveProperty->SetPropertyValue_InContainer(Other, true);
		ASSERT_THAT(IsNull(Mesh->ResolveCompositeActor()));
		Other->SetIsActive(true);
		ASSERT_THAT(AreEqual(Other, Mesh->ResolveCompositeActor()));
	}

	TEST_METHOD(StackUsesExplicitEdgesAndRestoresTraversalContext)
	{
		using namespace UE::CompositeCore;
		AddMaterialPass();
		AddMaterialPass();
		Mesh->DepthPasses.Add(NewObject<UCompositePassMasking>(Mesh));
		UCompositePassMaterial* Disabled = AddMaterialPass();
		Disabled->SetIsEnabled(false);
		FCompositeTraversalContext Context;
		Context.SourceCameraActorId = 42;
		FSceneRenderingBulkObjectAllocator Allocator;
		Mesh->AddPreprocessingPasses(Context, Allocator);
		ASSERT_THAT(IsFalse(Context.bIsDepthProcessing));
		ASSERT_THAT(IsFalse(Context.bIsPreprocessing));
		ASSERT_THAT(AreEqual(uint32(42), Context.SourceCameraActorId.GetValue()));
		ASSERT_THAT(AreEqual(1, Context.PreprocessingPasses.Num()));
		const auto& Pair = *Context.PreprocessingPasses.begin();
		ASSERT_THAT(AreEqual(1, Pair.Value.Num()));
		const FCompositeCorePassProxy* Last = Pair.Value[0];
		ASSERT_THAT(IsTrue(Last->GetDeclaredPrimaryOutputOverride().IsSet()));
		const FPassInputDecl& LastInput = Last->GetDeclaredInput(0);
		ASSERT_THAT(IsTrue(LastInput.IsType<const FCompositeCorePassProxy*>()));
		const FCompositeCorePassProxy* First = LastInput.Get<const FCompositeCorePassProxy*>();
		ASSERT_THAT(IsTrue(First->GetDeclaredInput(0).IsType<FPassExternalResourceDesc>()));
		ASSERT_THAT(AreEqual(Pair.Key, First->GetDeclaredInput(0).Get<FPassExternalResourceDesc>().Id));
		ASSERT_THAT(IsFalse(First->GetDeclaredPrimaryOutputOverride().IsSet()));
		ASSERT_THAT(IsTrue(Mesh->GetDepthProcessingWarning().ToString().Contains(TEXT("incompatible"))));
	}

	TEST_METHOD(FloatTargetsFollowResolutionAndPrecisionChanges)
	{
		AddMaterialPass();
		for (const ECompositeDepthPrecision Precision : { ECompositeDepthPrecision::HalfFloat, ECompositeDepthPrecision::FullFloat })
		{
			Mesh->DepthPrecision = Precision;
			FCompositeTraversalContext Context;
			FSceneRenderingBulkObjectAllocator Allocator;
			Mesh->AddPreprocessingPasses(Context, Allocator);
			UTextureRenderTarget2D* Output = Cast<UTextureRenderTarget2D>(GetBoundTexture());
			ASSERT_THAT(IsNotNull(Output));
			ASSERT_THAT(IsTrue(Output != Source));
			ASSERT_THAT(AreEqual(Source->SizeX, Output->SizeX));
			ASSERT_THAT(AreEqual(Source->SizeY, Output->SizeY));
			ASSERT_THAT(AreEqual(Precision == ECompositeDepthPrecision::HalfFloat ? PF_FloatRGBA : PF_A32B32G32R32F, Output->GetFormat()));
			ASSERT_THAT(IsTrue(Output->bForceLinearGamma));
			Source->ResizeTarget(128, 64);
		}
	}

	TEST_METHOD(SharedSourcesHaveIndependentOutputsAndSubgraphs)
	{
		AddMaterialPass();
		ACompositeDepthMeshActor& OtherActor = Spawner->SpawnActor<ACompositeDepthMeshActor>();
		UCompositeDepthMeshComponent* Other = OtherActor.FindComponentByClass<UCompositeDepthMeshComponent>();
		Other->SetDepthTexture(Source);
		Other->SetMaterial(0, Mesh->GetMaterial(0));
		UCompositePassMaterial* OtherPass = NewObject<UCompositePassMaterial>(Other);
		OtherPass->PostProcessMaterial = UMaterial::GetDefaultMaterial(MD_PostProcess);
		Other->DepthPasses.Add(OtherPass);
		FCompositeTraversalContext Context;
		FSceneRenderingBulkObjectAllocator Allocator;
		Mesh->AddPreprocessingPasses(Context, Allocator);
		UTexture* MeshOutput = GetBoundTexture();
		Other->AddPreprocessingPasses(Context, Allocator);
		UMaterialInstanceDynamic* OtherMaterial = Cast<UMaterialInstanceDynamic>(Other->GetMaterial(0));
		ASSERT_THAT(IsNotNull(OtherMaterial));
		ASSERT_THAT(IsTrue(Mesh->GetMaterial(0) != OtherMaterial));
		UTexture* OtherOutput = nullptr;
		OtherMaterial->GetTextureParameterValue(FMaterialParameterInfo(TEXT("CompositeDepthTexture")), OtherOutput);
		ASSERT_THAT(IsTrue(MeshOutput != OtherOutput));
		ASSERT_THAT(AreEqual(MeshOutput, GetBoundTexture()));
		ASSERT_THAT(AreEqual(1, Context.PreprocessingPasses.Num()));
		const auto& Roots = Context.PreprocessingPasses.begin()->Value;
		ASSERT_THAT(AreEqual(2, Roots.Num()));
		ASSERT_THAT(IsTrue(Roots[0]->GetDeclaredPrimaryOutputOverride() != Roots[1]->GetDeclaredPrimaryOutputOverride()));
		ASSERT_THAT(AreEqual(Roots[0]->GetDeclaredInput(0).Get<UE::CompositeCore::FPassExternalResourceDesc>().Id,
			Roots[1]->GetDeclaredInput(0).Get<UE::CompositeCore::FPassExternalResourceDesc>().Id));
		Other->ResetDepthProcessing();
		ASSERT_THAT(AreEqual(MeshOutput, GetBoundTexture()));
	}

	TEST_METHOD(ResetDoesNotReassignAnOutputReferencedByFrameWork)
	{
		AddMaterialPass();
		FCompositeTraversalContext Context;
		FSceneRenderingBulkObjectAllocator Allocator;
		Mesh->AddPreprocessingPasses(Context, Allocator);
		UTexture* PreviousOutput = GetBoundTexture();
		ASSERT_THAT(IsNotNull(PreviousOutput));
		ASSERT_THAT(IsTrue(PreviousOutput != Source));
		const UE::CompositeCore::ResourceId PreviousOutputId = Context.PreprocessingPasses.begin()->Value[0]->GetDeclaredPrimaryOutputOverride().GetValue();
		Mesh->ResetDepthProcessing();
		ASSERT_THAT(AreEqual(static_cast<UTexture*>(Source), GetBoundTexture()));

		ACompositeDepthMeshActor& OtherActor = Spawner->SpawnActor<ACompositeDepthMeshActor>();
		UCompositeDepthMeshComponent* Other = OtherActor.FindComponentByClass<UCompositeDepthMeshComponent>();
		Other->SetDepthTexture(Source);
		UCompositePassMaterial* OtherPass = NewObject<UCompositePassMaterial>(Other);
		OtherPass->PostProcessMaterial = UMaterial::GetDefaultMaterial(MD_PostProcess);
		Other->DepthPasses.Add(OtherPass);
		FCompositeTraversalContext OtherContext;
		Other->AddPreprocessingPasses(OtherContext, Allocator);
		UMaterialInstanceDynamic* OtherMaterial = Cast<UMaterialInstanceDynamic>(Other->GetMaterial(0));
		ASSERT_THAT(IsNotNull(OtherMaterial));
		UTexture* OtherOutput = nullptr;
		OtherMaterial->GetTextureParameterValue(FMaterialParameterInfo(TEXT("CompositeDepthTexture")), OtherOutput);
		ASSERT_THAT(IsNotNull(OtherOutput));
		ASSERT_THAT(IsTrue(OtherOutput != Source));
		ASSERT_THAT(IsFalse(OtherContext.PreprocessingPasses.IsEmpty()));
		ASSERT_THAT(IsTrue(PreviousOutput != OtherOutput));
		ASSERT_THAT(AreEqual(PreviousOutput,
			Context.GetExternalTextures()[static_cast<uint32>(PreviousOutputId) - static_cast<uint32>(UE::CompositeCore::ResourceId::ExternalRangeStart)].Texture.Get()));
		Other->ResetDepthProcessing();
	}

	TEST_METHOD(DisabledOrRemovedPassesRestoreTheOriginalSource)
	{
		UCompositePassMaterial* Pass = AddMaterialPass();
		{
			FCompositeTraversalContext Context;
			FSceneRenderingBulkObjectAllocator Allocator;
			Mesh->AddPreprocessingPasses(Context, Allocator);
			ASSERT_THAT(IsTrue(GetBoundTexture() != Source));
		}
		Pass->SetIsEnabled(false);
		{
			FCompositeTraversalContext Context;
			FSceneRenderingBulkObjectAllocator Allocator;
			Mesh->AddPreprocessingPasses(Context, Allocator);
			ASSERT_THAT(IsTrue(Context.PreprocessingPasses.IsEmpty()));
			ASSERT_THAT(AreEqual(static_cast<UTexture*>(Source), GetBoundTexture()));
		}
		Pass->SetIsEnabled(true);
		{
			FCompositeTraversalContext Context;
			FSceneRenderingBulkObjectAllocator Allocator;
			Mesh->AddPreprocessingPasses(Context, Allocator);
		}
		Actor->SetIsEnabled(false);
		ASSERT_THAT(AreEqual(static_cast<UTexture*>(Source), GetBoundTexture()));
	}

	TEST_METHOD(MediaSourcesRemainRegisteredAndReplacingSourceUnbindsOutput)
	{
		AddMaterialPass();
		FCompositeTraversalContext Context;
		FSceneRenderingBulkObjectAllocator Allocator;
		Mesh->AddPreprocessingPasses(Context, Allocator);
		UMediaTexture* Media = NewObject<UMediaTexture>(Mesh);
		Mesh->SetDepthTexture(Media);
		ASSERT_THAT(AreEqual(static_cast<UTexture*>(Media), GetBoundTexture()));
		TArray<UTexture*> MediaSources;
		Mesh->GetActiveMediaProfileTextures(MediaSources);
		ASSERT_THAT(IsTrue(MediaSources.Contains(Media)));
		Mesh->SetDepthTexture(nullptr);
		FCompositeTraversalContext EmptyContext;
		Mesh->AddPreprocessingPasses(EmptyContext, Allocator);
		ASSERT_THAT(IsTrue(EmptyContext.PreprocessingPasses.IsEmpty()));
		ASSERT_THAT(IsNull(Mesh->GetDepthTexture()));
		// MIDs ignore null texture writes; clearing the source restores the parent material's default.
		ASSERT_THAT(IsTrue(GetBoundTexture() != Media && GetBoundTexture() != Source));
	}

	TEST_METHOD(SetterReconcilesDirectSourceWritesWithoutDiscardingUnchangedProcessing)
	{
		AddMaterialPass();
		FCompositeTraversalContext Context;
		FSceneRenderingBulkObjectAllocator Allocator;
		Mesh->AddPreprocessingPasses(Context, Allocator);
		UTexture* Processed = GetBoundTexture();
		ASSERT_THAT(IsNotNull(Processed));
		ASSERT_THAT(IsTrue(Processed != Source));
		Mesh->SetDepthTexture(Source);
		ASSERT_THAT(AreEqual(Processed, GetBoundTexture()));

		FObjectProperty* Property = FindFProperty<FObjectProperty>(Mesh->GetClass(), TEXT("DepthTexture"));
		ASSERT_THAT(IsNotNull(Property));
		UMediaTexture* Replacement = NewObject<UMediaTexture>(Mesh);
		Property->SetObjectPropertyValue_InContainer(Mesh, Replacement);
		Mesh->SetDepthTexture(Replacement);
		ASSERT_THAT(AreEqual(static_cast<UTexture*>(Replacement), GetBoundTexture()));

		for (bool bInvalidateSource : { false, true })
		{
			Mesh->SetDepthTexture(Source);
			FCompositeTraversalContext NextContext;
			Mesh->AddPreprocessingPasses(NextContext, Allocator);
			Processed = GetBoundTexture();
			ASSERT_THAT(IsNotNull(Processed));
			ASSERT_THAT(IsTrue(Processed != Source));
			Property->SetObjectPropertyValue_InContainer(Mesh, nullptr);
			if (bInvalidateSource)
			{
				// An expired source weak pointer must not compare equal to a direct null property write.
				TWeakObjectPtr<UTexture> WeakSource = Source;
				Source->MarkAsGarbage();
				ASSERT_THAT(IsNull(WeakSource.Get()));
			}
			Mesh->SetDepthTexture(nullptr);
			ASSERT_THAT(IsNull(Mesh->GetDepthTexture()));
			ASSERT_THAT(IsNotNull(GetBoundTexture()));
			ASSERT_THAT(IsTrue(GetBoundTexture() != Processed && GetBoundTexture() != Source));
		}
	}

	TEST_METHOD(ActorGatherIncludesDepthWithSSRAndResetsWhenLayersDisappear)
	{
		AddMaterialPass();
		Actor->bEnableScreenSpaceReflections = true;
		Actor->Tick(0.0f);
		ASSERT_THAT(IsTrue(GetBoundTexture() != Source));
		Actor->SetCompositeLayers({});
		Actor->Tick(0.0f);
		// The active context remains resolved, but no layer graph means no depth processing.
		ASSERT_THAT(AreEqual(Actor, Mesh->ResolveCompositeActor()));
		ASSERT_THAT(AreEqual(static_cast<UTexture*>(Source), GetBoundTexture()));
	}
};

#endif
