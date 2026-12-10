// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Layers/CompositeLayerBase.h"

#include "CompositeActor.h"
#include "Components/PrimitiveComponent.h"
#include "Components/SceneCaptureComponent2D.h"
#include "HAL/IConsoleManager.h"
#include "UObject/FortniteMainBranchObjectVersion.h"

static TAutoConsoleVariable<bool> CVarCompositeShareLayerPassChains(
	TEXT("Composite.ShareLayerPassChains"),
	true,
	TEXT("Share location-independent layer pass chains between post-processing locations.\n")
	TEXT("0: Rebuild each location's chain. 1: Share eligible chains (default)."),
	ECVF_Default);

UCompositeLayerBase::UCompositeLayerBase(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	// Marked RF_Transactional if non-CDO in parent UCompositePassBase
}

UCompositeLayerBase::~UCompositeLayerBase() = default;

void UCompositeLayerBase::PostLoad()
{
	Super::PostLoad();

#if WITH_EDITORONLY_DATA
	const bool bDeprecatedNameMigration = GetLinkerCustomVersion(FFortniteMainBranchObjectVersion::GUID) < FFortniteMainBranchObjectVersion::Composite_LayerNameDeprecation;

	if (bDeprecatedNameMigration && !Name_DEPRECATED.IsEmpty() && (DisplayName.IsEmpty() || DisplayName == GetClass()->GetName()))
	{
		DisplayName = Name_DEPRECATED;
	}
#endif
}

void UCompositeLayerBase::BeginDestroy()
{
	Super::BeginDestroy();

	constexpr bool bEnabled = false;
	RegisterEndOfFrameUpdate(bEnabled);
}

#if WITH_EDITOR
bool UCompositeLayerBase::CanEditChange(const FProperty* InProperty) const
{
	bool bIsEditable = Super::CanEditChange(InProperty);

	if (bIsEditable && InProperty)
	{
		const FName PropertyName = InProperty->GetFName();
		
		if (PropertyName == GET_MEMBER_NAME_CHECKED(ThisClass, Operation))
		{
			bIsEditable = !bIsSolo;
		}
	}

	return bIsEditable;
}

void UCompositeLayerBase::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);

	if (PropertyChangedEvent.GetMemberPropertyName() == GET_MEMBER_NAME_CHECKED(ThisClass, bIsSolo))
	{
		SetIsSolo(bIsSolo);
	}
}
#endif //WITH_EDITOR

void UCompositeLayerBase::SetIsSolo(bool bInSolo)
{
	bIsSolo = bInSolo;
	if (const ACompositeActor* CompositeActor = GetTypedOuter<ACompositeActor>())
	{
		for (const TObjectPtr<UCompositeLayerBase>& CompositeLayer : CompositeActor->GetCompositeLayers())
		{
			if (IsValid(CompositeLayer) && CompositeLayer != this)
			{
#if WITH_EDITOR
				CompositeLayer->Modify();
#endif
				CompositeLayer->bIsSolo = false;
			}
		}
	}
}

FCompositeCorePassProxy* UCompositeLayerBase::GetProxy(
	const UE::CompositeCore::FPassInputDecl& /*InputDecl*/,
	FCompositeTraversalContext& /*InContext*/,
	FSceneRenderingBulkObjectAllocator& /*InFrameAllocator*/) const
{
	return nullptr;
}

void UCompositeLayerBase::UpdateSceneCaptureComponents(USceneCaptureComponent2D& SceneCaptureComponent, TArrayView<TSoftObjectPtr<AActor>> InActors)
{
	auto UpdateComponentsFn = [InActors](TArray<TWeakObjectPtr<UPrimitiveComponent>>& InComponents) -> void
		{
			InComponents.Reset(InActors.Num());

			for (const TSoftObjectPtr<AActor>& SoftActor : InActors)
			{
				if (const AActor* Actor = SoftActor.Get())
				{
					for (UActorComponent* Component : Actor->GetComponents())
					{
						if (UPrimitiveComponent* PrimitiveComponent = Cast<UPrimitiveComponent>(Component))
						{
							InComponents.Add(PrimitiveComponent);
						}
					}
				}
			}
		};
	
	if (SceneCaptureComponent.PrimitiveRenderMode == ESceneCapturePrimitiveRenderMode::PRM_UseShowOnlyList)
	{
		UpdateComponentsFn(SceneCaptureComponent.ShowOnlyComponents);
	}
	else
	{
		UpdateComponentsFn(SceneCaptureComponent.HiddenComponents);
	}
}

void UCompositeLayerBase::RegisterEndOfFrameUpdate(bool bInEnabled)
{
	if (bInEnabled)
	{
		if (!OnWorldPreSendAllEndOfFrameUpdatesHandle.IsValid())
		{
			OnWorldPreSendAllEndOfFrameUpdatesHandle = FWorldDelegates::OnWorldPreSendAllEndOfFrameUpdates.AddUObject(this, &UCompositeLayerBase::ConditionalOnEndOfFrameUpdate);
		}
	}
	else
	{
		if (OnWorldPreSendAllEndOfFrameUpdatesHandle.IsValid())
		{
			FWorldDelegates::OnWorldPreSendAllEndOfFrameUpdates.Remove(OnWorldPreSendAllEndOfFrameUpdatesHandle);
			OnWorldPreSendAllEndOfFrameUpdatesHandle.Reset();
		}
	}
}

