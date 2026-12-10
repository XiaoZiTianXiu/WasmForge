// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ControlRigUtilityActions.h"

#include "ActorActionUtility.h"
#include "Animation/DebugSkelMeshComponent.h"
#include "AnimationEditorPreviewActor.h"
#include "BlutilityMenuExtensions.h"
#include "Components/SceneComponent.h"
#include "ControlRig.h"
#include "ControlRigActionUtility.h"
#include "ControlRigEditModeSettings.h"
#include "ControlRigGizmoActor.h"
#include "EditorUtilityAssetPrototype.h"
#include "IControlRigObjectBinding.h"
#include "GameFramework/Actor.h"
#include "ModularRig.h"
#include "Algo/AnyOf.h"
#include "Engine/Level.h"
#include "HAL/IConsoleManager.h"

namespace UE::ControlRigBlutility
{

bool SupportUtilityActions()
{
	const UControlRigEditModeSettings* Settings = GetDefault<UControlRigEditModeSettings>();
	return Settings ? Settings->bSupportUtilityActions : false;
}

bool IsControlSelectable(const URigHierarchy* InHierarchy, const FRigElementKey& InSelectedKey)
{
	constexpr uint32 CtrlMask = (uint32)ERigElementType::Control;

	if (((uint32)InSelectedKey.Type & CtrlMask) == 0)
	{
		return false;
	}

	constexpr bool bDoNotRespectVisibility = false;
	if (const FRigControlElement* ControlElement = InHierarchy ? InHierarchy->Find<FRigControlElement>(InSelectedKey) : nullptr)
	{
		const FControlSettingsTopology& ControlSettings = InHierarchy->GetControlSettingsTopology(ControlElement);
		const bool bIsVisible = InHierarchy->GetControlSettingsData(ControlElement).ShapeSettings.IsVisible(ControlSettings);
		return ControlSettings.IsSelectable(bIsVisible, bDoNotRespectVisibility);
	}
	return false;
}
	
struct FSelectedRigs
{
	void TryAdding(UControlRig* ControlRig, const USceneComponent* Bound)
	{
		if (ControlRig)
		{
			if (Bound)
			{
				if (Bound->IsSelectedInEditor())
				{
					return AddSelectedRig(ControlRig);
				}

				if (AActor* Actor = Bound->GetTypedOuter<AActor>(); Actor && Actor->IsSelectedInEditor())
				{
					return AddSelectedRig(ControlRig);
				}
			}

			if (const URigHierarchy* Hierarchy = ControlRig->GetHierarchy())
			{
				const bool AnySelectedControl = Hierarchy->HasAnythingSelectedByPredicate([Hierarchy](const FRigElementKey& InSelectedKey)
				{
					return IsControlSelectable(Hierarchy, InSelectedKey);
				});
				
				if (AnySelectedControl)
				{
					return AddSelectedRig(ControlRig);
				}
			}
		}
	}
	
	void AddSelectedRig(UControlRig* ControlRig)
	{
		SelectedRigs.Add(ControlRig);

		// if ControlRig is modular then also store the selected modules
		if (UModularRig* ModularRig = Cast<UModularRig>(ControlRig))
		{
			TSet<UControlRig*> SelectedModules;
			const URigHierarchy* Hierarchy = ModularRig->GetHierarchy();
			for (const FRigElementKey& Control: Hierarchy->GetSelectedKeys(ERigElementType::Control))
			{
				if (const FName ModuleName = Hierarchy->GetModuleFName(Control); ModuleName != NAME_None)
				{
					const FRigModuleInstance* Module = ModularRig->FindModule(ModuleName);
					if (UControlRig* ModuleRig = Module ? Module->GetRig() : nullptr)
					{
						SelectedModules.Add(ModuleRig);
					}
				}
			}
			if (!SelectedModules.IsEmpty())
			{
				SelectedModulesPerRig.Emplace(ControlRig, MoveTemp(SelectedModules));
			}
		}
	}

