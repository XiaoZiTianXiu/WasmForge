// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ClusterConfiguration/DisplayClusterConfiguratorReferenceFixup.h"

#include "Blueprints/DisplayClusterBlueprint.h"
#include "Components/DisplayClusterICVFXCameraComponent.h"
#include "DisplayClusterConfigurationTypes.h"
#include "DisplayClusterConfigurationTypes_AutoExposure.h"
#include "DisplayClusterConfigurationTypes_Base.h"
#include "DisplayClusterConfigurationTypes_OCIO.h"
#include "DisplayClusterConfigurationTypes_Postprocess.h"
#include "DisplayClusterConfigurationTypes_Viewport.h"
#include "DisplayClusterConfiguratorLog.h"
#include "DisplayClusterConfiguratorUtils.h"
#include "DisplayClusterRootActor.h"
#include "Views/Details/Cluster/DisplayClusterConfiguratorClusterReferenceListCustomization.h"

#include "Engine/InheritableComponentHandler.h"
#include "Engine/SCS_Node.h"
#include "Engine/SimpleConstructionScript.h"
#include "UObject/UnrealType.h"

namespace UE::DisplayClusterConfiguratorReferenceFixup::Private
{
	/** Parses "ClusterNodes" / "Viewports" metadata the way the details customizations do. */
	TOptional<EItemType> ParseItemType(const FString* MetadataValue)
	{
		if (MetadataValue == nullptr)
		{
			return {};
		}

		FString Value = MetadataValue->ToLower();
		Value.RemoveSpacesInline();
		if (Value == TEXT("clusternodes"))
		{
			return EItemType::ClusterNode;
		}
		if (Value == TEXT("viewports"))
		{
			return EItemType::Viewport;
		}

		return {};
	}

	/** The item type of per-node/per-viewport color grading structs that are not in an array with ConfigurationMode metadata. */
	TOptional<EItemType> GetItemTypeFromStruct(const UScriptStruct* Struct)
	{
		static const FName PerNodeColorGradingName = TEXT("DisplayClusterConfigurationViewport_PerNodeColorGrading");
		static const FName PerViewportColorGradingName = TEXT("DisplayClusterConfigurationViewport_PerViewportColorGrading");

		if (Struct != nullptr && Struct->GetFName() == PerNodeColorGradingName)
		{
			return EItemType::ClusterNode;
		}
		if (Struct != nullptr && Struct->GetFName() == PerViewportColorGradingName)
		{
			return EItemType::Viewport;
		}

		return {};
	}

	/** The TArray<FString> id list of an OCIO profile or color grading struct, or null. */
	const FArrayProperty* FindIdListProperty(const UScriptStruct* Struct)
	{
		static const FName ApplyOCIOToObjectsName = GET_MEMBER_NAME_CHECKED(FDisplayClusterConfigurationOCIOProfile, ApplyOCIOToObjects);
		static const FName ApplyPostProcessToObjectsName = GET_MEMBER_NAME_CHECKED(FDisplayClusterConfigurationViewport_PerViewportColorGrading, ApplyPostProcessToObjects);

		for (const FName Name : { ApplyOCIOToObjectsName, ApplyPostProcessToObjectsName })
		{
			const FArrayProperty* ArrayProperty = CastField<FArrayProperty>(Struct->FindPropertyByName(Name));
			if (ArrayProperty != nullptr && ArrayProperty->Inner != nullptr && ArrayProperty->Inner->IsA<FStrProperty>())
			{
				return ArrayProperty;
			}
		}

		return nullptr;
	}