void UCompositeLayerBase::AddChildPasses(UE::CompositeCore::FPassInputDecl& InBasePassInput, FCompositeTraversalContext& InContext, FSceneRenderingBulkObjectAllocator& InFrameAllocator, TArrayView<const TObjectPtr<UCompositePassBase>> InPasses) const
{
	// Iterate backwards so that lower passes in the UI are executed first
	// TODO: Flip back once we have UI customization displaying passes in the correct bottom-up order
	for (int32 PassIndex = InPasses.Num() - 1; PassIndex >= 0; --PassIndex)
	{
		const TObjectPtr<UCompositePassBase>& SubPass = InPasses[PassIndex];

		if (IsValid(SubPass) && SubPass->GetIsActive())
		{
			FCompositeCorePassProxy* ChildPassProxy = SubPass->GetProxy(InBasePassInput, InContext, InFrameAllocator);
			if (ChildPassProxy != nullptr)
			{
				// Next pass should receive the output of the current child pass.
				InBasePassInput.Set<const FCompositeCorePassProxy*>(ChildPassProxy);
			}
		}
	}
}

namespace UE::Composite::Private
{
	/** True when a pass graph reads only frame-wide external resources, so its output is identical at every location. */
	bool IsLocationIndependent(const UE::CompositeCore::FPassInputDecl& InDecl)
	{
		using namespace UE::CompositeCore;

		if (InDecl.IsType<FPassExternalResourceDesc>())
		{
			return true;
		}

		if (InDecl.IsType<const FCompositeCorePassProxy*>())
		{
			const FCompositeCorePassProxy* Proxy = InDecl.Get<const FCompositeCorePassProxy*>();
			// Undeclared inputs fall back to the location's own inputs.
			if (Proxy == nullptr || Proxy->GetNumDeclaredInputs() == 0)
			{
				return false;
			}

			for (int32 InputIndex = 0; InputIndex < Proxy->GetNumDeclaredInputs(); ++InputIndex)
			{
				if (!IsLocationIndependent(Proxy->GetDeclaredInput(InputIndex)))
				{
					return false;
				}
			}
			return true;
		}

		// Internal resources are the location's scene color.
		return false;
	}
}

UE::CompositeCore::FPassInputDecl UCompositeLayerBase::GetSharedLayerPassChain(FCompositeTraversalContext& InContext, TFunctionRef<UE::CompositeCore::FPassInputDecl()> BuildChain) const
{
	if (!CVarCompositeShareLayerPassChains.GetValueOnAnyThread())
	{
		return BuildChain();
	}

	const TWeakObjectPtr<const UCompositeLayerBase> LayerKey(this);

	if (!InContext.bCollectPreprocessingPasses && !InContext.bHasPostProcessingExternalWrites)
	{
		if (const UE::CompositeCore::FPassInputDecl* SharedChain = InContext.SharedLayerPassOutputs.Find(LayerKey))
		{
			return *SharedChain;
		}
	}

	// Track scene-texture use by this chain alone, since the flag accumulates across layers.
	const bool bPreviousNeedsSceneTextures = InContext.bNeedsSceneTextures;
	InContext.bNeedsSceneTextures = false;
	UE::CompositeCore::FPassInputDecl Chain = BuildChain();
	const bool bChainNeedsSceneTextures = InContext.bNeedsSceneTextures;
	InContext.bNeedsSceneTextures = bPreviousNeedsSceneTextures || bChainNeedsSceneTextures;

	if (InContext.bCollectPreprocessingPasses && !InContext.bHasPostProcessingExternalWrites
		&& !bChainNeedsSceneTextures && UE::Composite::Private::IsLocationIndependent(Chain))
	{
		InContext.SharedLayerPassOutputs.Add(LayerKey, Chain);
	}

	return Chain;
}

ECompositeCoreMergeOp UCompositeLayerBase::GetMergeOperation(const FCompositeTraversalContext& InContext) const
{
	return InContext.bIsSolo ? ECompositeCoreMergeOp::None : Operation;
}

// This deprecated helper intentionally retains the legacy first-pass contract.
PRAGMA_DISABLE_DEPRECATION_WARNINGS
UE::CompositeCore::FPassInputDecl UCompositeLayerBase::GetDefaultSecondInput(const FCompositeTraversalContext& InContext) const
{
	using namespace UE::CompositeCore;

	if (InContext.bIsFirstPass)
	{
		// Legacy fallback for external subclasses that have not adopted the supplied accumulated input
		return MakeExternalInput(ResourceId::BuiltInEmpty);
	}
	else
	{
		return MakeInternalInput();
	}
}
PRAGMA_ENABLE_DEPRECATION_WARNINGS

void UCompositeLayerBase::ConditionalOnEndOfFrameUpdate(UWorld* InWorld)
{
	/**
	 * Only call the virtual end-of-frame method if our layer hasn't been disabled or removed.
	 * This is simpler than unregistering and re-registering if the removal is undone.
	*/
	if (GetIsEnabled())
	{
		ACompositeActor* CompositeActor = GetTypedOuter<ACompositeActor>();

		if (IsValid(CompositeActor) && CompositeActor->GetCompositeLayers().Contains(this))
		{
			OnEndOfFrameUpdate(InWorld);
		}
	}
}
