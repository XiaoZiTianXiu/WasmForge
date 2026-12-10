// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "XRDeviceVisualizationComponent.h"
#include "IXRSystemAssets.h"
#include "Features/IModularFeatures.h"
#include "XRMotionControllerBase.h"
#include "IXRTrackingSystem.h"
#include "Misc/Attribute.h"
#include "MotionControllerComponent.h"
#include "XRTrackingSystemBase.h"
#if WITH_EDITOR
#include "IVREditorModule.h"
#endif

#include UE_INLINE_GENERATED_CPP_BY_NAME(XRDeviceVisualizationComponent)

DEFINE_LOG_CATEGORY_STATIC(LogXRDeviceVisualizationComponent, Log, All);

FName UXRDeviceVisualizationComponent::DefaultModelSourceId(TEXT("Default"));
FName UXRDeviceVisualizationComponent::CustomModelSourceId(TEXT("Custom"));
FName UXRDeviceVisualizationComponent::OpenXRDeprecatedSourceId(TEXT("OpenXR"));

//=============================================================================
UXRDeviceVisualizationComponent::UXRDeviceVisualizationComponent(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	PrimaryComponentTick.bCanEverTick = false;
	MotionSource = FXRMotionControllerBase::LeftHandSourceId;
	bAutoActivate = true;

	bWantsInitializeComponent = true;
}

#if WITH_EDITOR
//=============================================================================
void UXRDeviceVisualizationComponent::OnCloseVREditor()
{
	SetStaticMesh(nullptr);
}
#endif

//=============================================================================
void UXRDeviceVisualizationComponent::OnRegister() {
	Super::OnRegister();

	UMotionControllerComponent::OnActivateVisualizationComponent.RemoveAll(this);
	FXRTrackingSystemDelegates::OnXRInteractionProfileChanged.RemoveAll(this);
#if WITH_EDITOR
	IVREditorModule::Get().OnVREditingModeExit().RemoveAll(this);
#endif

	UMotionControllerComponent* ParentController = FindParentMotionController();
	if (ParentController != nullptr)
	{
		MotionSource = ParentController->GetTrackingMotionSource();
		bIsRenderingActive = false;
		FXRTrackingSystemDelegates::OnXRInteractionProfileChanged.AddUObject(this, &UXRDeviceVisualizationComponent::OnInteractionProfileChanged);
		UMotionControllerComponent::OnActivateVisualizationComponent.AddUObject(this, &UXRDeviceVisualizationComponent::SetIsRenderingActive);
#if WITH_EDITOR
		IVREditorModule::Get().OnVREditingModeExit().AddUObject(this, &UXRDeviceVisualizationComponent::OnCloseVREditor);
#endif
	}
	else
	{
		UE_LOGF(LogXRDeviceVisualizationComponent, Error, "No parent UMotionControllerComponent for %ls was found in the hierarchy. This component will not render anything.", *GetName());
	}
}

//=============================================================================
void UXRDeviceVisualizationComponent::OnInteractionProfileChanged()
{
	bInteractionProfilePresent = true;
	RefreshMesh();
}

//=============================================================================
void UXRDeviceVisualizationComponent::OnUnregister()
{
	Super::OnUnregister();
	FXRTrackingSystemDelegates::OnXRInteractionProfileChanged.RemoveAll(this);
	UMotionControllerComponent::OnActivateVisualizationComponent.RemoveAll(this);
#if WITH_EDITOR
	IVREditorModule::Get().OnVREditingModeExit().RemoveAll(this);
#endif
}

//=============================================================================
UMotionControllerComponent* UXRDeviceVisualizationComponent::FindParentMotionController()
{
	USceneComponent* Parent = GetAttachParent();
	UMotionControllerComponent* ParentController;
	while (Parent != nullptr) {
		ParentController = Cast<UMotionControllerComponent>(Parent);
		if (ParentController != nullptr) {
			return ParentController;
		}
		Parent = Parent->GetAttachParent();
	}
	return nullptr;
}

//=============================================================================
void UXRDeviceVisualizationComponent::SetIsVisualizationActive(bool bNewVisualizationState)
{
	if (bNewVisualizationState != bIsVisualizationActive)
	{
		bIsVisualizationActive = bNewVisualizationState;
	}
	RefreshMesh();
}