	/** The Viewports or Nodes id list of auto-exposure metering and exclude settings, or null. Their ICVFXCameras list names components, not cluster items. */
	TArray<FString>* FindAutoExposureIdList(const UScriptStruct* Struct, void* ValuePtr, EItemType Type)
	{
		if (Struct == FDisplayClusterConfiguration_AutoExposureMeteringSettings::StaticStruct())
		{
			FDisplayClusterConfiguration_AutoExposureMeteringSettings* Settings = static_cast<FDisplayClusterConfiguration_AutoExposureMeteringSettings*>(ValuePtr);
			return Type == EItemType::Viewport ? &Settings->Viewports : &Settings->Nodes;
		}

		if (Struct == FDisplayClusterConfiguration_AutoExposureExcludeSettings::StaticStruct())
		{
			FDisplayClusterConfiguration_AutoExposureExcludeSettings* Settings = static_cast<FDisplayClusterConfiguration_AutoExposureExcludeSettings*>(ValuePtr);
			return Type == EItemType::Viewport ? &Settings->Viewports : &Settings->Nodes;
		}

		return nullptr;
	}

	class FReferenceWalker
	{
	public:
		/** With bInFindOnly set, Run() only reports whether a reference to InId exists and changes nothing. */
		FReferenceWalker(UObject* InRoot, EItemType InType, const FString& InId, const TOptional<FString>& InNewId, bool bInFindOnly = false)
			: Root(InRoot)
			, Type(InType)
			, Id(InId)
			, NewId(InNewId)
			, bFindOnly(bInFindOnly)
		{
		}

		bool Run()
		{
			if (Root != nullptr && !Id.IsEmpty())
			{
				WalkObject(Root);
			}

			return bChanged;
		}

	private:
		void WalkObject(UObject* Object)
		{
			if (Object == nullptr || VisitedObjects.Contains(Object))
			{
				return;
			}
			VisitedObjects.Add(Object);

			UObject* const PreviousOwner = CurrentOwner;
			const bool bPreviousOwnerModified = bOwnerModified;
			CurrentOwner = Object;
			bOwnerModified = false;

			WalkStruct(Object->GetClass(), Object);

			CurrentOwner = PreviousOwner;
			bOwnerModified = bPreviousOwnerModified;
		}

		void WalkStruct(const UStruct* Struct, void* Data)
		{
			for (TFieldIterator<FProperty> It(Struct); It; ++It)
			{
				const FProperty* Property = *It;
				for (int32 Index = 0; Index < Property->ArrayDim; ++Index)
				{
					WalkValue(Property, Property->ContainerPtrToValuePtr<void>(Data, Index), Property);
				}
			}
		}

		/** Walks one value. MetadataSource is the declared property: the property itself, or the container holding the value. */
		void WalkValue(const FProperty* Property, void* ValuePtr, const FProperty* MetadataSource)
		{
			if (const FStructProperty* StructProperty = CastField<FStructProperty>(Property))
			{
				WalkStructValue(StructProperty->Struct, ValuePtr, MetadataSource);
			}
			else if (const FArrayProperty* ArrayProperty = CastField<FArrayProperty>(Property))
			{
				FScriptArrayHelper ArrayHelper(ArrayProperty, ValuePtr);
				for (int32 Index = 0; Index < ArrayHelper.Num(); ++Index)
				{
					WalkValue(ArrayProperty->Inner, ArrayHelper.GetRawPtr(Index), ArrayProperty);
				}
			}
			else if (const FMapProperty* MapProperty = CastField<FMapProperty>(Property))
			{
				FScriptMapHelper MapHelper(MapProperty, ValuePtr);
				for (FScriptMapHelper::FIterator It = MapHelper.CreateIterator(); It; ++It)
				{
					WalkValue(MapProperty->ValueProp, MapHelper.GetValuePtr(It), MapProperty);
				}
			}
			else if (const FObjectProperty* ObjectProperty = CastField<FObjectProperty>(Property))
			{
				// Follow only the config objects that Root owns (cluster, nodes, viewports)
				UObject* Object = ObjectProperty->GetObjectPropertyValue(ValuePtr);
				if (Object != nullptr && Object->IsA<UDisplayClusterConfigurationData_Base>() && Object->IsIn(Root))
				{
					WalkObject(Object);
				}
			}
		}

