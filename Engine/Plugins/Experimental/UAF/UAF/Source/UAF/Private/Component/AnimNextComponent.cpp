// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Component/AnimNextComponent.h"

#include "Animation/Skeleton.h"
#include "Blueprint/BlueprintExceptionInfo.h"
#include "Component/SkinnedMeshComponentExtensions.h"
#include "Components/SceneComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Debug/UAFVariableOverrides.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/World.h"
#include "UAF/AbstractSkeleton/AbstractSkeletonUtils.h"
#include "UAF/AbstractSkeleton/LabelBinding.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "HAL/IConsoleManager.h"
#include "Graph/RigUnit_AnimNextWriteSkeletalMeshComponentPose.h"
#include "Graph/UAFSystemOutputComponent.h"
#include "Module/UAFAbstractSkeletonBindingComponent.h"
#include "Module/ModuleTaskContext.h"
#include "Module/UAFMeshTransformComponent.h"
#include "UObject/FortniteMainBranchObjectVersion.h"
#include "Variables/AnimNextVariableReference.h"
#include "Module/AnimNextModule.h"
#include "Module/AnimNextModuleInstance.h"
#include "Module/SystemDependency.h"
#include "Module/UAFSystemAssetData.h"
#include "Module/UAFWeakSystemReference.h"
#include "UAF/UAFAssetFactory.h"
#include "UAF/ValueRuntime/ValueBundle.h"
#include "Variables/AnimNextSharedVariables.h"
#include "Variables/UAFInputVariableContext.h"
#include "UAF/ValueRuntime/VirtualValueBundle_ComponentOutput.h"
#include "UAF/ValueRuntime/VirtualValueBundle_SystemOutput.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(AnimNextComponent)

namespace UE::UAF::Private
{
	static TAutoConsoleVariable<int32> CVarApplyActorTimeDilation(
		TEXT("a.UAF.ApplyActorTimeDilation"),
		1,
		TEXT("1 = a System's delta time includes the CustomTimeDilation of the actor that owns its UAF component, as component ticks do. 0 = it ignores it."));
}

void UUAFComponent::OnRegister()
{
	using namespace UE::UAF;

	Super::OnRegister();

	if (AssetData.IsValid() && AssetData.Get().Validate())
	{
		AllocateSystem();

		SetupInputOutput();
		
		SetupCharacterMovementDependency();

#if WITH_EDITOR
		SystemReference.RunInitialTickInEditor();
#endif

#if UE_ENABLE_DEBUG_DRAWING
		SystemReference.ShowDebugDrawing(bShowDebugDrawing);
#endif
	}
}

void UUAFComponent::AllocateSystem()
{
	using namespace UE::UAF;

	if(AssetData.IsValid() && AssetData.Get().Validate() && !SystemReference.IsValid())
	{
		if (!InputVariableContext.IsValid())
		{
			InputVariableContext = FUAFInputVariableContext::Create();
		}

		SystemReference = FSystemReference(AssetData, this, InitMethod, InputVariableContext);
		SystemReference.BindClockToProvider(*this);
	}
}

void UUAFComponent::OnUnregister()
{
	Super::OnUnregister();

	ReleaseCharacterMovementDependency();

	UnbindTransforms();

	SystemReference.Reset();
}

#if WITH_EDITOR
void UUAFComponent::PostApplyToComponent()
{
	Super::PostApplyToComponent();

	// EditDefaultsOnly properties can get stomped by the ComponentInstanceDataCache during
	// construction script re-runs. Restore them from the archetype.
	if (const UUAFComponent* Archetype = Cast<UUAFComponent>(GetArchetype()))
	{
		Inputs = Archetype->Inputs;
		OutputComponent = Archetype->OutputComponent;
		SkeletalMeshComponentOutputMode = Archetype->SkeletalMeshComponentOutputMode;
	}
}
#endif

void UUAFComponent::BeginPlay()
{
	Super::BeginPlay();

	UWorld* World = GetWorld();
	check(World);

	if (InitMethod == EAnimNextModuleInitMethod::InitializeAndRun
	|| (InitMethod == EAnimNextModuleInitMethod::InitializeAndPauseInEditor && World->WorldType != EWorldType::Editor && World->WorldType != EWorldType::EditorPreview))
	{
		Activate();
	}
}

void UUAFComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	Super::EndPlay(EndPlayReason);

	Deactivate();
}

void UUAFComponent::Serialize(FArchive& Ar)
{
	Ar.UsingCustomVersion(FFortniteMainBranchObjectVersion::GUID);

	Super::Serialize(Ar);

#if WITH_EDITORONLY_DATA
	if (Ar.IsLoading())
	{
		PRAGMA_DISABLE_DEPRECATION_WARNINGS
		if (Ar.CustomVer(FFortniteMainBranchObjectVersion::GUID) < FFortniteMainBranchObjectVersion::UAFProceduralSystems)
		{
			if (Module_DEPRECATED != nullptr)
			{
				AssetData.InitializeAs<FUAFSystemFactoryAsset_System>(Module_DEPRECATED);
				Module_DEPRECATED = nullptr;
			}
		}
		else if (Ar.CustomVer(FFortniteMainBranchObjectVersion::GUID) < FFortniteMainBranchObjectVersion::UAFAssetData)
		{
			if (Asset_DEPRECATED != nullptr)
			{
				AssetData = UE::UAF::FAssetDataFactory::CreateUAFAssetDataFromObject<FUAFSystemFactoryAsset>(Asset_DEPRECATED);
				Asset_DEPRECATED = nullptr;
			}
		}
		PRAGMA_ENABLE_DEPRECATION_WARNINGS
	}
#endif
}

float UUAFComponent::GetClockDeltaTime(float InTickDeltaTime) const
{
	// The engine applies an owner's CustomTimeDilation only to component tick functions, and System events are plain tick functions
	const AActor* Owner = GetOwner();
	if (Owner == nullptr || UE::UAF::Private::CVarApplyActorTimeDilation.GetValueOnAnyThread() == 0)
	{
		return InTickDeltaTime;
	}

	// Benign race with game thread writes, the same unsynchronized read FActorComponentTickFunction::ExecuteTickHelper makes
	// for bRunOnAnyThread component ticks
	return InTickDeltaTime * Owner->CustomTimeDilation;
}

UE::UAF::ISystemOutputAdapter::FInputData UUAFComponent::GetInputData() const
{
	return UE::UAF::ISystemOutputAdapter::FInputData(CachedSkeletalMeshComponent.Get());
}

void UUAFComponent::SignalOutputWritten(const UE::UAF::FModuleTaskContext& InContext)
{
	if (SkeletalMeshComponentOutputMode == EUAFSkeletalMeshComponentOutputMode::WriteToSkeletalMeshComponentPose)
	{
		InContext.AccessComponent<FUAFSystemOutputComponent>([this](FUAFSystemOutputComponent& InOutputPoseComponent)
		{
			const bool bHasWrittenThisFrame = InOutputPoseComponent.bHasWrittenThisFrame;
			InOutputPoseComponent.GenerateRenderData(WriteSerialNumber, [this, &InOutputPoseComponent, bHasWrittenThisFrame](uint32 InSerialNumber, const FAnimNextGraphLODPose& InPose, const FAnimNextGraphReferencePose& InRefPose)
			{
				WriteSerialNumber = InSerialNumber;

				USkeletalMeshComponent* MeshComponent = CachedSkeletalMeshComponent.Get();
				if (MeshComponent == nullptr)
				{
					return;
				}

				// If we have multiple writes and haven't snapshotted the previous pose. Do that now so we can later present a single clean before / after pose for motion vectors to the renderer.
				if (bHasWrittenThisFrame && InOutputPoseComponent.PreviousPoseSnapshot.Num() == 0)
				{
					InOutputPoseComponent.PreviousPoseSnapshot = MeshComponent->GetPreviousComponentTransformsArray();
				}

				// TODO: for now, hook the legacy output pose path. this needs a refactor of skel mesh component to work better
				FRigUnit_AnimNextWriteSkeletalMeshComponentPose::WritePose(MeshComponent, InPose);
			});
		});
	}
}