	TArray<UControlRig*> SelectedRigs;
	TMap<UControlRig*, TSet<UControlRig*>> SelectedModulesPerRig;
};

USceneComponent* GetBoundComponent(const UControlRig* ControlRig, const UWorld* InWorld)
{
	const TSharedPtr<IControlRigObjectBinding>& ObjectBinding = ControlRig ? ControlRig->GetObjectBinding() : nullptr;
	UObject* BoundObject = ObjectBinding ? ObjectBinding->GetBoundObject() : nullptr;
	if (!BoundObject)
	{
		return nullptr;
	}

	if (USceneComponent* BoundSceneComponent = Cast<USceneComponent>(BoundObject))
	{
		return BoundSceneComponent;
	}

	if (const USkeleton* BoundSkeleton = Cast<USkeleton>(BoundObject))
	{
		// Bound to a Skeleton means we are previewing an Animation Sequence
		if (InWorld && InWorld->PersistentLevel)
		{
			const TObjectPtr<AActor>* PreviewActor = InWorld->PersistentLevel->Actors.FindByPredicate([](const TObjectPtr<AActor>& Actor)
			{
				return Actor && Actor->GetClass() == AAnimationEditorPreviewActor::StaticClass();
			});

			if (PreviewActor)
			{
				if (UDebugSkelMeshComponent* DebugComponent = (*PreviewActor)->FindComponentByClass<UDebugSkelMeshComponent>())
				{
					return DebugComponent;
				}
			}
		}
	}

	return nullptr;
}

bool IsRigListed(const UControlRig* InRig, const TArray<FSoftObjectPath>& InRigPaths)
{
	if (InRigPaths.IsEmpty())
	{
		return false;
	}
	// Native rigs other than FK have no asset reference, so they are listed by their class
	const FControlRigAssetStrongReference AssetReference = InRig->GetAssetReference();
	return InRigPaths.Contains(AssetReference.IsValid() ? AssetReference.ToSoftObjectPath() : FSoftObjectPath(InRig->GetClass()));
}

FControlRigUtilityActions FControlRigUtilityActions::GetControlRigUtilityActions(
	const UWorld* InWorld,
	const TArrayView<TWeakObjectPtr<UControlRig>>& InRigs)
{
	FControlRigUtilityActions Actions;
	if (!SupportUtilityActions())
	{
		return Actions;
	}

	FSelectedRigs Selection;
	for (const TWeakObjectPtr<UControlRig>& WeakControlRig: InRigs)
	{
		if (UControlRig* ControlRig = WeakControlRig.IsValid() ? WeakControlRig.Get() : nullptr)
		{
			const USceneComponent* Bound = GetBoundComponent(ControlRig, InWorld);
			Selection.TryAdding(ControlRig, Bound);
		}
	}
	
	const TArray<UControlRig*> SelectedRigs = MoveTemp(Selection.SelectedRigs);
	const TMap<UControlRig*, TSet<UControlRig*>> SelectedModulesPerRig = MoveTemp(Selection.SelectedModulesPerRig);
	if (SelectedRigs.IsEmpty())
	{
		// nothing selected
		return Actions;
	}
	
	const bool bOnlyGeneric = [&SelectedRigs]()
	{
		if (SelectedRigs.Num() > 1)
		{
			for (int32 Index = 1; Index < SelectedRigs.Num(); Index++)
			{
				if (SelectedRigs[Index] != SelectedRigs[Index-1])
				{
					return true;	
				}
			}
		}
		return false;
	}();

	auto ProcessRigAction = [&Actions, &SelectedRigs, &SelectedModulesPerRig, bOnlyGeneric](const TSharedRef<FAssetActionUtilityPrototype>& ActionUtilityPrototype)
	{
		if (!ActionUtilityPrototype->IsLatestVersion() || ActionUtilityPrototype->GetCallableFunctions().IsEmpty())
		{
			return;
		}

		const TArray<TSoftClassPtr<UObject>> SupportedClasses = ActionUtilityPrototype->GetSupportedClasses().FilterByPredicate([](const TSoftClassPtr<UObject>& SupportedClass)
		{
			const UClass* SupportedClassPtr = SupportedClass.Get();
			return SupportedClassPtr && SupportedClassPtr->IsChildOf(UControlRig::StaticClass());
		});

		const TArray<FSoftObjectPath> SupportedRigPaths = UControlRigActionUtility::GetSupportedRigPaths(ActionUtilityPrototype->GetUtilityBlueprintAsset());

		// A mixed selection only gets the generic actions. Listing rigs makes an action specific to them, even though
		// its SupportedClasses keeps the UControlRig default.
		if (bOnlyGeneric && !SupportedRigPaths.IsEmpty())
		{
			return;
		}

		if (SupportedClasses.IsEmpty() && SupportedRigPaths.IsEmpty())
		{
			return;
		}

		auto IsRigSupported = [&SupportedClasses, &SupportedRigPaths, bOnlyGeneric](const UControlRig* InRig) -> bool
		{
			if (!SupportedRigPaths.IsEmpty())
			{
				return IsRigListed(InRig, SupportedRigPaths);
			}
			return Algo::AnyOf(SupportedClasses, [InRig, bOnlyGeneric](const TSoftClassPtr<UObject>& SupportedClass)
			{
				return bOnlyGeneric ? SupportedClass == UControlRig::StaticClass() : InRig->IsA(SupportedClass.Get());
			});
		};

		for (UControlRig* SelectedRig : SelectedRigs)
		{
			if (IsRigSupported(SelectedRig))
			{
				const int32 Index = Actions.SupportedRigs.AddUnique(SelectedRig);
				Actions.UtilityAndRigIndices.FindOrAdd(ActionUtilityPrototype).Add(Index);
			}
			else if (!bOnlyGeneric && SelectedRig->IsModularRig())
			{
				if (const TSet<UControlRig*>* SelectedModules = SelectedModulesPerRig.Find(SelectedRig))
				{
					for (UControlRig* SelectedModuleRig: *SelectedModules)
					{
						if (IsRigSupported(SelectedModuleRig))
						{
							const int32 Index = Actions.SupportedRigs.AddUnique(SelectedModuleRig);
							Actions.UtilityAndRigIndices.FindOrAdd(ActionUtilityPrototype).Add(Index);
						}
					}
				}
			}
		}
	};

	TArray<FAssetData> UtilAssets;
	FBlutilityMenuExtensions::GetBlutilityClasses(UtilAssets, UActorActionUtility::StaticClass()->GetClassPathName());
	for (const FAssetData& UtilAsset : UtilAssets)
	{
		if (const UClass* ParentClass = UBlueprint::GetBlueprintParentClassFromAssetTags(UtilAsset))
		{
			if (ParentClass->IsChildOf(UActorActionUtility::StaticClass()))
			{
				ProcessRigAction(MakeShared<FAssetActionUtilityPrototype>(UtilAsset));
			}
		}
	}
	
	return Actions;
}
}