		void WalkStructValue(const UScriptStruct* Struct, void* ValuePtr, const FProperty* MetadataSource)
		{
			if (Struct == nullptr || ValuePtr == nullptr)
			{
				return;
			}

			if (Struct == FDisplayClusterConfigurationClusterItemReferenceList::StaticStruct())
			{
				const TOptional<EItemType> ListType = MetadataSource
					? ParseItemType(MetadataSource->FindMetaData(FDisplayClusterConfiguratorClusterReferenceListCustomization::ClusterItemTypeMetadataKey))
					: TOptional<EItemType>();
				if (ListType.IsSet() && ListType.GetValue() == Type)
				{
					FixupIds(static_cast<FDisplayClusterConfigurationClusterItemReferenceList*>(ValuePtr)->ItemNames);
				}
				return;
			}

			if (const FArrayProperty* IdListProperty = FindIdListProperty(Struct))
			{
				// Metadata on the TArray properties of per-node/per-viewport OCIO profiles and color grading
				static const FName ConfigurationModeMetadataKey = TEXT("ConfigurationMode");
				TOptional<EItemType> ListType = MetadataSource ? ParseItemType(MetadataSource->FindMetaData(ConfigurationModeMetadataKey)) : TOptional<EItemType>();
				if (!ListType.IsSet())
				{
					ListType = GetItemTypeFromStruct(Struct);
				}

				if (ListType.IsSet() && ListType.GetValue() == Type)
				{
					FixupIds(*IdListProperty->ContainerPtrToValuePtr<TArray<FString>>(ValuePtr));
				}
			}

			if (TArray<FString>* AutoExposureIds = FindAutoExposureIdList(Struct, ValuePtr, Type))
			{
				FixupIds(*AutoExposureIds);
				return;
			}

			WalkStruct(Struct, ValuePtr);
		}

		void FixupIds(TArray<FString>& Ids)
		{
			// FString == is case-insensitive, matching the cluster's TMap<FString, ...> keys
			if (!Ids.Contains(Id))
			{
				return;
			}

			if (bFindOnly)
			{
				bChanged = true;
				return;
			}

			if (CurrentOwner != nullptr && !bOwnerModified)
			{
				CurrentOwner->Modify();
				bOwnerModified = true;
			}

			if (NewId.IsSet())
			{
				bool bHasNewId = false;
				for (int32 Index = 0; Index < Ids.Num(); )
				{
					if (Ids[Index] == Id)
					{
						Ids[Index] = NewId.GetValue();
					}

					// Keep one entry per id
					if (Ids[Index] == NewId.GetValue())
					{
						if (bHasNewId)
						{
							Ids.RemoveAt(Index);
							continue;
						}
						bHasNewId = true;
					}
					++Index;
				}
			}
			else
			{
				Ids.Remove(Id);
			}

			bChanged = true;
		}

		UObject* Root = nullptr;
		EItemType Type;
		const FString& Id;
		const TOptional<FString>& NewId;
		bool bFindOnly = false;

		TSet<UObject*> VisitedObjects;
		UObject* CurrentOwner = nullptr;
		bool bOwnerModified = false;
		bool bChanged = false;
	};