void UUAFComponent::SignalOutputFinalized(const UE::UAF::FModuleTaskContext& InContext)
{
	if (SkeletalMeshComponentOutputMode == EUAFSkeletalMeshComponentOutputMode::WriteToSkeletalMeshComponentPose)
	{
		if (!UE::Anim::Private::GUseDeferredRenderDataUpdate)
		{
			// Render data was sent inline per write, nothing to finalize.
			return;
		}

		FAnimNextModuleInstance* ModuleInstance = InContext.GetModuleInstance();
		InContext.AccessComponent<FUAFSystemOutputComponent>([this, ModuleInstance](FUAFSystemOutputComponent& InOutputPoseComponent)
		{
			ModuleInstance->RunTaskOnGameThreadAfterTick(
				[WeakComponent = CachedSkeletalMeshComponent, &InOutputPoseComponent]()
			{
				USkeletalMeshComponent* MeshComponent = WeakComponent.Get();
				if (MeshComponent == nullptr)
				{
					return;
				}

				// Re-inject the true previous-frame pose for motion vectors
				TArray<FTransform>& PreviousPoseSnapshot = InOutputPoseComponent.PreviousPoseSnapshot;
				TArray<FTransform>& PreviousTransforms = MeshComponent->GetEditableComponentSpaceTransforms();
				if (PreviousPoseSnapshot.Num() > 0 && ensure(PreviousPoseSnapshot.Num() == PreviousTransforms.Num()))
				{
					PreviousTransforms = MoveTemp(PreviousPoseSnapshot);
				}

				// No render work needed here since GUseDeferredRenderDataUpdate already queued an end of frame update
				// In particular via calls to MarkRenderTransformDirty / MarkRenderDynamicDataDirty.
			});
		});
	}
}

void UUAFComponent::BlueprintSetVariable(FName Name, int32 Value)
{
	checkNoEntry();
}

DEFINE_FUNCTION(UUAFComponent::execBlueprintSetVariable)
{
	using namespace UE::UAF;

	// Read wildcard Value input.
	Stack.MostRecentPropertyAddress = nullptr;
	Stack.MostRecentPropertyContainer = nullptr;

	P_GET_PROPERTY(FNameProperty, Name);

	Stack.StepCompiledIn<FProperty>(nullptr);
	const FProperty* ValueProp = CastField<FProperty>(Stack.MostRecentProperty);
	const void* ContainerPtr = Stack.MostRecentPropertyContainer;

	P_FINISH;

	if (!ValueProp || !ContainerPtr)
	{
		FBlueprintExceptionInfo ExceptionInfo(
			EBlueprintExceptionType::AbortExecution,
			NSLOCTEXT("UAFComponent", "UAFComponent_SetVariableError", "Failed to resolve the Value for Set Variable")
		);

		FBlueprintCoreDelegates::ThrowScriptException(P_THIS, Stack, ExceptionInfo);
		return;
	}

	if (Name == NAME_None)
	{
		FBlueprintExceptionInfo ExceptionInfo(
			EBlueprintExceptionType::NonFatalError,
			NSLOCTEXT("UAFComponent", "UAFComponent_SetVariableInvalidNameWarning", "Invalid variable name supplied to Set Variable")
		);

		FBlueprintCoreDelegates::ThrowScriptException(P_THIS, Stack, ExceptionInfo);
		return;
	}

	EPropertyBagResult Result = EPropertyBagResult::Success;

	P_NATIVE_BEGIN;

	{
		FAnimNextParamType Type = FAnimNextParamType::FromProperty(ValueProp);
		const uint8* ValuePtr = ValueProp->ContainerPtrToValuePtr<uint8>(ContainerPtr);
		PRAGMA_DISABLE_DEPRECATION_WARNINGS
		Result = P_THIS->SetVariableInternal(FUAFInputVariableReference(FAnimNextVariableReference(Name)), Type, TConstArrayView<uint8>(ValuePtr, ValueProp->GetElementSize()));
		PRAGMA_ENABLE_DEPRECATION_WARNINGS
	}

	P_NATIVE_END;

	switch (Result)
	{
	case EPropertyBagResult::Success:
		break;
	case EPropertyBagResult::TypeMismatch:
		{
			FBlueprintExceptionInfo ExceptionInfo(
				EBlueprintExceptionType::NonFatalError,
				FText::Format(NSLOCTEXT("UAFComponent", "UAFComponent_SetVariableTypeMismatch", "Incompatible type supplied for variable '{0}'"), FText::FromName(Name))
			);

			FBlueprintCoreDelegates::ThrowScriptException(P_THIS, Stack, ExceptionInfo);
			break;
		}
	case EPropertyBagResult::PropertyNotFound:
		{
			FBlueprintExceptionInfo ExceptionInfo(
				EBlueprintExceptionType::NonFatalError,
				FText::Format(NSLOCTEXT("UAFComponent", "UAFComponent_SetVariableNotFoundWarning", "Unknown variable name '{0}' supplied to Set Variable"), FText::FromName(Name))
			);

			FBlueprintCoreDelegates::ThrowScriptException(P_THIS, Stack, ExceptionInfo);
			break;
		}
	case EPropertyBagResult::OutOfBounds:
	case EPropertyBagResult::DuplicatedValue:
		{
			FBlueprintExceptionInfo ExceptionInfo(
				EBlueprintExceptionType::NonFatalError,
				FText::Format(NSLOCTEXT("UAFComponent", "UAFComponent_SetVariableUnknownWarning", "Unexpected internal error when calling Set Variable for '{0}'"), FText::FromName(Name))
			);

			FBlueprintCoreDelegates::ThrowScriptException(P_THIS, Stack, ExceptionInfo);
			break;
		}
	}
}

void UUAFComponent::BlueprintSetVariableReference(const FUAFInputVariableReference& Variable, const int32& Value)
{
	checkNoEntry();
}

void UUAFComponent::BlueprintGetVariableReference(const FUAFInputVariableReference& Variable, int32& Value)
{
	checkNoEntry();
}

bool UUAFComponent::BlueprintGetOutputVariableReference(const FUAFOutputVariableReference& Variable, int32& Value)
{
	checkNoEntry();
	return false;
}

DEFINE_FUNCTION(UUAFComponent::execBlueprintGetOutputVariableReference)
{
	P_GET_STRUCT_REF(FUAFOutputVariableReference, Variable);
	Stack.MostRecentPropertyAddress = nullptr;
	Stack.StepCompiledIn<FProperty>(nullptr);
	const FProperty* TargetProperty = Stack.MostRecentProperty;
	void* TargetMemory = Stack.MostRecentPropertyAddress;
	P_FINISH;

	EPropertyBagResult Result = EPropertyBagResult::PropertyNotFound;
	P_NATIVE_BEGIN;
	if (TargetProperty && TargetMemory)
	{
		Result = P_THIS->ReadVariableInternal(Variable, FAnimNextParamType::FromProperty(TargetProperty),
			[TargetProperty, TargetMemory](TConstArrayView<uint8> Memory)
			{
				check(TargetProperty->GetSize() == Memory.Num());
				TargetProperty->CopyCompleteValue(TargetMemory, Memory.GetData());
			});
	}
	*static_cast<bool*>(RESULT_PARAM) = Result == EPropertyBagResult::Success;
	P_NATIVE_END;
}

