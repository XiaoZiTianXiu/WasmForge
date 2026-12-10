// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Units/RigUnit_DirectMeshControl.h"

#include "Units/Execution/RigUnit_DynamicHierarchy.h"
#include "ControlRig.h"
#include "ControlRigGizmoActor.h"
#include "DirectMeshControlComponent.h"
#include "DirectMeshControlProxyWrapper.h"
#include "DirectMeshControlUtilities.h"
#include "IControlRigObjectBinding.h"
#include "OptimusDeformer.h"
#include "OptimusDeformerInstance.h"
#include "Engine/SkeletalMesh.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "UObject/ObjectKey.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(RigUnit_DirectMeshControl)

namespace UE::DMC
{
	USkeletalMeshComponent* FindSubAttachedComponent(const USceneComponent* Component, const FName SubComponentName)
	{
		if (Component && SubComponentName != NAME_None)
		{
			const TArray<TObjectPtr<USceneComponent>>& Children = Component->GetAttachChildren();
			const int32 Found = Children.IndexOfByPredicate([SubComponentName](const TObjectPtr<USceneComponent>& Child)
			{
				const USkeletalMeshComponent* ChildSkeletalMeshComponent = Cast<USkeletalMeshComponent>(Child);
				return ChildSkeletalMeshComponent && ChildSkeletalMeshComponent->GetFName() == SubComponentName;
			});
			if (Found != INDEX_NONE)
			{
				return Cast<USkeletalMeshComponent>(Children[Found]);
			}
			
			for (const TObjectPtr<USceneComponent>& Child: Children)
			{
				if (USkeletalMeshComponent* ChildSub = FindSubAttachedComponent(Child.Get(), SubComponentName))
				{
					return ChildSub;
				}
			}
		}
		return nullptr;
	}
	
	USkeletalMeshComponent* FindSubComponent(const USkeletalMeshComponent* SkeletalMeshComponent, const FName SubComponentName)
	{
		if (SkeletalMeshComponent && SubComponentName != NAME_None)
		{
			// look into owned components
			if (const AActor* Actor = SkeletalMeshComponent->GetOwner())
			{
				const TInlineComponentArray<USkeletalMeshComponent*> OwnedComponents(Actor);
				const int32 Found = OwnedComponents.IndexOfByPredicate([SubComponentName](const TObjectPtr<USceneComponent>& Child)
				{
					const USkeletalMeshComponent* ChildSkeletalMeshComponent = Cast<USkeletalMeshComponent>(Child);
					return ChildSkeletalMeshComponent && ChildSkeletalMeshComponent->GetFName() == SubComponentName;
				});
				
				if (Found != INDEX_NONE)
				{
					return Cast<USkeletalMeshComponent>(OwnedComponents[Found]);
				}
			}
			
			// look into attached components
			return FindSubAttachedComponent(SkeletalMeshComponent, SubComponentName);
		}
		return nullptr;
	}
	
	/**
	 * Forcing the mesh deformer on the source renders its materials missing the mesh deformer usage with the default material, unless the
	 * editor sets the flag for the session, and in cooked builds unless the material is saved with it.
	 */
	void NotifyMissingMeshDeformerUsage(const USkeletalMeshComponent* InSourceComponent)
	{
		static TSet<FObjectKey> NotifiedMaterials;

		TArray<FString> MaterialNames;
		for (int32 MaterialIndex = 0; MaterialIndex < InSourceComponent->GetNumMaterials(); ++MaterialIndex)
		{
			const UMaterialInterface* Material = InSourceComponent->GetMaterial(MaterialIndex);
			// the usage flag lives on the base material, which is what needs fixing
			const UMaterial* BaseMaterial = Material ? Material->GetMaterial() : nullptr;
			if (BaseMaterial && !BaseMaterial->bUsedAsSpecialEngineMaterial && !BaseMaterial->GetUsageByFlag(MATUSAGE_MeshDeformer))
			{
				bool bAlreadyNotified = false;
				NotifiedMaterials.Add(FObjectKey(BaseMaterial), &bAlreadyNotified);
				if (!bAlreadyNotified)
				{
					MaterialNames.AddUnique(FString::Printf(TEXT("%s (used by %s)"), *GetNameSafe(BaseMaterial), *Material->GetName()));
				}
			}
		}

		if (!MaterialNames.IsEmpty())
		{
			const USkeletalMesh* SkeletalMesh = InSourceComponent->GetSkeletalMeshAsset();
			NotifyWarning(FText::Format(NSLOCTEXT("DirectMeshControl", "DirectMeshControl_MissingMeshDeformerUsage",
				"'{0}': DMC requires a mesh deformer, but these materials are missing 'Used with Mesh Deformer' and will "
				"render with the default material unless it is set and the material saved: {1}."),
				FText::FromString(SkeletalMesh ? SkeletalMesh->GetName() : InSourceComponent->GetName()),
				FText::FromString(FString::Join(MaterialNames, TEXT(", ")))));
		}
	}
}