	/**
	 * The ICVFX camera templates Blueprint inherits from parent Blueprints without overriding them, whose effective
	 * template (the nearest parent override, else the parent's own template) references Id.
	 */
	TArray<FComponentKey> FindInheritedCamerasWithReference(UDisplayClusterBlueprint* Blueprint, EItemType Type, const FString& Id)
	{
		TArray<FComponentKey> Keys;
		const UInheritableComponentHandler* Handler = Blueprint->GetInheritableComponentHandler(false);
		for (const UBlueprintGeneratedClass* OwnerClass = Cast<UBlueprintGeneratedClass>(Blueprint->ParentClass); OwnerClass != nullptr; OwnerClass = Cast<UBlueprintGeneratedClass>(OwnerClass->GetSuperClass()))
		{
			if (OwnerClass->SimpleConstructionScript == nullptr)
			{
				continue;
			}

			for (USCS_Node* Node : OwnerClass->SimpleConstructionScript->GetAllNodes())
			{
				if (Node == nullptr || !Cast<UDisplayClusterICVFXCameraComponent>(Node->ComponentTemplate))
				{
					continue;
				}

				const FComponentKey Key(Node);
				if (Handler != nullptr && Handler->GetOverridenComponentTemplate(Key) != nullptr)
				{
					// An existing override is fixed up with the Blueprint's own templates
					continue;
				}

				// As UInheritableComponentHandler::FindBestArchetype resolves it, without creating a handler in Blueprint
				UActorComponent* Archetype = nullptr;
				for (const UBlueprintGeneratedClass* ParentClass = Cast<UBlueprintGeneratedClass>(Blueprint->ParentClass); Archetype == nullptr && ParentClass != nullptr; ParentClass = Cast<UBlueprintGeneratedClass>(ParentClass->GetSuperClass()))
				{
					if (ParentClass->InheritableComponentHandler != nullptr)
					{
						Archetype = ParentClass->InheritableComponentHandler->GetOverridenComponentTemplate(Key);
					}
				}

				if (Archetype == nullptr)
				{
					Archetype = Node->ComponentTemplate;
				}

				FReferenceWalker Finder(Archetype, Type, Id, TOptional<FString>(), /*bInFindOnly*/ true);
				if (Finder.Run())
				{
					Keys.Add(Key);
				}
			}
		}

		return Keys;
	}

	bool FixupCameraComponents(const TArray<UActorComponent*>& Components, EItemType Type, const FString& Id, const TOptional<FString>& NewId)
	{
		bool bChanged = false;
		for (UActorComponent* Component : Components)
		{
			if (UDisplayClusterICVFXCameraComponent* CameraComponent = Cast<UDisplayClusterICVFXCameraComponent>(Component))
			{
				bChanged |= FixupObject(CameraComponent, Type, Id, NewId);
			}
		}

		return bChanged;
	}
}

bool UE::DisplayClusterConfiguratorReferenceFixup::FixupObject(UObject* Root, EItemType Type, const FString& Id, const TOptional<FString>& NewId)
{
	Private::FReferenceWalker Walker(Root, Type, Id, NewId);
	return Walker.Run();
}

bool UE::DisplayClusterConfiguratorReferenceFixup::FixupBlueprint(UDisplayClusterBlueprint* Blueprint, EItemType Type, const FString& Id, const TOptional<FString>& NewId)
{
	if (Blueprint == nullptr)
	{
		return false;
	}

	bool bChanged = FixupObject(Blueprint->GetOrLoadConfig(), Type, Id, NewId);

	TArray<UActorComponent*> ComponentTemplates;
	if (const USimpleConstructionScript* SimpleConstructionScript = Blueprint->SimpleConstructionScript)
	{
		for (const USCS_Node* Node : SimpleConstructionScript->GetAllNodes())
		{
			if (Node != nullptr && Node->ComponentTemplate != nullptr)
			{
				ComponentTemplates.Add(Node->ComponentTemplate);
			}
		}
	}

	// Overrides of components inherited from a parent nDisplay Blueprint
	if (const UInheritableComponentHandler* InheritableComponentHandler = Blueprint->GetInheritableComponentHandler(false))
	{
		InheritableComponentHandler->GetAllTemplates(ComponentTemplates);
	}

	// An inherited camera that references the id gets an override in this Blueprint, as editing an inherited component in
	// the Blueprint editor does, so that the change stays in this asset and the parent is untouched
	const TArray<FComponentKey> InheritedCameraKeys = Private::FindInheritedCamerasWithReference(Blueprint, Type, Id);
	if (!InheritedCameraKeys.IsEmpty())
	{
		Blueprint->Modify();
		if (UInheritableComponentHandler* InheritableComponentHandler = Blueprint->GetInheritableComponentHandler(true))
		{
			InheritableComponentHandler->Modify();
			for (const FComponentKey& Key : InheritedCameraKeys)
			{
				if (UActorComponent* Override = InheritableComponentHandler->CreateOverridenComponentTemplate(Key))
				{
					ComponentTemplates.Add(Override);
				}
				else
				{
					UE_LOGF(DisplayClusterConfiguratorLog, Warning, "%ls: couldn't override the inherited ICVFX camera %ls; its references to '%ls' are unchanged",
						*Blueprint->GetName(), *Key.GetSCSVariableName().ToString(), *Id);
				}
			}
		}
	}

	bChanged |= Private::FixupCameraComponents(ComponentTemplates, Type, Id, NewId);
	return bChanged;
}