DEFINE_FUNCTION(UUAFComponent::execBlueprintSetVariableReference)
{
	using namespace UE::UAF;

	P_GET_STRUCT_REF(FUAFInputVariableReference, Variable);

	const FProperty* VariableProperty = Variable.ResolveProperty();
	if (VariableProperty == nullptr)
	{
		P_FINISH;

		FBlueprintExceptionInfo ExceptionInfo(
			EBlueprintExceptionType::AbortExecution,
			FText::Format(NSLOCTEXT("UAFComponent", "UAFComponent_SetVariablePropertyError", "Failed to resolve the property {0} of variable reference"), FText::FromName(Variable.GetName()))
		);

		FBlueprintCoreDelegates::ThrowScriptException(P_THIS, Stack, ExceptionInfo);
		return;
	}

	if (Variable.GetName() == NAME_None || Variable.GetObject() == nullptr)
	{
		P_FINISH;

		FBlueprintExceptionInfo ExceptionInfo(
			EBlueprintExceptionType::NonFatalError,
			NSLOCTEXT("UAFComponent", "UAFComponent_SetVariableInvalidWarning", "Invalid variable supplied to Set Variable")
		);

		FBlueprintCoreDelegates::ThrowScriptException(P_THIS, Stack, ExceptionInfo);
		return;
	}

	// Read wildcard Value input.
	Stack.MostRecentPropertyAddress = nullptr;
	Stack.MostRecentPropertyContainer = nullptr;

	EPropertyBagResult Result = EPropertyBagResult::Success;
	{
		uint8* TempStorage = (uint8*)FMemory_Alloca_Aligned(VariableProperty->GetElementSize(), VariableProperty->GetMinAlignment());
		VariableProperty->InitializeValue(TempStorage);

		Stack.StepCompiledIn(TempStorage, VariableProperty->GetClass());

		P_FINISH;
		
		P_NATIVE_BEGIN;

		{
			FAnimNextParamType Type = FAnimNextParamType::FromProperty(VariableProperty);
			Result = P_THIS->SetVariableInternal(Variable, Type, TConstArrayView<uint8>(TempStorage, VariableProperty->GetElementSize()));
		}

		P_NATIVE_END;

		VariableProperty->DestroyValue(TempStorage);
	}

	switch (Result)
	{
	case EPropertyBagResult::Success:
		break;
	case EPropertyBagResult::TypeMismatch:
		{
			FBlueprintExceptionInfo ExceptionInfo(
				EBlueprintExceptionType::NonFatalError,
				FText::Format(NSLOCTEXT("UAFComponent", "UAFComponent_SetVariableTypeMismatch", "Incompatible type supplied for variable '{0}'"), FText::FromName(Variable.GetName()))
			);

			FBlueprintCoreDelegates::ThrowScriptException(P_THIS, Stack, ExceptionInfo);
			break;
		}
	case EPropertyBagResult::PropertyNotFound:
		{
			FBlueprintExceptionInfo ExceptionInfo(
				EBlueprintExceptionType::NonFatalError,
				FText::Format(NSLOCTEXT("UAFComponent", "UAFComponent_SetVariableNotFoundWarning", "Unknown variable name '{0}' supplied to Set Variable"), FText::FromName(Variable.GetName()))
			);

			FBlueprintCoreDelegates::ThrowScriptException(P_THIS, Stack, ExceptionInfo);
			break;
		}
	case EPropertyBagResult::OutOfBounds:
	case EPropertyBagResult::DuplicatedValue:
		{
			FBlueprintExceptionInfo ExceptionInfo(
				EBlueprintExceptionType::NonFatalError,
				FText::Format(NSLOCTEXT("UAFComponent", "UAFComponent_SetVariableUnknownWarning", "Unexpected internal error when calling Set Variable for '{0}'"), FText::FromName(Variable.GetName()))
			);

			FBlueprintCoreDelegates::ThrowScriptException(P_THIS, Stack, ExceptionInfo);
			break;
		}
	}
}

DEFINE_FUNCTION(UUAFComponent::execBlueprintGetVariableReference)
{
	using namespace UE::UAF;

	P_GET_STRUCT_REF(FUAFInputVariableReference, Variable);

	const FProperty* VariableProperty = Variable.ResolveProperty();
	if (VariableProperty == nullptr)
	{
		P_FINISH;

		FBlueprintExceptionInfo ExceptionInfo(
			EBlueprintExceptionType::AbortExecution,
			FText::Format(NSLOCTEXT("UAFComponent", "UAFComponent_GetVariablePropertyError", "Failed to resolve the property {0} of variable reference"), FText::FromName(Variable.GetName()))
		);

		FBlueprintCoreDelegates::ThrowScriptException(P_THIS, Stack, ExceptionInfo);
		return;
	}
	
	if (Variable.GetName() == NAME_None || Variable.GetObject() == nullptr)
	{
		P_FINISH;

		FBlueprintExceptionInfo ExceptionInfo(
			EBlueprintExceptionType::NonFatalError,
			NSLOCTEXT("UAFComponent", "UAFComponent_GetVariableInvalidWarning", "Invalid variable supplied to Get Variable")
		);

		FBlueprintCoreDelegates::ThrowScriptException(P_THIS, Stack, ExceptionInfo);
		return;
	}

	// Read wildcard Value input.
	Stack.MostRecentPropertyAddress = nullptr;
	Stack.MostRecentPropertyContainer = nullptr;
	Stack.StepCompiledIn<FProperty>(nullptr);

	const FProperty* TargetProperty = Stack.MostRecentProperty;
	void* TargetPtr = Stack.MostRecentPropertyAddress;

	P_FINISH;
	
	if (!TargetProperty || !TargetPtr)
	{
		FBlueprintExceptionInfo ExceptionInfo(
			EBlueprintExceptionType::AbortExecution,
			NSLOCTEXT("UAFComponent", "UAFComponent_GetVariableInvalidValueWarning", "Failed to resolve the value for Get Variable")
		);
		
		FBlueprintCoreDelegates::ThrowScriptException(P_THIS, Stack, ExceptionInfo);
		return;
	}

	if (!TargetProperty->SameType(VariableProperty))
	{
		FBlueprintExceptionInfo ExceptionInfo(
			EBlueprintExceptionType::AbortExecution,
			NSLOCTEXT("UAFComponent", "UAFComponent_GetVariablePropertyTypeMismatchWarning", "Pin property type does not match variable property type")
		);
		
		FBlueprintCoreDelegates::ThrowScriptException(P_THIS, Stack, ExceptionInfo);
		return;
	}

	EPropertyBagResult Result = EPropertyBagResult::Success;
	
	P_NATIVE_BEGIN;
	{
		FAnimNextParamType Type = FAnimNextParamType::FromProperty(VariableProperty);

		Result = P_THIS->ReadVariableInternal(Variable, Type, [TargetProperty, TargetPtr](TConstArrayView<uint8> VariableValue)
			{
				check(TargetProperty->GetElementSize() == VariableValue.Num());
				TargetProperty->CopyCompleteValue(TargetPtr, VariableValue.GetData());
			});
	}
	P_NATIVE_END;

	switch (Result)
	{
	case EPropertyBagResult::Success:
		{
			break;
		}
	case EPropertyBagResult::TypeMismatch:
		{
			FBlueprintExceptionInfo ExceptionInfo(
				EBlueprintExceptionType::NonFatalError,
				FText::Format(NSLOCTEXT("UAFComponent", "UAFComponent_GetVariableTypeMismatch", "Incompatible type supplied for variable '{0}'"), FText::FromName(Variable.GetName()))
			);

			FBlueprintCoreDelegates::ThrowScriptException(P_THIS, Stack, ExceptionInfo);
			break;
		}
	case EPropertyBagResult::PropertyNotFound:
		{
			FBlueprintExceptionInfo ExceptionInfo(
				EBlueprintExceptionType::NonFatalError,
				FText::Format(NSLOCTEXT("UAFComponent", "UAFComponent_GetVariableNotFoundWarning", "Unknown variable name '{0}' supplied to Get Variable"), FText::FromName(Variable.GetName()))
			);

			FBlueprintCoreDelegates::ThrowScriptException(P_THIS, Stack, ExceptionInfo);
			break;
		}
	case EPropertyBagResult::OutOfBounds:
	case EPropertyBagResult::DuplicatedValue:
		{
			FBlueprintExceptionInfo ExceptionInfo(
				EBlueprintExceptionType::NonFatalError,
				FText::Format(NSLOCTEXT("UAFComponent", "UAFComponent_GetVariableUnknownWarning", "Unexpected internal error when calling Get Variable for '{0}'"), FText::FromName(Variable.GetName()))
			);

			FBlueprintCoreDelegates::ThrowScriptException(P_THIS, Stack, ExceptionInfo);
			break;
		}
	}
}

