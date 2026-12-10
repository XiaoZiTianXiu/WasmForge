// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AnimNodes/UAFControlRigNodeCore.h"

#include "AnimNextControlRigModule.h"
#include "AnimNextControlRigVariableProvider.h"
#include "AnimationDataSource.h"
#include "BindableValue/UAFBindableTypes.h"
#include "BindableValue/UAFBindableUtils.h"
#include "ControlRig.h"
#include "ControlRigObjectBinding.h"
#include "ControlRigRuntimeAsset.h"
#include "Graph/UAFSystemOutputComponent.h"
#include "HAL/IConsoleManager.h"
#include "Module/AnimNextModuleInstance.h"
#include "RigUnit_UAFControlRigGetScaledDeltaTime.h"
#include "RigVMCore/RigVM.h"
#include "RigVMRuntimeAsset.h"
#include "UAFAssetInstance.h"
#include "UAFControlRigUtils.h"
#include "UAFScaledDeltaTimeDataSource.h"
#include "UAF/AnimNodeCore/UAFAnimNode.h"
#include "UAF/AnimNodeCore/UAFAnimNodeUpdate.h"

namespace UE::UAF
{
	namespace ControlRigNodeCore::Private
	{
		static TAutoConsoleVariable<int32> CVarUseScaledDeltaTime(
			TEXT("a.UAF.ControlRig.UseScaledDeltaTime"),
			0,
			TEXT("0 = a Control Rig run by UAF advances at the clock delta time, ignoring the play rates above its node. ")
			TEXT("1 = it advances at the delta time scaled by those play rates."));

		// The delta time the rig advances at by default: the System's clock, without the play rates of the anim graph
		// TODO: Consider Mixer DT propagation changes. Currently it only pushes directly to UAF.
		static float GetClockDeltaTime(const FUAFAnimGraphUpdateContext& Context, const FAnimNextModuleInstance* ModuleInstance)
		{
			if (ModuleInstance != nullptr)
			{
				return ModuleInstance->GetClockDeltaTime();
			}

			// A graph updated outside a System has no clock, and the update's own delta is the nearest thing to one
			return Context.GetUpdateDeltaTime();
		}

		// Whether the rig's byte code calls Get Scaled Delta Time. The compiler lists every function the byte code calls in the VM's
		// function names, which are saved and cooked with the rig, so this is a lookup and does not need the function table resolved
		// TODO: Rig modules run their own VMs and have no data source registry, so the node inside a module never gets the source.
		static bool DoesRigReadScaledDeltaTime(TNonNullPtr<UControlRig> ControlRig)
		{
			// Keyed the way URigVM::AddRigVMFunction names a unit's method. Built once from the struct so a rename cannot leave
			// it behind. The method is named by hand because RIGVM_METHOD overloads Execute, which the checked macros reject
			static const FName ScaledDeltaTimeFunctionName(FString::Printf(TEXT("%s::Execute"),
				*FRigUnit_UAFControlRigGetScaledDeltaTime::StaticStruct()->GetStructCPPName()));

			const URigVM* VM = ControlRig->GetVM();
			return VM != nullptr && VM->GetFunctionNames().Contains(ScaledDeltaTimeFunctionName);
		}
	}

	FUAFControlRigNodeCore::FUAFControlRigNodeCore()
	{
#if WITH_EDITOR
		OnObjectsReinstancedHandle = ControlRig::FAnimNextControlRigModule::OnObjectsReinstanced.AddRaw(this, &FUAFControlRigNodeCore::OnObjectsReinstanced);
#endif
	}

	FUAFControlRigNodeCore::~FUAFControlRigNodeCore()
	{
#if WITH_EDITOR
		ControlRig::FAnimNextControlRigModule::OnObjectsReinstanced.Remove(OnObjectsReinstancedHandle);
#endif

		DestroyControlRig();
	}