bool UE::DisplayClusterConfiguratorReferenceFixup::FixupStage(ADisplayClusterRootActor* RootActor, EItemType Type, const FString& Id, const TOptional<FString>& NewId)
{
	if (RootActor == nullptr)
	{
		return false;
	}

	bool bChanged = FixupObject(RootActor->GetConfigData(), Type, Id, NewId);

	TArray<UActorComponent*> Components;
	RootActor->GetComponents(UDisplayClusterICVFXCameraComponent::StaticClass(), Components);
	bChanged |= Private::FixupCameraComponents(Components, Type, Id, NewId);

	return bChanged;
}

bool UE::DisplayClusterConfiguratorReferenceFixup::FixupAssetOf(UObject* ConfigObject, EItemType Type, const FString& Id, const TOptional<FString>& NewId)
{
	if (ConfigObject == nullptr || !ConfigObject->IsTemplate())
	{
		return false;
	}

	UDisplayClusterBlueprint* Blueprint = FDisplayClusterConfiguratorUtils::FindBlueprintFromObject(ConfigObject);
	UDisplayClusterConfigurationData* AssetConfig = Blueprint ? Blueprint->GetOrLoadConfig() : nullptr;
	if (AssetConfig == nullptr || (ConfigObject != AssetConfig && !ConfigObject->IsIn(AssetConfig)))
	{
		return false;
	}

	return FixupBlueprint(Blueprint, Type, Id, NewId);
}

void UE::DisplayClusterConfiguratorReferenceFixup::RenameNode(UDisplayClusterBlueprint* Blueprint, const FString& OldId, const FString& NewId)
{
	FixupBlueprint(Blueprint, EItemType::ClusterNode, OldId, NewId);
}

void UE::DisplayClusterConfiguratorReferenceFixup::RemoveNode(UDisplayClusterBlueprint* Blueprint, const FString& Id)
{
	FixupBlueprint(Blueprint, EItemType::ClusterNode, Id, {});
}

void UE::DisplayClusterConfiguratorReferenceFixup::RenameViewport(UDisplayClusterBlueprint* Blueprint, const FString& OldId, const FString& NewId)
{
	FixupBlueprint(Blueprint, EItemType::Viewport, OldId, NewId);
}

void UE::DisplayClusterConfiguratorReferenceFixup::RemoveViewport(UDisplayClusterBlueprint* Blueprint, const FString& Id)
{
	FixupBlueprint(Blueprint, EItemType::Viewport, Id, {});
}

UDisplayClusterConfigurationViewport* UE::DisplayClusterConfiguratorReferenceFixup::FindViewportInCluster(const UDisplayClusterConfigurationCluster* Cluster, const FString& ViewportId, FString* OutNodeId)
{
	if (Cluster == nullptr || ViewportId.IsEmpty())
	{
		return nullptr;
	}

	for (const TPair<FString, TObjectPtr<UDisplayClusterConfigurationClusterNode>>& NodePair : Cluster->Nodes)
	{
		if (!IsValid(NodePair.Value))
		{
			continue;
		}

		if (const TObjectPtr<UDisplayClusterConfigurationViewport>* Viewport = NodePair.Value->Viewports.Find(ViewportId))
		{
			if (IsValid(*Viewport))
			{
				if (OutNodeId != nullptr)
				{
					*OutNodeId = NodePair.Key;
				}
				return *Viewport;
			}
		}
	}

	return nullptr;
}