FUAFInputVariableReference UUAFComponent::ResolveNameOnlyVariable(const FUAFInputVariableReference& InVariable) const
{
	if (InVariable.GetObject() != nullptr || InVariable.IsNone() || !InputVariableContext.IsValid())
	{
		return InVariable;
	}

	const UObject* Provider = InputVariableContext->FindProviderByName(InVariable.GetName());
	return Provider != nullptr ? FUAFInputVariableReference::FromName(InVariable.GetName(), Provider) : InVariable;
}

EPropertyBagResult UUAFComponent::SetVariableInternal(const FUAFInputVariableReference& InVariable, const FAnimNextParamType& InType, TConstArrayView<uint8> InNewValue)
{
	return SystemReference.SetVariable(ResolveNameOnlyVariable(InVariable), InType, InNewValue);
}

EPropertyBagResult UUAFComponent::GetVariableInternal(const FUAFInputVariableReference& InInputVariable, const FAnimNextParamType& InType, TArrayView<uint8> OutNewValue)
{
	const FUAFInputVariableReference InVariable = ResolveNameOnlyVariable(InInputVariable);
	const FProperty* Property = InVariable.ResolveProperty();
	if (Property)
	{
		return SystemReference.ReadVariable(InVariable, InType, [&](TConstArrayView<uint8> VariableValue)
		{
			check(OutNewValue.Num() == VariableValue.Num());
			Property->CopyCompleteValue(OutNewValue.GetData(), VariableValue.GetData());
		});
	}
	return EPropertyBagResult::PropertyNotFound;
}

bool UUAFComponent::GetBoneTransformWorld(const FUAFBoneTransformLabelBinding& InBinding, FTransform& OutWorldTransform) const
{
	bool bResolved = false;
	FTransform ComponentSpace = FTransform::Identity;
	FTransform PoseToWorld = FTransform::Identity;
	bool bHavePoseToWorld = false;

	// @TODO: UUAFComponent is always bound to SkeletalMeshComponent right now per GetInputData. 
	// Consider adding an equivalent of this method to ISystemOutputAdapter / Verse pipeline
	
	const UAbstractSkeletonLabelBinding* ResolvedLabelBinding = nullptr;
	SystemReference.ReadComponent<FUAFAbstractSkeletonBindingComponent>(
		[&ResolvedLabelBinding](TConstStructView<FUAFAbstractSkeletonBindingComponent> InView)
		{
			ResolvedLabelBinding = InView.Get().GetLabelBinding();
		});

	// ReadComponent is the GT-safe synchronous accessor, the output component retains this frame's pose to resolve against.
	SystemReference.ReadComponent<FUAFSystemOutputComponent>(
		[&InBinding, ResolvedLabelBinding, &ComponentSpace, &bResolved, &PoseToWorld, &bHavePoseToWorld](TConstStructView<FUAFSystemOutputComponent> InView)
		{
			const FUAFSystemOutputComponent& OutputComponent = InView.Get();
			bResolved = UE::UAF::AbstractSkeleton::FUtils::GetComponentSpaceTransform(InBinding, ResolvedLabelBinding, &OutputComponent.GetCurrentPose(), ComponentSpace);

			// World anchor: the skeletal mesh component's world transform (offset from the actor on a character).
			if (const USkeletalMeshComponent* MeshComponent = OutputComponent.GetSkeletalMeshComponent())
			{
				PoseToWorld = MeshComponent->GetComponentTransform();
				bHavePoseToWorld = true;
			}
		});

	if (!bResolved)
	{
		ensureMsgf(false, TEXT("UUAFComponent::GetBoneTransformWorld: bone-transform label did not resolve off the live system output pose (no live system, no skeleton, or unbound label). Returning identity."));
		OutWorldTransform = FTransform::Identity;
		return false;
	}

	if (!bHavePoseToWorld)
	{
		PoseToWorld = GetOwner() != nullptr ? GetOwner()->GetActorTransform() : FTransform::Identity;
	}

	OutWorldTransform = ComponentSpace * PoseToWorld;
	return true;
}

EPropertyBagResult UUAFComponent::WriteVariableInternal(const FUAFInputVariableReference& InVariable, const FAnimNextParamType& InType, TFunctionRef<void(TArrayView<uint8>)> InFunction)
{
	return SystemReference.WriteVariable(InVariable, InType, InFunction);
}

EPropertyBagResult UUAFComponent::ReadVariableInternal(const FUAFInputVariableReference& InVariable, const FAnimNextParamType& InType, TFunctionRef<void(TConstArrayView<uint8>)> InFunction)
{
	return SystemReference.ReadVariable(InVariable, InType, InFunction);
}

EPropertyBagResult UUAFComponent::ReadVariableInternal(const FUAFOutputVariableReference& InVariable, const FAnimNextParamType& InType, TFunctionRef<void(TConstArrayView<uint8>)> InFunction)
{
	return SystemReference.ReadVariable(InVariable, InType, InFunction);
}

#if UAF_VARIABLE_OVERRIDES_ENABLED
EPropertyBagResult UUAFComponent::DebugGetVariable(const FAnimNextVariableReference& InVariable, const FAnimNextParamType& InType, TArrayView<uint8> OutValue) const
{
	check(IsInGameThread());
	return SystemReference.DebugGetVariableAnyScope(InVariable, InType, OutValue);
}