	FUAFAnimOp* FUAFControlRigNodeCore::Create(FUAFAnimGraphUpdateContext& Context, const FUAFControlRigDescView& Desc)
	{
		if (!Desc.ControlRigReference->IsValid())
		{
			return nullptr;
		}

		// Initialize our cache to the default values
		// Each node update, we'll only update values that are bound
		CachedInputs = *Desc.InputDefaults;

		UObject* AnimContext = Context.GetHostObject();
		if (AnimContext == nullptr)
		{
			return nullptr;
		}

		USkeletalMeshComponent* OutputSkeletalMeshComponent = GetBindableObject(Context);

		UControlRig* ControlRig = CreateControlRig(AnimContext, OutputSkeletalMeshComponent, *Desc.ControlRigReference);
		if (ControlRig == nullptr)
		{
			return nullptr;
		}

		InitializeExposedVariables(Desc);
		InitializeExposedControls(Desc);
		MapUAFVariablesToControlRig(Context, Desc);

		// Must run before AnimOp.Initialize triggers UControlRig::Initialize, which fires the construction event
		// (FRigUnit_HierarchyImportFromSkeleton reads OwnerComponent there).
		FAnimNextModuleInstance* ModuleInstance = ControlRig::Utils::GetModuleInstance(Context);
		ControlRig::Utils::TryRegisterFallbackOwnerSkeleton(ControlRig, ModuleInstance, /*PreferredSkeleton*/ nullptr);
		ControlRig::Utils::TryRegisterOwnerWorldTransform(ControlRig, ModuleInstance);

		AnimOp.Initialize(*Desc.ControlRigReference, ControlRig, *Desc.Settings, &PropertyMappings);

		InitializeControlRig(ControlRig);

		// After Initialize, as the rig may only have its VM, which lists the functions it calls, once initialized.
		// The construction event therefore sees no source, which is harmless as Update writes the first value.
		RefreshScaledDeltaTimeDataSource(ControlRig);

		return &AnimOp;
	}

	void FUAFControlRigNodeCore::Update(FUAFAnimGraphUpdateContext& Context, const FUAFControlRigDescView& Desc)
	{
		if (bIsFirstUpdate)
		{
			AnimOp.RequestInit();
		}

#if WITH_EDITOR
		if (bRefreshBindableObject) // AnimNext full recompile Thaw function does not set a binding object
		{
			if (UControlRig* ControlRig = AnimOp.GetControlRig())
			{
				UObject* AnimContext = Context.GetHostObject();
				USkeletalMeshComponent* BindableObject = GetBindableObject(Context);
				bRefreshBindableObject = !SetBindableObject(ControlRig, AnimContext, BindableObject);
			}
		}

		if (bReinitializeControlRig)
		{
			PropertyMappings.Reset();
			InitializeExposedVariables(Desc);
			InitializeExposedControls(Desc);
			MapUAFVariablesToControlRig(Context, Desc);

			FAnimNextModuleInstance* ModuleInstance = ControlRig::Utils::GetModuleInstance(Context);
			ControlRig::Utils::TryRegisterFallbackOwnerSkeleton(AnimOp.GetControlRig(), ModuleInstance, /*PreferredSkeleton*/ nullptr);
			ControlRig::Utils::TryRegisterOwnerWorldTransform(AnimOp.GetControlRig(), ModuleInstance);

			AnimOp.Initialize(*Desc.ControlRigReference, AnimOp.GetControlRig(), *Desc.Settings, &PropertyMappings);
			InitializeControlRig(AnimOp.GetControlRig());
			RefreshScaledDeltaTimeDataSource(AnimOp.GetControlRig());
			bReinitializeControlRig = false;
		}
#endif

		if (UControlRig* ControlRig = AnimOp.GetControlRig())
		{
#if WITH_EDITOR
			if (bRegenerateVariableMappings)
			{
				AnimOp.GetControlRigVariableMappings().InitializeCustomProperties(ControlRig, PropertyMappings);
				bRegenerateVariableMappings = false;
			}
#endif

			EvaluateInputBindings(Context, Desc);

			// The rig evaluates after the update has popped the play rates above this node, so the update hands the delta over
			const float ScaledDeltaTime = Context.GetDeltaTime();
			FAnimNextModuleInstance* ModuleInstance = ControlRig::Utils::GetModuleInstance(Context);
			const bool bUseScaledDeltaTime = ControlRigNodeCore::Private::CVarUseScaledDeltaTime.GetValueOnAnyThread() != 0;
			ControlRig->SetDeltaTime(bUseScaledDeltaTime ? ScaledDeltaTime : ControlRigNodeCore::Private::GetClockDeltaTime(Context, ModuleInstance));
			if (ScaledDeltaTimeDataSource != nullptr)
			{
				ScaledDeltaTimeDataSource->SetScaledDeltaTime(ScaledDeltaTime);
			}

			AnimOp.GetControlRigVariableMappings().PropagateCustomInputProperties(ControlRig);

			// The transform is used by the task to "transform" the debug drawings inside Control Rig
#if UE_ENABLE_DEBUG_DRAWING
			AnimOp.SetComponentTransform(ControlRig::Utils::GetMeshTransform(ModuleInstance, GetBindableObject(Context)));
#endif
		}

		bIsFirstUpdate = false;
	}