FRigUnit_SetupShapeLibraryFromLayer_Execute()
{
	using namespace UE::Geometry;
	
	FString ErrorMessage;

	GroupNames.Reset();
	
	constexpr bool bAllowOnlyConstructionEvent = true;
	if (!FRigUnit_DynamicHierarchyBase::IsValidToRunInContext(ExecuteContext, bAllowOnlyConstructionEvent, &ErrorMessage))
	{
		if(!ErrorMessage.IsEmpty())
		{
			UE_CONTROLRIG_RIGUNIT_REPORT_ERROR(TEXT("%s"), *ErrorMessage);
		}
		return;
	}

	if (!ExecuteContext.OnAddShapeLibraryDelegate.IsBound())
	{
		UE_CONTROLRIG_RIGUNIT_REPORT_ERROR(TEXT("OnAddShapeLibraryDelegate not bound"));
		return;
	}
	
	if (LayerName == NAME_None)
	{
		return;
	}
	
	USkeletalMeshComponent* SkeletalMeshComponent = ExecuteContext.UnitContext.RequestDataSource<USkeletalMeshComponent>(UControlRig::OwnerComponent);
	
	if (USkeletalMeshComponent* SubSkeletalMeshComponent = UE::DMC::FindSubComponent(SkeletalMeshComponent, SubComponent))
	{
		SkeletalMeshComponent = SubSkeletalMeshComponent;
	}
	
	USkeletalMesh* SkeletalMesh = SkeletalMeshComponent ? SkeletalMeshComponent->GetSkeletalMeshAsset() : nullptr;
	if (!SkeletalMesh)
	{
		return;
	}	

	const FGroupSubMeshes& GroupSubMeshes = UE::DMC::GetSubMeshes(SkeletalMesh, LayerName);
	const TArray<TObjectPtr<USkeletalMesh>>& SubMeshes = GroupSubMeshes.GetSubSkeletalMeshes();	
	if (SubMeshes.IsEmpty())
	{
		return;
	}

	GroupNames = GroupSubMeshes.GetGroupLabels();
	if (!GroupNames.IsEmpty())
	{
		const FSoftObjectPath SkeletalMeshPath(SkeletalMesh);
		FString LibraryName(SkeletalMeshPath.GetSubPathUtf8String());
		LibraryName += LayerName.ToString();
		
		UControlRigShapeLibrary* ShapeLibrary = [SkeletalMesh, LayerName, &SubMeshes]()
		{
			if (UObjectBase* Found = FindObjectWithOuter(SkeletalMesh, UControlRigShapeLibrary::StaticClass(), LayerName))
			{
				UControlRigShapeLibrary* ShapeLibrary = static_cast<UControlRigShapeLibrary*>(Found);
				
				if (!ShapeLibrary->HasAnyFlags(RF_Transient))
				{
					// previous assets were missing the RF_Transient flag 
					ShapeLibrary->SetFlags(RF_Transient);
					(void)SkeletalMesh->MarkPackageDirty();
				}
				
				auto ShouldReset = [ShapeLibrary, &SubMeshes]()
				{
					if (ShapeLibrary->Shapes.Num() != SubMeshes.Num())
					{
						return true;
					}
						
					return ShapeLibrary->Shapes.ContainsByPredicate([&SubMeshes](const FControlRigShapeDefinition& ShapeDefinition)
					{
						UObject* Proxy = ShapeDefinition.ShapeProxy.Get();
						USkeletalMesh* SkeletalMesh = Proxy ? Proxy->GetTypedOuter<USkeletalMesh>() : nullptr;
						if (!SkeletalMesh)
						{
							return true;
						}
						return !SubMeshes.Contains(SkeletalMesh);
					});
				};
				
				if (ShouldReset())
				{
					ShapeLibrary->Shapes.Reset();
				}
				return ShapeLibrary;
			}
			
			return NewObject<UControlRigShapeLibrary>(SkeletalMesh, LayerName, RF_Public | RF_Standalone | RF_Transient);
		}();
		
		if (ShapeLibrary)
		{
			if (ShapeLibrary->Shapes.IsEmpty())
			{
				ShapeLibrary->DefaultShape.ShapeName = NAME_None;
				ShapeLibrary->Shapes.Reserve(GroupNames.Num());
				ShapeLibrary->DefaultMaterial = UE::DMC::GetMaterial();
				ShapeLibrary->XRayMaterial = UE::DMC::GetMaterial();
				ShapeLibrary->MaterialHoveredParameter = TEXT("Hovered");
				ShapeLibrary->MaterialHoveredColorParameter = TEXT("HoveredColor");
			
				for (const auto& [GroudID, SubMeshIndex]: GroupSubMeshes.GetGroupIdToSubMesh())
				{
					ensure(SubMeshes.IsValidIndex(SubMeshIndex));
				
					USkeletalMesh* SubSkeletalMesh = SubMeshes.IsValidIndex(SubMeshIndex) ? SubMeshes[SubMeshIndex].Get() : nullptr;
					if (ensure(SubSkeletalMesh))
					{
						FControlRigShapeDefinition& ShapeDefinition = ShapeLibrary->Shapes.Emplace_GetRef();
						ShapeDefinition.ShapeName = GroupNames[SubMeshIndex];
						ShapeDefinition.ShapeProxy = NewObject<UDirectMeshControlProxy>(SubSkeletalMesh, NAME_None, RF_Public | RF_Standalone | RF_Transient);
					}
				}

				Algo::SortBy(ShapeLibrary->Shapes, [](const FControlRigShapeDefinition& ShapeDefinition)
				{
					return ShapeDefinition.ShapeName;
				}, FNameLexicalLess());
			}

			for (FControlRigShapeDefinition& ShapeDefinition : ShapeLibrary->Shapes)
			{
				ShapeDefinition.PostSetupFunction = [SubComponentName = SubComponent](AControlRigShapeActor* InShape)
				{
					if (UDirectMeshControlComponent* DMCComponent = InShape ? Cast<UDirectMeshControlComponent>(InShape->ProxyComponent.Get()) : nullptr)
					{
						DMCComponent->bAllowCullDistanceVolume = false;
						DMCComponent->bNeverDistanceCull = true;

						// prepare source skm
						UControlRig* ControlRig = InShape->ControlRig.Get();
						const TSharedPtr<IControlRigObjectBinding>& ObjectBinding = ControlRig ? ControlRig->GetObjectBinding() : nullptr;
						USkeletalMeshComponent* BindingComponent = ObjectBinding ? Cast<USkeletalMeshComponent>(ObjectBinding->GetBoundObject()) : nullptr;
						if (USkeletalMeshComponent* SubBindingComponent = UE::DMC::FindSubComponent(BindingComponent, SubComponentName))
						{
							BindingComponent = SubBindingComponent;
						}

						if (BindingComponent)
						{
							const bool bWasUsingMeshDeformer = BindingComponent->GetAlwaysUseMeshDeformer();
							BindingComponent->SetAlwaysUseMeshDeformer(true);
							BindingComponent->SetForcedLOD(1);
							if (!bWasUsingMeshDeformer)
							{
								UE::DMC::NotifyMissingMeshDeformerUsage(BindingComponent);
							}
						}

						DMCComponent->SetSourceComponent(BindingComponent);

						// add deformer
						DMCComponent->SetMeshDeformer(UE::DMC::GetDeformer());

						// set binding explicitly
						if (BindingComponent)
						{
							if (UOptimusDeformerInstanceSettings* Settings =
								Cast<UOptimusDeformerInstanceSettings>(DMCComponent->GetMeshDeformerInstanceSettings()))
							{
								TWeakObjectPtr<USkeletalMeshComponent> WeakDMCComponent(DMCComponent);
								TWeakObjectPtr<USkeletalMeshComponent> WeakBindingComponent(BindingComponent);

								Settings->ComponentResolver.BindWeakLambda(BindingComponent, [WeakDMCComponent, WeakBindingComponent](FName) -> UActorComponent*
								{
									// return the bound skeletal mesh component if valid
									if (USkeletalMeshComponent* BindingComponent = WeakBindingComponent.Get())
									{
										return BindingComponent;
									}

									// look for the current one otherwise
									if (USkeletalMeshComponent* DMCComponent = WeakDMCComponent.Get())
									{
										AActor* ParentActor = DMCComponent->GetAttachParentActor();
										while (ParentActor)
										{
											TArray<USkeletalMeshComponent*> Components;
											ParentActor->GetComponents(USkeletalMeshComponent::StaticClass(), Components);
											if (!Components.IsEmpty())
											{
												return Components[0];
											}
											ParentActor = ParentActor->GetAttachParentActor();
										}
									}

									return nullptr;
								});

								if (UOptimusDeformerInstance* Instance = Cast<UOptimusDeformerInstance>(DMCComponent->GetMeshDeformerInstance()))
								{
									Instance->SetupFromDeformer(UE::DMC::GetDeformer());
								}
							}
						}

						DMCComponent->SetUpdateAnimationInEditor(true);
					}
				};
			}

			constexpr bool bDoNotLogResults = false;
			ExecuteContext.OnAddShapeLibraryDelegate.Execute(&ExecuteContext, LibraryName, ShapeLibrary, bDoNotLogResults);
		}
	}
}