bool UUAFComponent::SetVariableOverride(FStringView InPropertyPath, FStringView InValue, FString& OutError)
{
	check(IsInGameThread());

	const FAnimNextModuleInstance* Instance = SystemReference.Ptr.Get();
	if (Instance == nullptr)
	{
		// Paths and types are resolved against the running system, so there is nothing to match against before one exists
		OutError = TEXT("No system is running on this component");
		return false;
	}

	const bool bWasAllocated = VariableOverrides.IsValid();
	if (!bWasAllocated)
	{
		VariableOverrides = MakeUnique<UE::UAF::Debug::FUAFVariableOverrides>();
	}

	if (!VariableOverrides->SetOverride(*Instance, InPropertyPath, InValue, OutError))
	{
		// Do not leave storage behind for a call that recorded nothing
		if (!bWasAllocated)
		{
			VariableOverrides.Reset();
		}
		return false;
	}

	return true;
}

bool UUAFComponent::ClearVariableOverride(FStringView InPropertyPath)
{
	check(IsInGameThread());

	if (!VariableOverrides.IsValid())
	{
		return false;
	}

	// Passing the instance lets the override put the variable's pre-override value back. Null when
	// nothing is running, in which case there is nothing to restore into.
	const bool bCleared = VariableOverrides->ClearOverride(InPropertyPath, SystemReference.Ptr.Get());
	if (VariableOverrides->IsEmpty())
	{
		VariableOverrides.Reset();
	}

	return bCleared;
}

void UUAFComponent::ClearVariableOverrides()
{
	check(IsInGameThread());

	if (VariableOverrides.IsValid())
	{
		// Restore before dropping the storage, otherwise the last applied value just persists
		VariableOverrides->ClearAllOverrides(SystemReference.Ptr.Get());
		VariableOverrides.Reset();
	}
}

bool UUAFComponent::HasVariableOverrides() const
{
	return VariableOverrides.IsValid() && !VariableOverrides->IsEmpty();
}

void UUAFComponent::ForEachVariableOverride(TFunctionRef<void(const FAnimNextVariableReference&, EUAFVariableScope, const FString&)> InFunction) const
{
	if (VariableOverrides.IsValid())
	{
		VariableOverrides->ForEachOverride(InFunction);
	}
}

void UUAFComponent::ApplyVariableOverrides(const FUAFAssetInstance& InInstance, UE::UAF::Debug::EVariableOverrideApplyPhase InPhase) const
{
	// Null on every component nobody is debugging, which is the case this has to stay cheap for
	if (VariableOverrides.IsValid())
	{
		VariableOverrides->ApplyOverrides(InInstance, InPhase);
	}
}

void UUAFComponent::ApplyVariableOverrides(UE::UAF::Debug::EVariableOverrideApplyPhase InPhase) const
{
	if (const FAnimNextModuleInstance* Instance = SystemReference.Ptr.Get())
	{
		ApplyVariableOverrides(*Instance, InPhase);
	}
}

void UUAFComponent::ApplyVariableOverrides() const
{
	ApplyVariableOverrides(UE::UAF::Debug::EVariableOverrideApplyPhase::InputScope);
	ApplyVariableOverrides(UE::UAF::Debug::EVariableOverrideApplyPhase::InstanceScopes);
}

void UUAFComponent::AddReferencedObjects(UObject* InThis, FReferenceCollector& Collector)
{
	Super::AddReferencedObjects(InThis, Collector);

	UUAFComponent* This = CastChecked<UUAFComponent>(InThis);
	if (This->VariableOverrides.IsValid())
	{
		This->VariableOverrides->AddReferencedObjects(Collector);
	}
}
#endif // UAF_VARIABLE_OVERRIDES_ENABLED

void UUAFComponent::Activate(bool bReset)
{
	if (bReset || ShouldActivate())
	{
		SystemReference.SetEnabled(true);
		SetActiveFlag(true);
		OnComponentActivated.Broadcast(this, bReset);
	}
}

void UUAFComponent::Deactivate()
{
	if (!ShouldActivate())
	{
		SystemReference.SetEnabled(false);
		SetActiveFlag(false);
		OnComponentDeactivated.Broadcast(this);
	}
}

void UUAFComponent::ShowDebugDrawing(bool bInShowDebugDrawing)
{
#if UE_ENABLE_DEBUG_DRAWING
	bShowDebugDrawing = bInShowDebugDrawing;
	SystemReference.ShowDebugDrawing(bInShowDebugDrawing);
#endif
}

void UUAFComponent::QueueTask(FName InModuleEventName, TUniqueFunction<void(const UE::UAF::FModuleTaskContext&)>&& InTaskFunction, UE::UAF::ETaskRunLocation InLocation)
{
	using namespace UE::UAF;

	SystemReference.QueueTask(InModuleEventName, MoveTemp(InTaskFunction), InLocation);
}

void UUAFComponent::QueueInputTraitEvent(FAnimNextTraitEventPtr Event)
{
	using namespace UE::UAF;

	SystemReference.QueueInputTraitEvent(Event);
}

const FTickFunction* UUAFComponent::FindTickFunction(FName InEventName) const
{
	return SystemReference.FindTickFunction(InEventName);
}

bool UUAFComponent::RunEventByName_ThreadUnsafe(FName InEventName, float InDeltaTime)
{
	return SystemReference.RunEventByName_ThreadUnsafe(InEventName, InDeltaTime);
}

bool UUAFComponent::RunEventByName_ThreadUnsafe(FName InEventName, float InDeltaTime, const FInstancedPropertyBag& InArguments)
{
	return SystemReference.RunEventByName_ThreadUnsafe(InEventName, InDeltaTime, InArguments);
}

void UUAFComponent::AddPrerequisite(UObject* InObject, FTickFunction& InTickFunction, FName InEventName)
{
	SystemReference.AddDependency(InObject, InTickFunction, InEventName, UE::UAF::ESystemDependency::Prerequisite);
}

void UUAFComponent::AddComponentPrerequisite(UActorComponent* InComponent, FName InEventName)
{
	if (InComponent)
	{
		AddPrerequisite(InComponent, InComponent->PrimaryComponentTick, InEventName);
	}
}

void UUAFComponent::AddSubsequent(UObject* InObject, FTickFunction& InTickFunction, FName InEventName)
{
	SystemReference.AddDependency(InObject, InTickFunction, InEventName, UE::UAF::ESystemDependency::Subsequent);
}

void UUAFComponent::AddComponentSubsequent(UActorComponent* InComponent, FName InEventName)
{
	if (InComponent)
	{
		AddSubsequent(InComponent, InComponent->PrimaryComponentTick, InEventName);
	}
}

void UUAFComponent::RemovePrerequisite(UObject* InObject, FTickFunction& InTickFunction, FName InEventName)
{
	SystemReference.RemoveDependency(InObject, InTickFunction, InEventName, UE::UAF::ESystemDependency::Prerequisite);
}

void UUAFComponent::RemoveComponentPrerequisite(UActorComponent* InComponent, FName InEventName)
{
	if (InComponent)
	{
		RemovePrerequisite(InComponent, InComponent->PrimaryComponentTick, InEventName);
	}
}

void UUAFComponent::RemoveSubsequent(UObject* InObject, FTickFunction& InTickFunction, FName InEventName)
{
	SystemReference.RemoveDependency(InObject, InTickFunction, InEventName, UE::UAF::ESystemDependency::Subsequent);
}

void UUAFComponent::RemoveComponentSubsequent(UActorComponent* InComponent, FName InEventName)
{
	if (InComponent)
	{
		RemoveSubsequent(InComponent, InComponent->PrimaryComponentTick, InEventName);
	}
}