	void FUAFControlRigNodeCore::AddReferencedObjects(FReferenceCollector& Collector)
	{
		Collector.AddPropertyReferencesWithStructARO(FInstancedPropertyBag::StaticStruct(), &CachedInputs);
		Collector.AddPropertyReferencesWithStructARO(FUAFControlRigAnimOp::StaticStruct(), &AnimOp);

		// The rig's data source registry holds its sources weakly
		Collector.AddReferencedObject(ScaledDeltaTimeDataSource);
	}

	void FUAFControlRigNodeCore::RefreshScaledDeltaTimeDataSource(TNonNullPtr<UControlRig> ControlRig)
	{
		UAnimationDataSourceRegistry* Registry = ControlRig->GetDataSourceRegistry();
		if (!ControlRigNodeCore::Private::DoesRigReadScaledDeltaTime(ControlRig))
		{
			if (ScaledDeltaTimeDataSource != nullptr)
			{
				Registry->UnregisterDataSource(UUAFScaledDeltaTimeDataSource::Key);
				ScaledDeltaTimeDataSource = nullptr;
			}
			return;
		}

		if (ScaledDeltaTimeDataSource == nullptr)
		{
			// Rigs can be created on a worker, as in CreateControlRig, and an object made there must not be left flagged Async,
			// which would keep it, and what it references, from ever being collected
			FGCScopeGuard GCGuard;
			ScaledDeltaTimeDataSource = NewObject<UUAFScaledDeltaTimeDataSource>(GetTransientPackage());
			ScaledDeltaTimeDataSource->AtomicallyClearInternalFlags(EInternalObjectFlags::Async);
		}

		if (!Registry->ContainsSource(UUAFScaledDeltaTimeDataSource::Key))
		{
			Registry->RegisterDataSource(UUAFScaledDeltaTimeDataSource::Key, ScaledDeltaTimeDataSource);
		}
	}

	UControlRig* FUAFControlRigNodeCore::CreateControlRig(UObject* AnimContext, USkeletalMeshComponent* BindableObject, const FControlRigAssetStrongReference& ControlRigAssetReference)
	{
		UControlRig* ControlRig = nullptr;
		if (ControlRigAssetReference.IsValid())
		{
			if (!ensureMsgf(ControlRig::Utils::IsControlRigLoaded(ControlRigAssetReference), TEXT("Attempting to create a ControlRig instance from a reference that isn't fully loaded.")))
			{
				return nullptr;
			}

			bool bSuccess = false;
			// Let's make sure the GC isn't running when we try to create a new Control Rig
			// or when setting the bindable object as GetDataSourceRegistry might create a new object
			{
				FGCScopeGuard GCGuard;
				ControlRig = ControlRigAssetReference.CreateInstance(AnimContext);
				ControlRig->AtomicallyClearInternalFlags(EInternalObjectFlags::Async);

				bSuccess = SetBindableObject(ControlRig, AnimContext, BindableObject);
			}

#if WITH_EDITOR
			bRefreshBindableObject = !bSuccess;
#endif
		}

		return ControlRig;
	}