//=============================================================================
bool UXRDeviceVisualizationComponent::CanDeviceBeDisplayed()
{
	return bIsRenderingActive && bIsVisualizationActive;
}

//=============================================================================
void UXRDeviceVisualizationComponent::SetDisplayModelSource(const FName NewDisplayModelSource)
{
	if (NewDisplayModelSource != DisplayModelSource)
	{
		DisplayModelSource = NewDisplayModelSource;
		RefreshMesh();
	}
}

//=============================================================================
void UXRDeviceVisualizationComponent::SetCustomDisplayMesh(UStaticMesh* NewDisplayMesh)
{
	if (NewDisplayMesh != CustomDisplayMesh)
	{
		CustomDisplayMesh = NewDisplayMesh;
		if (DisplayModelSource == UXRDeviceVisualizationComponent::CustomModelSourceId && CustomDisplayMesh != nullptr)
		{
			SetStaticMesh(CustomDisplayMesh);
		}
	}
}

namespace
{
	// Resolve MotionSource to the IXRSystemAssets device-id that owns it (hand or HMD).
	bool ResolveAssetSystemDeviceId(IXRSystemAssets* AssetSys, FName MotionSource, int32& OutDeviceId)
	{
		if (MotionSource == FXRMotionControllerBase::HMDSourceId)
		{
			OutDeviceId = IXRTrackingSystem::HMDDeviceId;
			return true;
		}
		EControllerHand Hand;
		if (!FXRMotionControllerBase::GetHandEnumForSourceName(MotionSource, Hand))
		{
			return false;
		}
		OutDeviceId = AssetSys->GetDeviceId(Hand);
		return true;
	}
}

//=============================================================================
void UXRDeviceVisualizationComponent::RefreshMesh()
{
	if (!CanDeviceBeDisplayed())
	{
		SetStaticMesh(nullptr);
		return;
	}

	// 1. Custom — caller-supplied mesh.
	if (DisplayModelSource == UXRDeviceVisualizationComponent::CustomModelSourceId)
	{
		if (CustomDisplayMesh)
		{
			SetStaticMesh(CustomDisplayMesh);
			int32 MatCount = FMath::Min(GetNumMaterials(), DisplayMeshMaterialOverrides.Num());
			SetMaterials(MatCount);
		}
		else
		{
			SetStaticMesh(nullptr);
			UE_LOGF(LogXRDeviceVisualizationComponent, Error, "Custom display mesh was not set for %ls.", *GetName());
		}
		return;
	}

	// 2. OpenXR Runtime vs. Engine Assets (Deprecated) — both flow through IXRSystemAssets;
	//    the deprecated branch skips the runtime render-model providers and uses the built-in
	//    fallback. Warn once per component lifetime if the deprecated path is selected.
	const bool bBuiltInOnly = (DisplayModelSource == UXRDeviceVisualizationComponent::OpenXRDeprecatedSourceId);
	if (bBuiltInOnly && !bWarnedDeprecatedSource)
	{
		bWarnedDeprecatedSource = true;
		UE_LOGF(LogXRDeviceVisualizationComponent, Warning,
			"%ls: DisplayModelSource is set to 'Engine Assets (Deprecated)'. Switch to 'OpenXR Runtime' for the XR_EXT_render_model path; the bundled FBX table is scheduled for removal.",
			*GetName());
	}

	TArray<IXRSystemAssets*> XRAssetSystems = IModularFeatures::Get().GetModularFeatureImplementations<IXRSystemAssets>(IXRSystemAssets::GetModularFeatureName());
	for (IXRSystemAssets* AssetSys : XRAssetSystems)
	{
		int32 DeviceId = INDEX_NONE;
		if (!ResolveAssetSystemDeviceId(AssetSys, MotionSource, DeviceId))
		{
			break;
		}

PRAGMA_DISABLE_DEPRECATION_WARNINGS
		if (GetStaticMesh() && DisplayDeviceId.IsOwnedBy(AssetSys) && DisplayDeviceId.DeviceId == DeviceId)
		{
			// Already showing the mesh this device produces — no need to rebuild.
			break;
		}

		DisplayModelLoadState = EModelLoadStatus::Pending;
		FXRComponentLoadComplete LoadCompleteDelegate = FXRComponentLoadComplete::CreateUObject(this, &UXRDeviceVisualizationComponent::OnDisplayModelLoaded);
PRAGMA_ENABLE_DEPRECATION_WARNINGS

		const EObjectFlags SubObjFlags = RF_Transactional | RF_TextExportTransient;
		UPrimitiveComponent* RenderComponent = bBuiltInOnly
			? AssetSys->CreateBuiltInRenderComponent(DeviceId, GetOwner(), SubObjFlags, /*bForceSynchronous=*/false, LoadCompleteDelegate)
			: AssetSys->CreateRenderComponent(DeviceId, GetOwner(), SubObjFlags, /*bForceSynchronous=*/false, LoadCompleteDelegate);

		if (UStaticMeshComponent* SMC = Cast<UStaticMeshComponent>(RenderComponent))
		{
PRAGMA_DISABLE_DEPRECATION_WARNINGS
			if (DisplayModelLoadState != EModelLoadStatus::Complete)
			{
				DisplayModelLoadState = EModelLoadStatus::InProgress;
			}
			DisplayDeviceId = FXRDeviceId(AssetSys, DeviceId);
PRAGMA_ENABLE_DEPRECATION_WARNINGS
			break;
		}

		if (RenderComponent != nullptr)
		{
PRAGMA_DISABLE_DEPRECATION_WARNINGS
			DisplayModelLoadState = EModelLoadStatus::Unloaded;
PRAGMA_ENABLE_DEPRECATION_WARNINGS
			SetStaticMesh(nullptr);
			UE_LOGF(LogXRDeviceVisualizationComponent, Error, "CreateRenderComponent must return a UStaticMeshComponent.");
		}
		else
		{
PRAGMA_DISABLE_DEPRECATION_WARNINGS
			DisplayModelLoadState = EModelLoadStatus::Unloaded;
PRAGMA_ENABLE_DEPRECATION_WARNINGS
			SetStaticMesh(nullptr);
			// xrGetCurrentInteractionProfile races the MC's rendering activation in the first
			// frames; only log if the profile has actually been advertised once.
			if (bInteractionProfilePresent)
			{
				UE_LOGF(LogXRDeviceVisualizationComponent, Error, "CreateRenderComponent returned a NULL UPrimitiveComponent*.");
			}
		}
	}
}