void UUAFComponent::AddModuleEventPrerequisite(FName InEventName, UUAFComponent* OtherAnimNextComponent, FName OtherEventName)
{
	if (!OtherAnimNextComponent)
	{
		UE_LOGF(LogAnimation, Warning, "UAFComponent::AddModuleEventPrerequisite called with null OtherAnimNextComponent");
	}
	else if (OtherAnimNextComponent == this)
	{
		UE_LOGF(LogAnimation, Warning, "UAFComponent::AddModuleEventPrerequisite called using the same component");
	}
	else
	{
		SystemReference.AddSystemEventDependency(InEventName, OtherAnimNextComponent->GetSystemReference(), OtherEventName, UE::UAF::ESystemDependency::Prerequisite);
	}
}

void UUAFComponent::AddModuleEventSubsequent(FName InEventName, UUAFComponent* OtherAnimNextComponent, FName OtherEventName)
{
	if (!OtherAnimNextComponent)
	{
		UE_LOGF(LogAnimation, Warning, "UAFComponent::AddModuleEventSubsequent called with null OtherAnimNextComponent");
	}
	else if (OtherAnimNextComponent == this)
	{
		UE_LOGF(LogAnimation, Warning, "UAFComponent::AddModuleEventSubsequent called using the same component");
	}
	else
	{
		SystemReference.AddSystemEventDependency(InEventName, OtherAnimNextComponent->GetSystemReference(), OtherEventName, UE::UAF::ESystemDependency::Subsequent);
	}
}

void UUAFComponent::RemoveModuleEventPrerequisite(FName InEventName, UUAFComponent* OtherAnimNextComponent, FName OtherEventName)
{
	if (!OtherAnimNextComponent)
	{
		UE_LOGF(LogAnimation, Warning, "UAFComponent::RemoveModuleEventPrerequisite called with null OtherAnimNextComponent");
	}
	else if (OtherAnimNextComponent == this)
	{
		UE_LOGF(LogAnimation, Warning, "UAFComponent::RemoveModuleEventPrerequisite called using the same component");
	}
	else
	{
		SystemReference.RemoveSystemEventDependency(InEventName, OtherAnimNextComponent->GetSystemReference(), OtherEventName, UE::UAF::ESystemDependency::Prerequisite);
	}
}

void UUAFComponent::RemoveModuleEventSubsequent(FName InEventName, UUAFComponent* OtherAnimNextComponent, FName OtherEventName)
{
	if (!OtherAnimNextComponent)
	{
		UE_LOGF(LogAnimation, Warning, "UAFComponent::RemoveModuleEventSubsequent called with null OtherAnimNextComponent");
	}
	else if (OtherAnimNextComponent == this)
	{
		UE_LOGF(LogAnimation, Warning, "UAFComponent::RemoveModuleEventSubsequent called using the same component");
	}
	else
	{
		SystemReference.RemoveSystemEventDependency(InEventName, OtherAnimNextComponent->GetSystemReference(), OtherEventName, UE::UAF::ESystemDependency::Subsequent);
	}
}

FUAFWeakSystemReference UUAFComponent::GetSystemReference() const
{
	return FUAFWeakSystemReference(SystemReference);
}

void UUAFComponent::SetAsset(TInstancedStruct<FUAFSystemFactoryAsset>&& InAssetData)
{
	if (ensure(!IsRegistered()))
	{
		SetAssetInternal(MoveTemp(InAssetData));
	}
}

namespace UE::UAF::Private
{
struct FSystemInputBinding
{
	FAnimNextVariableReference Variable;
	TWeakObjectPtr<UUAFComponent> Component;
};

struct FComponentInputBinding
{
	FAnimNextVariableReference Variable;
	TWeakObjectPtr<USkeletalMeshComponent> Component;
};
} // namespace UE::UAF::Private

void UUAFComponent::BlueprintSetInputBinding(const FUAFInputVariableReference& InVariable, UActorComponent* InComponent)
{
	using namespace UE::UAF::Private;

	check(IsInGameThread());
	AActor* Owner = GetOwner();
	check(Owner);
	
	if (InVariable.IsValid())
	{
		if (SystemReference.IsValid())
		{
			// Fetch the current value
			FUAFValueBundle ExistingBundleValue;
			const EPropertyBagResult ExistingRead = SystemReference.ReadVariable(ResolveNameOnlyVariable(InVariable), FAnimNextParamType::GetType<FUAFValueBundle>(),
				[&ExistingBundleValue](TConstArrayView<uint8> VariableValue)
			{
				check(sizeof(ExistingBundleValue) == VariableValue.Num());
				FUAFValueBundle::StaticStruct()->CopyScriptStruct(&ExistingBundleValue, VariableValue.GetData());
			});
			
			if (ExistingRead != EPropertyBagResult::Success)
			{
				UE_LOGF(LogAnimation, Warning, "Cannot bind '%ls': an Input-scope value bundle is required.", *InVariable.GetName().ToString());
				return;
			}

			// Handle any previously bound inputs
			TWeakObjectPtr<UActorComponent>* PreviouslyBoundActorComponentPtr = InputToComponentMappings.Find(InVariable);
			if (PreviouslyBoundActorComponentPtr)
			{
				// Cache old value
				const TWeakObjectPtr<UActorComponent> PreviouslyBoundActorComponent = *PreviouslyBoundActorComponentPtr;
				
				// Update cached binding component (if valid)
				if (InComponent)
				{
					*PreviouslyBoundActorComponentPtr = InComponent;
				}
				else
				{
					InputToComponentMappings.Remove(InVariable);
				}				
				
				TArray<TWeakObjectPtr<UActorComponent>> ValueArray;
				InputToComponentMappings.GenerateValueArray(ValueArray);
				
                if (!ValueArray.Contains(PreviouslyBoundActorComponent))
                {
                    // There are _no_ other bindings against this actor component, so we should remove tick dependencies accordingly
                    if (UActorComponent* Component = PreviouslyBoundActorComponent.Get())
                    {
	                    if (UUAFComponent* UAFComponent = Cast<UUAFComponent>(Component))
	                    {
		                    const UE::UAF::FSystemReference& OtherSystemRef = UAFComponent->SystemReference;
		                    RemoveModuleEventPrerequisite(SystemReference.GetFirstUserEventName(), UAFComponent, OtherSystemRef.GetLastUserEventName());
	                    }
	                    else if (USkeletalMeshComponent* SkelMeshComponent = Cast<USkeletalMeshComponent>(Component))
	                    {
		                    RemoveComponentPrerequisite(SkelMeshComponent, SystemReference.GetFirstUserEventName());
	                    }
                    }
                }
			}
			
			if (UUAFComponent* UAFComponent = Cast<UUAFComponent>(InComponent))
			{
				const FSystemInputBinding SystemInputBinding = { .Variable = InVariable, .Component = UAFComponent };
				
				InputToComponentMappings.Add(InVariable, UAFComponent);
				
				// Allocate the prerequisite system in case it has not been registered yet
				SystemInputBinding.Component->AllocateSystem();

				UE::UAF::FSystemReference& InputSystem = SystemInputBinding.Component->SystemReference;
				SystemReference.AddSystemEventDependency(SystemReference.GetFirstUserEventName(), FUAFWeakSystemReference(InputSystem), InputSystem.GetLastUserEventName(), UE::UAF::ESystemDependency::Prerequisite);
				
				// Queue up task to run after last user event
				SystemReference.QueueTask(SystemReference.GetLastUserEventName(), [WeakThis = TWeakObjectPtr<UUAFComponent>(this), SystemInputBinding](const UE::UAF::FModuleTaskContext& InContext)
				{
					if (UUAFComponent* This = WeakThis.Get())
					{
						if (UUAFComponent* Component = SystemInputBinding.Component.Get())
						{
							if (!InContext.AccessInputVariable<FUAFValueBundle>(FUAFInputVariableReference(SystemInputBinding.Variable), [Component](FUAFValueBundle& InValueBundle)
							{
								InValueBundle.SetAs<UE::UAF::FVirtualValueBundle_SystemOutput>(FUAFWeakSystemReference(Component->SystemReference));
							}))
							{
								UE_LOGFMT(LogAnimation, Warning, "UUAFComponent::SetupInputOutput: Cannot bind input pose variable: '{0}'", SystemInputBinding.Variable.GetName());
							}
						}
					}
				}, UE::UAF::ETaskRunLocation::After);
			}
			else if (USkeletalMeshComponent* SkelMeshComponent = Cast<USkeletalMeshComponent>(InComponent))
			{
				const FComponentInputBinding ComponentInputBinding = { .Variable = InVariable, .Component = SkelMeshComponent };
				AddComponentPrerequisite(SkelMeshComponent, SystemReference.GetFirstUserEventName());
				
				InputToComponentMappings.Add(InVariable, SkelMeshComponent);

				SystemReference.QueueTask([WeakThis = TWeakObjectPtr<UUAFComponent>(this), ComponentInputBinding](const UE::UAF::FModuleTaskContext& InContext)
				{
					if (UUAFComponent* This = WeakThis.Get())
					{
						if (USkeletalMeshComponent* Component = ComponentInputBinding.Component.Get())
						{
							if (!InContext.AccessInputVariable<FUAFValueBundle>(FUAFInputVariableReference(ComponentInputBinding.Variable), [Component, This](FUAFValueBundle& InValueBundle)
							{
								InValueBundle.SetAs<UE::UAF::FVirtualValueBundle_ComponentOutput>(TWeakObjectPtr<USkeletalMeshComponent>(Component));
							}))
							{
								UE_LOGFMT(LogAnimation, Warning, "UUAFComponent::SetupInputOutput: Cannot bind input component pose variable: '{0}'", ComponentInputBinding.Variable.GetName());
							}
						}
					}
				});
			}
			else if (InComponent)
			{
				ensureAlwaysMsgf(false, TEXT("UUAFComponent::BlueprintSetInputBinding, Unexpected component type %s"), InComponent->GetClass() ? *InComponent->GetClass()->GetName() : TEXT("None"));
			}
			else
			{
				// Reset to ref-pose if null component
				SystemReference.QueueTask([WeakThis = TWeakObjectPtr<UUAFComponent>(this), Variable=InVariable](const UE::UAF::FModuleTaskContext& InContext)
				{
					if (UUAFComponent* This = WeakThis.Get())
					{
						if (!InContext.AccessInputVariable<FUAFValueBundle>(FUAFInputVariableReference(Variable), [This](FUAFValueBundle& InValueBundle)
						{
							InValueBundle.SetAsRefPose();
						}))
						{
							UE_LOGFMT(LogAnimation, Warning, "UUAFComponent::SetupInputOutput: Failed to reset value bundle to ref-pose variable: '{0}'", Variable.GetName());
						}
					}
				});
			}
		}
	}
}