	void FUAFControlRigNodeCore::InitializeControlRig(UControlRig* ControlRig)
	{
		ControlRig->OnInitialized_AnyThread().RemoveAll(this);
		OnInitializedHandle = ControlRig->OnInitialized_AnyThread().AddRaw(this, &FUAFControlRigNodeCore::HandleOnInitialized_AnyThread);
	}

	void FUAFControlRigNodeCore::DestroyControlRig()
	{
		if (UControlRig* ControlRig = AnimOp.GetControlRig())
		{
			if (OnInitializedHandle.IsValid())
			{
				ControlRig->OnInitialized_AnyThread().Remove(OnInitializedHandle);
				OnInitializedHandle.Reset();
			}
			ControlRig->MarkAsGarbage();

			AnimOp.Reset();
			ScaledDeltaTimeDataSource = nullptr;
		}
	}

	USkeletalMeshComponent* FUAFControlRigNodeCore::GetBindableObject(const FUAFAnimGraphUpdateContext& Context)
	{
		FUAFAssetInstance* RootAsset = Context.GetVariablesOwner();
		if (RootAsset == nullptr)
		{
			return nullptr;
		}

		// The system output lives on the root instance. Inside an anim tree the variables owner is the tree's nested instance.
		while (RootAsset->GetHost() != nullptr)
		{
			RootAsset = RootAsset->GetHost();
		}

		const FUAFSystemOutputComponent* OutputComponent = RootAsset->TryGetComponent<FUAFSystemOutputComponent>();
		return OutputComponent != nullptr ? OutputComponent->GetSkeletalMeshComponent() : nullptr;
	}

	bool FUAFControlRigNodeCore::SetBindableObject(TNonNullPtr<UControlRig> ControlRig, UObject* AnimContext, USkeletalMeshComponent* BindableObject)
	{
		if (ensure(AnimContext) && BindableObject)
		{
			ControlRig->SetObjectBinding(MakeShared<FControlRigObjectBinding>());

			UObject* ObjectToBind = BindableObject != nullptr ? BindableObject : FControlRigObjectBinding::GetBindableObject(AnimContext);
			check(ObjectToBind != nullptr);

			ControlRig->GetObjectBinding()->BindToObject(ObjectToBind);

			// register bindable object as data source (used for To World / From World transformations)
			ControlRig->GetDataSourceRegistry()->RegisterDataSource(UControlRig::OwnerComponent, ObjectToBind);

			return true;
		}

		return false;
	}

	void FUAFControlRigNodeCore::HandleOnInitialized_AnyThread(URigVMHost*, const FName&)
	{
		AnimOp.OnControlRigInitialized();

#if WITH_EDITOR
		bRegenerateVariableMappings = true;	// required as FRigVMEditorModule::PreChange (UUSerStructs) recreates VM memory and requests a re-init, which recreates controls
#endif
	}