void UXRDeviceVisualizationComponent::SetMaterials(int32 MatCount) {
	for (int32 MatIndex = 0; MatIndex < MatCount; ++MatIndex)
	{
		this->SetMaterial(MatIndex, DisplayMeshMaterialOverrides[MatIndex]);
	}
}

PRAGMA_DISABLE_DEPRECATION_WARNINGS
void UXRDeviceVisualizationComponent::OnDisplayModelLoaded(UPrimitiveComponent* InDisplayComponent)
{
	if (DisplayModelLoadState == EModelLoadStatus::Pending || DisplayModelLoadState == EModelLoadStatus::InProgress)
	{
		UStaticMeshComponent* StaticMeshComponent = Cast<UStaticMeshComponent>(InDisplayComponent);
		if (InDisplayComponent != nullptr && StaticMeshComponent != nullptr && StaticMeshComponent->GetStaticMesh())
		{
			SetStaticMesh(StaticMeshComponent->GetStaticMesh());
			const int32 MatCount = FMath::Min(InDisplayComponent->GetNumMaterials(), DisplayMeshMaterialOverrides.Num());
			SetMaterials(MatCount);
			DisplayModelLoadState = EModelLoadStatus::Complete;
		}
		else
		{
			SetStaticMesh(nullptr);
			// Verbose, not Warning: an extension plugin (e.g. OpenXRRenderModel) returns a no-mesh
			// UStaticMeshComponent as a "defer, retry next broadcast" signal — a Warning here would
			// fire every defer cycle.
			UE_LOGF(LogXRDeviceVisualizationComponent, Verbose, "OnDisplayModelLoaded received a UStaticMeshComponent with no static mesh; clearing.");
		}
	}

	if (InDisplayComponent != nullptr)
	{
		InDisplayComponent->DestroyComponent();
	}
}
PRAGMA_ENABLE_DEPRECATION_WARNINGS

void UXRDeviceVisualizationComponent::SetIsRenderingActive(bool bRenderingIsActive)
{
	if (bIsRenderingActive != bRenderingIsActive)
	{
		bIsRenderingActive = bRenderingIsActive;
		RefreshMesh();
	}
}