void UUAFComponent::SetAssetFromObject(const UObject* InObject)
{
	TInstancedStruct<FUAFSystemFactoryAsset> AssetDataFromFactory = UE::UAF::FAssetDataFactory::CreateUAFAssetDataFromObject<FUAFSystemFactoryAsset>(InObject);
	if (AssetDataFromFactory.IsValid())
	{
		SetAsset(MoveTemp(AssetDataFromFactory));
	}
}

void UUAFComponent::SetAssetInternal(UE::UAF::FSystemAssetHandle&& InAssetData)
{
	AssetData = MoveTemp(InAssetData);
}

void UUAFComponent::SetAssetInternal(TConstStructView<FUAFSystemFactoryAsset> InAssetData)
{
	AssetData = InAssetData;
}

void UUAFComponent::RegisterSystem()
{
	using namespace UE::UAF;

	if (AssetData.IsValid())
	{
		check(!SystemReference.IsValid());

		if (!InputVariableContext.IsValid())
		{
			InputVariableContext = FUAFInputVariableContext::Create();
		}

		SystemReference = FSystemReference(AssetData, this, InitMethod, InputVariableContext);
		SystemReference.BindClockToProvider(*this);
		BindTransforms();
	}
}

void UUAFComponent::UnregisterSystem()
{
	UnbindTransforms();
	SystemReference.Reset();
}

bool UUAFComponent::IsModuleValid()
{
	return SystemReference.IsValid();
}