	void FUAFControlRigNodeCore::InitializeExposedVariables(const FUAFControlRigDescView& Desc)
	{
		if (Desc.ControlRigReference->IsValid() && !Desc.ExposedPropertyVariableNames.IsEmpty())
		{
			const TArray<FRigVMExternalVariable> PublicVariables = Desc.ControlRigReference->GetExternalVariables();
			FStructView CachedInputsView = CachedInputs.GetMutableValue();

			for (const FName& VariableName : Desc.ExposedPropertyVariableNames)
			{
				const FRigVMExternalVariable* Variable = PublicVariables.FindByPredicate([&VariableName](const FRigVMExternalVariable& In)
					{
						return In.GetName() == VariableName;
					});

				if (Variable != nullptr)
				{
					const FName VariablePropertyName = FInstancedPropertyBag::SanitizePropertyName(VariableName);
					if (const FPropertyBagPropertyDesc* PropertyDesc = CachedInputs.FindPropertyDescByName(VariablePropertyName))
					{
						// A desc refreshed before the rig changed a variable's type would copy the wrong layout into the rig
						if (!PropertyDesc->CachedProperty->SameType(Variable->GetProperty()))
						{
							UE_LOGF(LogAnimation, Warning, "Control Rig variable '%ls' no longer matches the node's binding type; refresh the node.", *VariableName.ToString());
							continue;
						}
						uint8* CachedValue = CachedInputsView.GetMemory() + PropertyDesc->CachedProperty->GetOffset_ForInternal();
						PropertyMappings.AddVariable(Variable->GetName(), const_cast<uint8*>(Variable->GetMemory()), Variable->GetProperty(), CachedValue);
					}
				}
			}
		}
	}

	void FUAFControlRigNodeCore::InitializeExposedControls(const FUAFControlRigDescView& Desc)
	{
		if (Desc.ControlRigReference->IsValid())
		{
			FStructView CachedInputsView = CachedInputs.GetMutableValue();

			const int32 NumExposedControls = Desc.ExposedPropertyControlNames.Num();
			for (int32 ExposedControlIndex = 0; ExposedControlIndex < NumExposedControls; ++ExposedControlIndex)
			{
				const FName& ControlName = Desc.ExposedPropertyControlNames[ExposedControlIndex];
				const FName ControlPropertyName = FInstancedPropertyBag::SanitizePropertyName(ControlName);

				if (const FPropertyBagPropertyDesc* PropertyDesc = CachedInputs.FindPropertyDescByName(ControlPropertyName))
				{
					const ERigControlType ControlType = Desc.ExposedPropertyControlTypes[ExposedControlIndex];

					uint8* CachedValue = CachedInputsView.GetMemory() + PropertyDesc->CachedProperty->GetOffset_ForInternal();
					PropertyMappings.AddControl(ControlType, ControlName, nullptr, nullptr, CachedValue);
				}
			}
		}
	}

	void FUAFControlRigNodeCore::MapUAFVariablesToControlRig(const FUAFAnimGraphUpdateContext& Context, const FUAFControlRigDescView& Desc)
	{
		if (!Desc.ControlRigReference->IsValid())
		{
			return;
		}

		FUAFAssetInstance* Variables = Context.GetVariablesOwner();

		if (const IRigVMRuntimeAssetInterface* ControlRigAsset = Cast<const IRigVMRuntimeAssetInterface>(Desc.ControlRigReference->Get()))
		{
			// Todo: this is a copy so its slow
			// Ideally we can get the details of the control rig without a copy
			TArray<FRigVMExternalVariable> ControlRigVariables = const_cast<IRigVMRuntimeAssetInterface*>(ControlRigAsset)->GetExternalVariables();

			for (FRigVMExternalVariable& ControlRigVar : ControlRigVariables)
			{
				// Check that this property isn't already in the map
				if (PropertyMappings.GetMappings().ContainsByPredicate([&ControlRigVar](const FControlRigVariableMappings::FCustomPropertyData& Candidate)
					{
						return Candidate.TargetName == ControlRigVar.GetName();
					}))
				{
					// Mapping already exists, skip
					continue;
				}

				// Can happen if the rig has changed and hasn't been compiled
				if (ControlRigVar.GetMemory() == nullptr)
				{
					continue;
				}

				// Look up the variable in the uaf variable list
				FAnimNextVariableReference AnimNextReference = ControlRig::GetAnimNextVariableReferenceFromRigVMExternalVariable(ControlRigVar, ControlRigAsset);

				Variables->AccessVariableProperty(AnimNextReference, [this, &ControlRigVar](const FProperty* Property, TArrayView<uint8> Data)
					{
						// Verify types match
						if (ControlRigVar.GetProperty()->SameType(Property))
						{
							PropertyMappings.AddVariable(ControlRigVar.GetName(), ControlRigVar.GetMemory(), Property, Data.GetData());
						}
						else
						{
							UE_LOGF(LogAnimation, Error, "Control rig property type %ls does not match UAF property type %ls for variable %ls", *ControlRigVar.GetProperty()->GetClass()->GetName(), *Property->GetClass()->GetName(), *ControlRigVar.GetName().ToString());
						}
					});
			}
		}
	}