void UUAFComponent::SetupInputOutput()
{
	using namespace UE::UAF::Private;

	check(IsInGameThread());

	CachedSkeletalMeshComponent = DetermineSkeletalMeshComponent();
	const bool bValidOutputComponent = (CachedSkeletalMeshComponent != nullptr);
	if (!bValidOutputComponent)
	{
		UE_LOGFMT(LogAnimation, Warning, "UUAFComponent::SetupInputOutput: Could not find a valid mesh component to use for system output");
	}

	AActor* Owner = GetOwner();
	check(Owner);
	TArray<FSystemInputBinding> SystemInputBindings;
	SystemInputBindings.Reserve(Inputs.Num());
	for (const FUAFComponentInputDesc& InputDesc : Inputs)
	{
		if (InputDesc.Input.IsValid())
		{
			if (UUAFComponent* InputComponent = Cast<UUAFComponent>(InputDesc.Component.GetComponent(Owner)))
			{
				if (InputComponent == this)
				{
					UE_LOGFMT(LogAnimation, Warning, "UUAFComponent::SetupInputOutput: Cannot apply self as input pose");
					continue;
				}

				SystemInputBindings.Add({ .Variable = InputDesc.Input, .Component = InputComponent });
				InputToComponentMappings.Add(InputDesc.Input, InputComponent);
			}
			else
			{
				UE_LOGFMT(LogAnimation, Warning, "UUAFComponent::SetupInputOutput: Invalid input pose component specified");
			}
		}
		else
		{
			UE_LOGFMT(LogAnimation, Warning, "UUAFComponent::SetupInputOutput: Invalid input pose variable specified");
		}
	}

	// Set up tick dependencies for valid inputs
	// By default we link [Input Last Event] -> [Our First Event].
	// TODO: Allow user-specified dependencies here
	for (const FSystemInputBinding& InputBinding : SystemInputBindings)
	{
		// Allocate the prerequisite system in case it has not been registered yet
		InputBinding.Component->AllocateSystem();

		UE::UAF::FSystemReference& InputSystem = InputBinding.Component->SystemReference;
		SystemReference.AddSystemEventDependency(SystemReference.GetFirstUserEventName(), FUAFWeakSystemReference(InputSystem), InputSystem.GetLastUserEventName(), UE::UAF::ESystemDependency::Prerequisite);
	}

	// Setup system as tick prerequisite for output skeletal mesh component, this should subsequently impact any follower components/manual tick dependencies setup up against the skeletal mesh component
	if (bValidOutputComponent)
	{
		AddComponentSubsequent(CachedSkeletalMeshComponent, SystemReference.GetLastUserEventName());
	}

	BindTransforms();

	TArray<FComponentInputBinding> ComponentInputBindings;
	ComponentInputBindings.Reserve(Inputs.Num());
	
	for (const FUAFComponentInputDesc& InputDesc : Inputs)
	{
		if (InputDesc.Input.IsValid())
		{
			if (USkeletalMeshComponent* InputComponent = Cast<USkeletalMeshComponent>(InputDesc.Component.GetComponent(Owner)))
			{
				ComponentInputBindings.Add({ .Variable = InputDesc.Input, .Component = InputComponent });
				InputToComponentMappings.Add(InputDesc.Input, InputComponent);
			}
		}
		else
		{
			UE_LOGFMT(LogAnimation, Warning, "UUAFComponent::SetupInputOutput: Invalid input pose variable specified");
		}
	}
	
	for (const FComponentInputBinding& InputBinding : ComponentInputBindings)
	{
		USkeletalMeshComponent* Component = InputBinding.Component.Get();
		AddComponentPrerequisite(Component, SystemReference.GetFirstUserEventName());
	}

	SystemReference.QueueTask([WeakThis = TWeakObjectPtr<UUAFComponent>(this), bValidOutputComponent, SystemInputBindings = MoveTemp(SystemInputBindings), ComponentInputBindings = MoveTemp(ComponentInputBindings)](const UE::UAF::FModuleTaskContext& InContext)
	{
		if (UUAFComponent* This = WeakThis.Get())
		{
			if (bValidOutputComponent)
			{
				InContext.AccessComponent<FUAFSystemOutputComponent>([This](FUAFSystemOutputComponent& UAFSystemOutputComponent)
				{
					UAFSystemOutputComponent.BindSystemOutputAdapter(*This);
				});
			}

			for (const FSystemInputBinding& InputBinding : SystemInputBindings)
			{
				if (UUAFComponent* Component = InputBinding.Component.Get())
				{
					if (!InContext.AccessInputVariable<FUAFValueBundle>(FUAFInputVariableReference(InputBinding.Variable), [Component](FUAFValueBundle& InValueBundle)
					{
						InValueBundle.SetAs<UE::UAF::FVirtualValueBundle_SystemOutput>(FUAFWeakSystemReference(Component->SystemReference));
					}))
					{
						UE_LOGFMT(LogAnimation, Warning, "UUAFComponent::SetupInputOutput: Cannot bind system input pose variable: '{0}'", InputBinding.Variable.GetName());
					}
				}
			}

			for (const FComponentInputBinding& InputBinding : ComponentInputBindings)
			{
				if (USkeletalMeshComponent* Component = InputBinding.Component.Get())
				{
					if (!InContext.AccessInputVariable<FUAFValueBundle>(FUAFInputVariableReference(InputBinding.Variable), [Component, This](FUAFValueBundle& InValueBundle)
					{
						InValueBundle.SetAs<UE::UAF::FVirtualValueBundle_ComponentOutput>(TWeakObjectPtr<USkeletalMeshComponent>(Component));
					}))
					{
						UE_LOGFMT(LogAnimation, Warning, "UUAFComponent::SetupInputOutput: Cannot bind component input pose variable: '{0}'", InputBinding.Variable.GetName());
					}
				}
			}
		}
	});
}

void UUAFComponent::BindTransforms()
{
	check(IsInGameThread());

	UnbindTransforms();

	if (!SystemReference.IsValid())
	{
		return;
	}

	const auto BindSource = [this](USceneComponent* InSource, FTransformBinding& OutBinding)
	{
		OutBinding.Source = InSource;
		if (InSource != nullptr)
		{
			OutBinding.Handle = InSource->TransformUpdated.AddWeakLambda(this, [this](USceneComponent*, EUpdateTransformFlags, ETeleportType)
			{
				PushTransforms();
			});
		}
	};

	USceneComponent* MeshComponent = CachedSkeletalMeshComponent.Get();
	USceneComponent* HostComponent = GetOwner() != nullptr ? GetOwner()->GetRootComponent() : nullptr;
	BindSource(MeshComponent, MeshTransformSource);
	if (HostComponent == MeshComponent)
	{
		HostTransformSource.Source = HostComponent;
	}
	else
	{
		BindSource(HostComponent, HostTransformSource);
	}

	PushTransforms();
}

void UUAFComponent::UnbindTransforms()
{
	check(IsInGameThread());

	for (FTransformBinding* Binding : { &MeshTransformSource, &HostTransformSource })
	{
		// Garbage components still broadcast until destroyed, so remove from them too
		USceneComponent* Source = Binding->Source.Get(/*bEvenIfGarbage*/ true);
		if (Source != nullptr && Binding->Handle.IsValid())
		{
			Source->TransformUpdated.Remove(Binding->Handle);
		}
		*Binding = FTransformBinding();
	}
}

void UUAFComponent::PushTransforms() const
{
	if (const USceneComponent* MeshComponent = MeshTransformSource.Source.Get())
	{
		SystemReference.SetMeshTransform(MeshComponent->GetComponentToWorld());
	}
	if (const USceneComponent* HostComponent = HostTransformSource.Source.Get())
	{
		SystemReference.SetHostTransform(HostComponent->GetComponentToWorld());
	}
}

USkeletalMeshComponent* UUAFComponent::DetermineSkeletalMeshComponent() const
{
	AActor* Owner = GetOwner();
	if (Owner == nullptr)
	{
		return nullptr;
	}
	
	if (USkeletalMeshComponent* UserSpecifiedComponent = Cast<USkeletalMeshComponent>(OutputComponent.GetComponent(Owner)))
	{
		return UserSpecifiedComponent;
	}
	return Owner->FindComponentByClass<USkeletalMeshComponent>();
}

USkeletalMeshComponent* UUAFComponent::GetOutputSkeletalMeshComponent() const
{
	return CachedSkeletalMeshComponent ? CachedSkeletalMeshComponent.Get() : DetermineSkeletalMeshComponent();
}

void UUAFComponent::SetupCharacterMovementDependency()
{
	check(IsInGameThread());
	if (!bSetupCharacterMovementDependency || !SystemReference.IsValid())
	{
		return;
	}
	
	if (const ACharacter* OwnerCharacter = Cast<ACharacter>(GetOwner()))
	{
		if (const USkeletalMeshComponent* TargetComponent = DetermineSkeletalMeshComponent())
		{
			if (OwnerCharacter->GetMesh() == TargetComponent)
			{
				if (UCharacterMovementComponent* MovementComponent = OwnerCharacter->GetCharacterMovement())
				{
					AddComponentPrerequisite(MovementComponent, SystemReference.GetFirstUserEventName());
					bCharacterMovementDependencyHasBeenSet = true;
				}
			}
		}
	}
}

void UUAFComponent::ReleaseCharacterMovementDependency()
{
	check(IsInGameThread());

	if (bSetupCharacterMovementDependency && bCharacterMovementDependencyHasBeenSet && SystemReference.IsValid())
	{
		if (const ACharacter* OwnerCharacter = Cast<ACharacter>(GetOwner()))
		{
			if (UCharacterMovementComponent* MovementComponent = OwnerCharacter->GetCharacterMovement())
			{
				RemoveComponentPrerequisite(MovementComponent, SystemReference.GetFirstUserEventName());
				bCharacterMovementDependencyHasBeenSet = false;
			}
		}
	}
}