	void FUAFControlRigNodeCore::EvaluateInputBindings(const FUAFAnimGraphUpdateContext& Context, const FUAFControlRigDescView& Desc)
	{
		// A rig that doesn't expose public variables or controls leaves the bag empty
		const UPropertyBag* InputBag = Desc.InputBindings->GetPropertyBagStruct();
		if (InputBag == nullptr)
		{
			return;
		}

		TConstArrayView<FPropertyBagPropertyDesc> InputProperties = InputBag->GetPropertyDescs();

		for (const FPropertyBagPropertyDesc& InputPropertyDesc : InputProperties)
		{
			TValueOrError<const FBindableValueBase*, EPropertyBagResult> BindingStruct = Desc.InputBindings->GetValueStruct<const FBindableValueBase>(InputPropertyDesc);
			checkf(BindingStruct.HasValue(), TEXT("Failed to fetch bindable struct. [EPropertyBagResult: %d]"), (int32)BindingStruct.GetError());

			// Evaluate the binding only if a variable or function is bound
			// On the first frame we evaluate everything once to cache any constant value our binding might have if it isn't bound
			const FBindableValueBase* Binding = BindingStruct.GetValue();
			if (bIsFirstUpdate || Binding->HasBinding())
			{
				FStructView CachedInputsView = CachedInputs.GetMutableValue();
				const FPropertyBagPropertyDesc* CachedPropertyDesc = CachedInputs.FindPropertyDescByName(InputPropertyDesc.Name);
				checkf(CachedPropertyDesc != nullptr, TEXT("Failed to find matching cached input property: %s"), *InputPropertyDesc.Name.ToString());

				uint8* CachedValue = CachedInputsView.GetMemory() + CachedPropertyDesc->CachedProperty->GetOffset_ForInternal();

				// Skip when the bound struct type is missing.
				const UScriptStruct* BindingStructType = Cast<UScriptStruct>(InputPropertyDesc.ValueTypeObject);
				if (BindingStructType == nullptr)
				{
					continue;
				}
				const bool bEvaluated = BindableValue::EvaluateBindableToMemory(*Binding, BindingStructType, Context.GetVariablesOwner(), CachedPropertyDesc->CachedProperty, CachedValue);
				checkf(bEvaluated, TEXT("Unsupported binding type %s."), *BindingStructType->GetName());
			}
		}
	}

#if WITH_EDITOR
	void FUAFControlRigNodeCore::OnObjectsReinstanced(const TMap<UObject*, UObject*>& OldToNewInstanceMap)
	{
		if (UControlRig* ControlRig = AnimOp.GetControlRig())
		{
			for (const TPair<UObject*, UObject*>& Pair : OldToNewInstanceMap)
			{
				const UObject* NewObject = Pair.Value;
				if ((NewObject == nullptr) || (NewObject->GetOuter() != ControlRig->GetOuter()) || (!NewObject->IsA<UControlRig>()))
				{
					continue;
				}

				if (NewObject->GetClass() == ControlRig->GetClass())
				{
					bRefreshBindableObject = true;
					bReinitializeControlRig = true;
					break;
				}
			}
		}
	}
#endif
}
