// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DisplayClusterConfigurationTypes.h"

#include "DisplayClusterConfigurationLog.h"
#include "DisplayClusterConfigurationStrings.h"
#include "DisplayClusterConfigurationTypes_Base.h"
#include "DisplayClusterConfigurationTypes_Viewport.h"
#include "DisplayClusterConfigurationTypes_ICVFX.h"
#include "DisplayClusterConfigurationTypes_PostRender.h"
#include "DisplayClusterConfigurationUtils.h"
#include "DisplayClusterProjectionStrings.h"

#include "Engine/StaticMesh.h"
#include "Misc/App.h"
#include "Templates/UnrealTemplate.h"
#include "UObject/Package.h"
#include "UObject/UnrealType.h"

#if WITH_EDITOR
#include "Kismet2/CompilerResultsLog.h"

namespace UE::DisplayClusterConfiguration::TemplatePropagation
{
	/** Whether a property named InPropertyName is in PropertyChain. */
	static bool ChainContainsProperty(const FEditPropertyChain& PropertyChain, const FName& InPropertyName)
	{
		for (const FProperty* Property : PropertyChain)
		{
			if (Property && Property->GetFName() == InPropertyName)
			{
				return true;
			}
		}

		return false;
	}
}
#endif

#define SAVE_MAP_TO_ARRAY(Map, DestArray) \
	for (const auto& KeyVal : Map) \
	{ \
		auto Component = KeyVal.Value; \
		if(Component) \
		{ \
			DestArray.AddUnique(Component); \
		} \
	} \

#define SAVE_MAP(Map) \
	SAVE_MAP_TO_ARRAY(Map, OutObjects); \


FIntRect FDisplayClusterReplaceTextureCropRectangle::ToRect() const
{
	return FIntRect(FIntPoint(Origin.X, Origin.Y), FIntPoint(Origin.X + Size.W, Origin.Y + Size.H));
}

FIntRect FDisplayClusterConfigurationRectangle::ToRect() const
{
	return FIntRect(FIntPoint(X, Y), FIntPoint(X + W, Y + H));
}

UDisplayClusterConfigurationData::UDisplayClusterConfigurationData()
{
}

UDisplayClusterConfigurationClusterNode* UDisplayClusterConfigurationData::GetPrimaryNode() const
{
	if (Cluster)
	{
		return Cluster->GetNode(Cluster->PrimaryNode.Id);
	}

	return nullptr;
}

UDisplayClusterConfigurationClusterNode* UDisplayClusterConfigurationData::GetNode(const FString& NodeId) const
{
	if (Cluster)
	{
		return Cluster->GetNode(NodeId);
	}

	return nullptr;
}

UDisplayClusterConfigurationViewport* UDisplayClusterConfigurationData::GetViewport(const FString& NodeId, const FString& ViewportId) const
{
	// Go through this class's own accessor rather than Cluster->GetNode(), so the null-Cluster
	// guard is shared with the other accessors instead of duplicated here.
	UDisplayClusterConfigurationClusterNode* Node = GetNode(NodeId);
	if (Node)
	{
		TObjectPtr<UDisplayClusterConfigurationViewport>* Viewport = Node->Viewports.Find(ViewportId);
		if (Viewport)
		{
			return *Viewport;
		}
	}
	return nullptr;
}

void UDisplayClusterConfigurationData::ForEachViewport(const TFunction<void(const TObjectPtr<UDisplayClusterConfigurationViewport>&)>& Function) const
{
	if (Cluster)
	{
		for (const TTuple<FString, TObjectPtr<UDisplayClusterConfigurationClusterNode>>& ClusterNode : Cluster->Nodes)
		{
			if (ClusterNode.Value)
			{
				for (const TTuple<FString, TObjectPtr<UDisplayClusterConfigurationViewport>>& Viewport : ClusterNode.Value->Viewports)
				{
					if (Viewport.Value)
					{
						Function(Viewport.Value);
					}
				}
			}
		}
	}
}

bool UDisplayClusterConfigurationData::AssignPostprocess(const FString& NodeId, const FString& PostprocessId, const FString& Type, TMap<FString, FString> Parameters, int32 Order)
{
	if (Cluster && Cluster->Nodes.Contains(NodeId))
	{
		UDisplayClusterConfigurationClusterNode* ClusterNode = Cluster->Nodes[NodeId];
		if (ClusterNode && !PostprocessId.IsEmpty())
		{
			FDisplayClusterConfigurationPostprocess PostprocessData;
			PostprocessData.Type = Type;
			PostprocessData.Parameters.Append(Parameters);
			PostprocessData.Order = Order;

#if WITH_EDITOR
			ClusterNode->Modify();
#endif
			ClusterNode->Postprocess.Emplace(PostprocessId, PostprocessData);

			return true;
		}
	}

	return false;
}

bool UDisplayClusterConfigurationData::RemovePostprocess(const FString& NodeId, const FString& PostprocessId)
{
	if (Cluster && Cluster->Nodes.Contains(NodeId))
	{
		UDisplayClusterConfigurationClusterNode* ClusterNode = Cluster->Nodes[NodeId];
		if (ClusterNode && ClusterNode->Postprocess.Contains(PostprocessId))
		{
#if WITH_EDITOR
			ClusterNode->Modify();
#endif
			ClusterNode->Postprocess.Remove(PostprocessId);

			return true;
		}
	}

	return false;
}

bool UDisplayClusterConfigurationData::GetPostprocess(const FString& NodeId, const FString& PostprocessId, FDisplayClusterConfigurationPostprocess& OutPostprocess) const
{
	if (!Cluster)
	{
		return false;
	}

	const UDisplayClusterConfigurationClusterNode* Node = Cluster->GetNode(NodeId);

	if (Node)
	{
		const FDisplayClusterConfigurationPostprocess* PostprocessOperation = Node->Postprocess.Find(PostprocessId);
		if (PostprocessOperation)
		{
			OutPostprocess = *PostprocessOperation;
			return true;
		}
	}

	return false;
}

bool UDisplayClusterConfigurationData::GetProjectionPolicy(const FString& NodeId, const FString& ViewportId, FDisplayClusterConfigurationProjection& OutProjection) const
{
	const UDisplayClusterConfigurationViewport* Viewport = GetViewport(NodeId, ViewportId);
	if (Viewport)
	{
		OutProjection = Viewport->ProjectionPolicy;
		return true;
	}

	return false;
}

#if WITH_EDITORONLY_DATA

const TSet<FString> UDisplayClusterConfigurationData::RenderSyncPolicies =
{
	TEXT("Ethernet"),
	TEXT("Nvidia"),
	TEXT("None")
};

const TSet<FString> UDisplayClusterConfigurationData::InputSyncPolicies =
{
	TEXT("ReplicatePrimary"),
	TEXT("None")
};

const TSet<FString> UDisplayClusterConfigurationData::ProjectionPolicies =
{
	TEXT("Camera"),
	TEXT("Mesh"),
	TEXT("MPCDI"),
	TEXT("EasyBlend"),
	TEXT("DomeProjection"),
	TEXT("VIOSO"),
	TEXT("Manual"),
	TEXT("Reference"),
};

#endif

FDisplayClusterConfigurationProjection::FDisplayClusterConfigurationProjection()
{
	Type = TEXT("Mesh");
}

bool FDisplayClusterConfigurationProjection::ShouldDisplayICVFXCategory() const
{
	return Type.Equals(DisplayClusterProjectionStrings::projection::Mesh, ESearchCase::IgnoreCase)
		|| Type.Equals(DisplayClusterProjectionStrings::projection::MPCDI, ESearchCase::IgnoreCase)
		|| Type.Equals(DisplayClusterProjectionStrings::projection::Reference, ESearchCase::IgnoreCase);
}

constexpr float UDisplayClusterConfigurationViewport::ViewportMinimumSize = 1.0f;
constexpr float UDisplayClusterConfigurationViewport::ViewportMaximumSize = 15360.0f;

UDisplayClusterConfigurationViewport::UDisplayClusterConfigurationViewport()
{
#if WITH_EDITORONLY_DATA
	bIsVisible = true;
	bIsUnlocked = true;
#endif
}

void UDisplayClusterConfigurationViewport::PostLoad()
{
	Super::PostLoad();

#if WITH_EDITOR
	PRAGMA_DISABLE_DEPRECATION_WARNINGS
		if (!IsValid(RenderSettings.Media.MediaInput.MediaSource) && IsValid(RenderSettings.Media.MediaSource))
		{
			RenderSettings.Media.MediaInput.MediaSource = RenderSettings.Media.MediaSource;
			RenderSettings.Media.MediaSource = nullptr;
		}

		if (RenderSettings.Media.MediaOutputs.IsEmpty() && IsValid(RenderSettings.Media.MediaOutput))
		{
			RenderSettings.Media.MediaOutputs.Add({ RenderSettings.Media.MediaOutput , RenderSettings.Media.OutputSyncPolicy });
			RenderSettings.Media.MediaOutput = nullptr;
			RenderSettings.Media.OutputSyncPolicy = nullptr;
		}
	PRAGMA_ENABLE_DEPRECATION_WARNINGS
#endif // WITH_EDITOR

	// 5.8+ backward compatibility path for 'Simple' projection policy
	FDisplayClusterConfigurationUtils::RedirectSimpleToMeshPolicy(this);
}

#if WITH_EDITOR
void UDisplayClusterConfigurationViewport::PreEditChange(FEditPropertyChain& PropertyAboutToChange)
{
	if (TDoubleLinkedList<FProperty*>::TDoubleLinkedListNode* ActiveMemberNode = PropertyAboutToChange.
		GetActiveMemberNode())
	{
		if (const FStructProperty* StructProperty = CastField<FStructProperty>(ActiveMemberNode->GetValue()))
		{
			if (StructProperty->GetFName() == GET_MEMBER_NAME_CHECKED(UDisplayClusterConfigurationViewport, Region))
			{
				if (DisablePreviewTexture())
				{
					bIsManagingPreviewTexture = true;
				}
			}
		}
	}
	
	Super::PreEditChange(PropertyAboutToChange);
}

void UDisplayClusterConfigurationViewport::PostEditChangeChainProperty(FPropertyChangedChainEvent& PropertyChangedEvent)
{
	// A new upscaling method gets that method's settings (as the details panel does before it sets the method).
	// Script edits may write the whole RenderSettings (Python reports only the member property).
	if (PropertyChangedEvent.ChangeType != EPropertyChangeType::Interactive
		&& !GIsTransacting
		&& (PropertyChangedEvent.GetPropertyName() == GET_MEMBER_NAME_CHECKED(UDisplayClusterConfigurationViewport, RenderSettings)
			|| UE::DisplayClusterConfiguration::TemplatePropagation::ChainContainsProperty(PropertyChangedEvent.PropertyChain, GET_MEMBER_NAME_CHECKED(FDisplayClusterConfigurationViewport_RenderSettings, UpscalerSettings))))
	{
		RenderSettings.UpscalerSettings.RefreshEditingData();
	}

	if (PropertyChangedEvent.ChangeType != EPropertyChangeType::Interactive)
	{
		if (TDoubleLinkedList<FProperty*>::TDoubleLinkedListNode* ActiveMemberNode = PropertyChangedEvent.
			PropertyChain.GetActiveMemberNode())
		{
			if (const FStructProperty* StructProperty = CastField<FStructProperty>(ActiveMemberNode->GetValue()))
			{
				if (StructProperty->GetFName() == GET_MEMBER_NAME_CHECKED(UDisplayClusterConfigurationViewport, Region))
				{
					if (bIsManagingPreviewTexture)
					{
						EnablePreviewTexture();
					}
				}
			}
		}
	}
	
	Super::PostEditChangeChainProperty(PropertyChangedEvent);

	OnPostEditChangeChainProperty.Broadcast(PropertyChangedEvent);
}

void UDisplayClusterConfigurationViewport::EnablePreviewTexture()
{
	bAllowPreviewTexture = true;
	bIsManagingPreviewTexture = false;
}

bool UDisplayClusterConfigurationViewport::DisablePreviewTexture()
{
	if (bAllowPreviewTexture)
	{
		bAllowPreviewTexture = false;
		return true;
	}
	
	return false;
}

void UDisplayClusterConfigurationViewport::OnPreCompile(FCompilerResultsLog& MessageLog)
{
	Super::OnPreCompile(MessageLog);

	if (!bAllowPreviewTexture)
	{
		// Verify correct rendering value is applied. This branch shouldn't be hit as long as the Region
		// struct always has a final PostEditChangeProperty called without a change type of Interactive, but may
		// be hit when compiling after this viewport was deleted and then the deletion undone.
		EnablePreviewTexture();
	}
}

void UDisplayClusterConfigurationClusterNode::PostEditChangeChainProperty(FPropertyChangedChainEvent& PropertyChangedEvent)
{
	Super::PostEditChangeChainProperty(PropertyChangedEvent);

	OnPostEditChangeChainProperty.Broadcast(PropertyChangedEvent);
}

void UDisplayClusterConfigurationHostDisplayData::PostEditChangeChainProperty(FPropertyChangedChainEvent& PropertyChangedEvent)
{
	Super::PostEditChangeChainProperty(PropertyChangedEvent);

	OnPostEditChangeChainProperty.Broadcast(PropertyChangedEvent);
}
#endif

void UDisplayClusterConfigurationClusterNode::PostLoad()
{
	Super::PostLoad();

#if WITH_EDITOR
	PRAGMA_DISABLE_DEPRECATION_WARNINGS
		if (!IsValid(Media.MediaInput.MediaSource) && IsValid(Media.MediaSource))
		{
			Media.MediaInput.MediaSource = Media.MediaSource;
			Media.MediaSource = nullptr;
		}

		if (Media.MediaOutputs.IsEmpty() && IsValid(Media.MediaOutput))
		{
			Media.MediaOutputs.Add({ Media.MediaOutput, Media.OutputSyncPolicy });
			Media.MediaOutput = nullptr;
			Media.OutputSyncPolicy = nullptr;
		}

		if (MediaSettings.MediaOutputs.IsEmpty() && Media.MediaOutputs.Num() > 0)
		{
			MediaSettings.bEnable = Media.bEnable;
			MediaSettings.MediaOutputs = Media.MediaOutputs;
			Media.bEnable = false;
			Media.MediaOutputs.Empty();
		}
	PRAGMA_ENABLE_DEPRECATION_WARNINGS
#endif // WITH_EDITOR
}

void UDisplayClusterConfigurationClusterNode::Serialize(FArchive& Ar)
{
	// When loading, overwrite Media settings with defaults unless this is the archetype
	if (Ar.IsLoading() && !IsTemplate())
	{
		const FDisplayClusterConfigurationMediaNodeBackbuffer MediaSettingsOriginal = MediaSettings;
		Super::Serialize(Ar);
		MediaSettings = MediaSettingsOriginal;
	}
	else
	{
		Super::Serialize(Ar);
	}
}

UDisplayClusterConfigurationClusterNode::UDisplayClusterConfigurationClusterNode()
	: bIsSoundEnabled(false)
#if WITH_EDITORONLY_DATA
	, bIsVisible(true)
	, bIsUnlocked(true)
#endif
{
}

UDisplayClusterConfigurationHostDisplayData::UDisplayClusterConfigurationHostDisplayData()
	: bIsVisible(true)
	, bIsUnlocked(true)
{
	SetFlags(RF_Public);
}

void UDisplayClusterConfigurationClusterNode::GetObjectsToExport(TArray<UObject*>& OutObjects)
{
	Super::GetObjectsToExport(OutObjects);
	SAVE_MAP(Viewports);
}

void UDisplayClusterConfigurationCluster::PostLoad()
{
	Super::PostLoad();

#if WITH_EDITOR
	PRAGMA_DISABLE_DEPRECATION_WARNINGS
	if (Failover.FailoverPolicy == EDisplayClusterConfigurationFailoverPolicy::DropSecondaryNodesOnly)
	{
		Failover.bEnabled = true;
	}
	PRAGMA_ENABLE_DEPRECATION_WARNINGS
#endif // WITH_EDITOR
}

void UDisplayClusterConfigurationCluster::GetObjectsToExport(TArray<UObject*>& OutObjects)
{
	Super::GetObjectsToExport(OutObjects);
	SAVE_MAP(Nodes);
}

void UDisplayClusterConfigurationData_Base::Serialize(FArchive& Ar)
{
#if WITH_EDITOR
	// [UE-395294] Only reparent and republish the subobjects for a real package save (persistent FLinkerSave). This path also
	// fired for in-memory, non-persistent archives such as CopyPropertiesForUnrelatedObjects, which the level-instance refresh
	// runs over the CDO config: reparenting the CDO's exported subobjects mid-copy desynced a cluster node's nested viewports
	// from their transacted identity, so a viewport lost its Region (fell back to the class default 0x0) on undo/redo. The
	// .ndisplay export is a JSON serializer and never used this path.
	if (Ar.IsSaving() && !Ar.IsTransacting() && Ar.IsPersistent())
	{
		/*
		 * We need to set everything to public so it can be saved & referenced properly with the object.
		 * The object ownership doesn't seem to be correct at this stage either and is sometimes
		 * owned by the main data object, but since subobjects embed subobjects the correct parent
		 * should be set prior to save.
		 */

		SetFlags(RF_Public);
		ClearFlags(RF_Transient);
		
		ExportedObjects.Reset();
		GetObjectsToExport(MutableView(ExportedObjects));
		for (UObject* Object : ExportedObjects)
		{
			if (!ensure(Object != nullptr))
			{
				UE_LOGF(LogDisplayClusterConfiguration, Warning, "Null object passed to GetObjectsToExport");
				continue;
			}
			if (Object->GetOuter() != this)
			{
				Object->Rename(nullptr, this, REN_DoNotDirty | REN_DontCreateRedirectors | REN_AllowPackageLinkerMismatch);
			}
			Object->SetFlags(RF_Public);
			Object->ClearFlags(RF_Transient);
		}
	}
#endif
	
	Super::Serialize(Ar);
}

#if WITH_EDITOR
/** The value of a template's member property before an edit, and the archetype instances that may follow the edit. */
struct FDisplayClusterConfigurationTemplateEdit
{
	explicit FDisplayClusterConfigurationTemplateEdit(const FProperty* InProperty)
		: Property(InProperty)
		, OldValue(InProperty->AllocateAndInitializeValue())
	{
	}

	~FDisplayClusterConfigurationTemplateEdit()
	{
		Property->DestroyAndFreeValue(OldValue);
	}

	FDisplayClusterConfigurationTemplateEdit(const FDisplayClusterConfigurationTemplateEdit&) = delete;
	FDisplayClusterConfigurationTemplateEdit& operator=(const FDisplayClusterConfigurationTemplateEdit&) = delete;

	const FProperty* Property = nullptr;
	void* OldValue = nullptr;
	TArray<TWeakObjectPtr<UObject>> Instances;
};

namespace UE::DisplayClusterConfiguration::TemplatePropagation
{
	/** Template edits are propagated in the editor only, and not while undo/redo restores the recorded values. */
	static bool ShouldPropagate(const UObject* Object)
	{
		return GIsEditor && !GIsTransacting && Object && Object->IsTemplate();
	}

	/** Property if it is a member of Object's class, otherwise (a field of a struct) null. */
	static FProperty* GetOwnMemberProperty(const UObject* Object, FProperty* Property)
	{
		const UClass* OwnerClass = Property ? Property->GetOwnerClass() : nullptr;
		return (OwnerClass && Object->GetClass()->IsChildOf(OwnerClass)) ? Property : nullptr;
	}

	/** The member property of a chain: the active member node, else the head. */
	static FProperty* GetMemberProperty(const FEditPropertyChain& PropertyChain)
	{
		if (const TDoubleLinkedList<FProperty*>::TDoubleLinkedListNode* MemberNode = PropertyChain.GetActiveMemberNode())
		{
			return MemberNode->GetValue();
		}

		return PropertyChain.GetHead() ? PropertyChain.GetHead()->GetValue() : nullptr;
	}

	/** Whether a struct value is merged field by field: it has reflected fields and no native comparison (property bags, instanced structs). */
	static bool IsMergedByField(const FStructProperty* StructProperty)
	{
		const UScriptStruct* Struct = StructProperty ? StructProperty->Struct.Get() : nullptr;
		if (Struct == nullptr || (Struct->StructFlags & STRUCT_IdenticalNative) != 0)
		{
			return false;
		}

		const TFieldIterator<FProperty> FirstField(Struct);
		return static_cast<bool>(FirstField);
	}

	/**
	 * Three-way merge of a template edit into an instance value: a field the edit changed is copied (Old -> New) when the
	 * instance still has the old value; a field the instance overrides is kept. Struct values merge per field.
	 * Values are single elements: nDisplay config objects don't use static arrays.
	 * Returns whether the instance value changed (or would change, when bApply is false).
	 */
	static bool MergeValue(const FProperty* Property, const void* OldValue, const void* NewValue, void* InstanceValue, bool bApply)
	{
		if (Property->Identical(OldValue, NewValue, PPF_DeepComparison) || Property->Identical(InstanceValue, NewValue, PPF_DeepComparison))
		{
			return false;
		}

		if (Property->Identical(InstanceValue, OldValue, PPF_DeepComparison))
		{
			if (bApply)
			{
				Property->CopySingleValue(InstanceValue, NewValue);
			}
			return true;
		}

		const FStructProperty* StructProperty = CastField<FStructProperty>(Property);
		if (!IsMergedByField(StructProperty))
		{
			// The instance overrides this value
			return false;
		}

		bool bChanged = false;
		for (TFieldIterator<FProperty> It(StructProperty->Struct); It; ++It)
		{
			bChanged |= MergeValue(*It, It->ContainerPtrToValuePtr<void>(OldValue), It->ContainerPtrToValuePtr<void>(NewValue),
				It->ContainerPtrToValuePtr<void>(InstanceValue), bApply);
		}

		return bChanged;
	}
}

bool UDisplayClusterConfigurationData_Base::IsPropagatedToArchetypeInstances(const FProperty* MemberProperty)
{
	if (MemberProperty == nullptr
		|| MemberProperty->HasAnyPropertyFlags(CPF_Transient | CPF_Config | CPF_InstancedReference)
		|| MemberProperty->GetFName() == GetExportedObjectsMemberName())
	{
		return false;
	}

	// Containers of subobjects (Nodes, Viewports, ...) are synced by the root actor; their elements propagate themselves.
	// Structs holding instanced objects (media, time step) are copied as the root actor's construction script copies them.
	return MemberProperty->IsA<FStructProperty>() || !MemberProperty->HasAnyPropertyFlags(CPF_ContainsInstancedReference);
}

void UDisplayClusterConfigurationData_Base::CaptureTemplateEdit(FProperty* MemberProperty)
{
	using namespace UE::DisplayClusterConfiguration::TemplatePropagation;

	if (!ShouldPropagate(this) || !IsPropagatedToArchetypeInstances(MemberProperty))
	{
		return;
	}

	TSharedPtr<FDisplayClusterConfigurationTemplateEdit> Edit = MakeShared<FDisplayClusterConfigurationTemplateEdit>(MemberProperty);
	MemberProperty->CopySingleValue(Edit->OldValue, MemberProperty->ContainerPtrToValuePtr<void>(this));

	TArray<UObject*> ArchetypeInstances;
	GetArchetypeInstances(ArchetypeInstances);

	for (UObject* Instance : ArchetypeInstances)
	{
		// Only direct instances in editor worlds: nested templates (child Blueprints) propagate their own edits
		if (IsValid(Instance)
			&& !Instance->IsTemplate()
			&& Instance->GetArchetype() == this
			&& !Instance->GetPackage()->HasAnyPackageFlags(PKG_PlayInEditor))
		{
			Edit->Instances.Add(Instance);
		}
	}

	TemplateEdits.Add(MemberProperty, Edit);
}

void UDisplayClusterConfigurationData_Base::PropagateTemplateEdit(FPropertyChangedEvent& PropertyChangedEvent, FEditPropertyChain* PropertyChain, bool bNotifyInstances)
{
	using namespace UE::DisplayClusterConfiguration::TemplatePropagation;

	FProperty* MemberProperty = PropertyChain ? GetMemberProperty(*PropertyChain) : PropertyChangedEvent.MemberProperty;
	MemberProperty = MemberProperty ? GetOwnMemberProperty(this, MemberProperty) : nullptr;
	if (MemberProperty == nullptr || !ShouldPropagate(this))
	{
		return;
	}

	// Interactive changes (and a final one) follow a single PreEditChange, so keep the edit until the final change
	TSharedPtr<FDisplayClusterConfigurationTemplateEdit> Edit;
	if (PropertyChangedEvent.ChangeType == EPropertyChangeType::Interactive)
	{
		Edit = TemplateEdits.FindRef(MemberProperty);
	}
	else
	{
		TemplateEdits.RemoveAndCopyValue(MemberProperty, Edit);
	}

	if (!Edit.IsValid())
	{
		return;
	}

	const void* NewValue = MemberProperty->ContainerPtrToValuePtr<void>(this);
	for (const TWeakObjectPtr<UObject>& WeakInstance : Edit->Instances)
	{
		UObject* Instance = WeakInstance.Get();
		void* InstanceValue = IsValid(Instance) ? MemberProperty->ContainerPtrToValuePtr<void>(Instance) : nullptr;

		// The details panel, and Python's set_editor_property, may already have copied the value
		if (InstanceValue == nullptr || !MergeValue(MemberProperty, Edit->OldValue, NewValue, InstanceValue, false))
		{
			continue;
		}

		if (bNotifyInstances)
		{
			// Calls Modify(), so the instance is recorded in the open transaction
			Instance->PreEditChange(MemberProperty);
		}
		else
		{
			Instance->Modify();
		}

		MergeValue(MemberProperty, Edit->OldValue, NewValue, InstanceValue, true);

		if (bNotifyInstances)
		{
			if (PropertyChain)
			{
				FPropertyChangedChainEvent InstanceEvent(*PropertyChain, PropertyChangedEvent);
				Instance->PostEditChangeChainProperty(InstanceEvent);
			}
			else
			{
				FEditPropertyChain InstanceChain;
				InstanceChain.AddHead(MemberProperty);
				if (PropertyChangedEvent.Property && PropertyChangedEvent.Property != MemberProperty)
				{
					InstanceChain.AddTail(PropertyChangedEvent.Property);
				}
				InstanceChain.SetActiveMemberPropertyNode(MemberProperty);
				InstanceChain.SetActivePropertyNode(PropertyChangedEvent.Property ? PropertyChangedEvent.Property : MemberProperty);

				FPropertyChangedChainEvent InstanceEvent(InstanceChain, PropertyChangedEvent);
				Instance->PostEditChangeChainProperty(InstanceEvent);
			}
		}
	}

	// The next interactive change starts from this value: instances that followed it are still inheriting
	if (PropertyChangedEvent.ChangeType == EPropertyChangeType::Interactive)
	{
		MemberProperty->CopySingleValue(Edit->OldValue, NewValue);
	}
}

void UDisplayClusterConfigurationData_Base::PreEditChange(FProperty* PropertyAboutToChange)
{
	Super::PreEditChange(PropertyAboutToChange);

	if (!bIsInPreEditChangeChain && PropertyAboutToChange)
	{
		CaptureTemplateEdit(UE::DisplayClusterConfiguration::TemplatePropagation::GetOwnMemberProperty(this, PropertyAboutToChange));
	}
}

void UDisplayClusterConfigurationData_Base::PreEditChange(FEditPropertyChain& PropertyAboutToChange)
{
	using namespace UE::DisplayClusterConfiguration::TemplatePropagation;

	if (FProperty* MemberProperty = GetMemberProperty(PropertyAboutToChange))
	{
		CaptureTemplateEdit(GetOwnMemberProperty(this, MemberProperty));
	}

	TGuardValue<bool> ChainGuard(bIsInPreEditChangeChain, true);
	Super::PreEditChange(PropertyAboutToChange);
}

void UDisplayClusterConfigurationData_Base::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	if (!bIsInPostEditChangeChain)
	{
		// UObject doesn't notify archetype instances of a non-chain change, so notify them here
		PropagateTemplateEdit(PropertyChangedEvent, nullptr, true);
	}

	Super::PostEditChangeProperty(PropertyChangedEvent);
}

void UDisplayClusterConfigurationData_Base::PostEditChangeChainProperty(FPropertyChangedChainEvent& PropertyChangedEvent)
{
	// UObject::PostEditChangeChainProperty notifies the archetype instances of an archetype's member change (head of the
	// chain), so copy the values before it does. Otherwise notify them here.
	const bool bUObjectNotifiesInstances = !FApp::IsGame()
		&& HasAnyFlags(RF_ClassDefaultObject | RF_ArchetypeObject)
		&& PropertyChangedEvent.PropertyChain.GetActiveMemberNode() == PropertyChangedEvent.PropertyChain.GetHead();
	PropagateTemplateEdit(PropertyChangedEvent, &PropertyChangedEvent.PropertyChain, !bUObjectNotifiesInstances);

	TGuardValue<bool> ChainGuard(bIsInPostEditChangeChain, true);
	Super::PostEditChangeChainProperty(PropertyChangedEvent);
}
#endif

void UDisplayClusterConfigurationScene::GetObjectsToExport(TArray<UObject*>& OutObjects)
{
	Super::GetObjectsToExport(OutObjects);
	
	SAVE_MAP(Xforms);
	SAVE_MAP(Screens);
	SAVE_MAP(Cameras);
}

FDisplayClusterConfigurationPrimaryNodePorts::FDisplayClusterConfigurationPrimaryNodePorts()
	: ClusterSync        (41001)
	, ClusterEventsJson  (41003)
	, ClusterEventsBinary(41004)
{
}

FDisplayClusterConfigurationClusterSync::FDisplayClusterConfigurationClusterSync()
{
	using namespace DisplayClusterConfigurationStrings::config;
	RenderSyncPolicy.Type = cluster::render_sync::Ethernet;
	InputSyncPolicy.Type  = cluster::input_sync::InputSyncPolicyReplicatePrimary;
}

FDisplayClusterConfigurationNetworkSettings::FDisplayClusterConfigurationNetworkSettings()
	: ConnectRetriesAmount     (300)
	, ConnectRetryDelay        (1000) // 1 second between attempts
	, GameStartBarrierTimeout  (1000 * 60 * 60) // 1 hour
	, FrameStartBarrierTimeout (1000 * 60 * 30) // 30 minutes
	, FrameEndBarrierTimeout   (1000 * 60 * 30) // 30 minutes
	, RenderSyncBarrierTimeout (1000 * 60 * 30) // 30 minutes
{
}

FDisplayClusterConfigurationFailoverSettings::FDisplayClusterConfigurationFailoverSettings()
	: bEnabled(false)
{
}

void UDisplayClusterConfigurationViewport::GetReferencedMeshNames(TArray<FString>& OutMeshNames) const
{
	// Collect all mesh references from projection policies
	for (const TPair<FString, FString>& It : ProjectionPolicy.Parameters)
	{
		if (ProjectionPolicy.Type.Compare(DisplayClusterProjectionStrings::projection::Mesh, ESearchCase::IgnoreCase) == 0)
		{
			if (It.Key.Compare(DisplayClusterProjectionStrings::cfg::mesh::Component, ESearchCase::IgnoreCase) == 0)
			{
				OutMeshNames.Add(It.Value);
			}
		}
	}
}

void UDisplayClusterConfigurationClusterNode::GetViewportIds(TArray<FString>& OutViewportIds) const
{
	Viewports.GenerateKeyArray(OutViewportIds);
}

UDisplayClusterConfigurationViewport* UDisplayClusterConfigurationClusterNode::GetViewport(const FString& ViewportId) const
{
	TObjectPtr<UDisplayClusterConfigurationViewport> const* Viewport = Viewports.Find(ViewportId);
	return Viewport ? *Viewport : nullptr;
}

void UDisplayClusterConfigurationClusterNode::GetReferencedMeshNames(TArray<FString>& OutMeshNames) const
{
	for (const TPair<FString, TObjectPtr<UDisplayClusterConfigurationViewport>>& It : Viewports)
	{
		if (It.Value == nullptr)
		{
			// Could be null temporarily during a reimport when this is called.
			continue;
		}
		It.Value->GetReferencedMeshNames(OutMeshNames);
	}
}

void UDisplayClusterConfigurationCluster::GetNodeIds(TArray<FString>& OutNodeIds) const
{
	Nodes.GenerateKeyArray(OutNodeIds);
}

UDisplayClusterConfigurationClusterNode* UDisplayClusterConfigurationCluster::GetNode(const FString& NodeId) const
{
	TObjectPtr<UDisplayClusterConfigurationClusterNode> const* Node = Nodes.Find(NodeId);
	return Node ? *Node : nullptr;
}

void UDisplayClusterConfigurationCluster::GetReferencedMeshNames(TArray<FString>& OutMeshNames) const
{
	for (const TPair<FString, TObjectPtr<UDisplayClusterConfigurationClusterNode>>& It : Nodes)
	{
		if (It.Value == nullptr)
		{
			// Could be null temporarily during a reimport when this is called.
			continue;
		}
		It.Value->GetReferencedMeshNames(OutMeshNames);
	}
}

void UDisplayClusterConfigurationData::GetReferencedMeshNames(TArray<FString>& OutMeshNames) const
{
	if (Cluster != nullptr)
	{
		Cluster->GetReferencedMeshNames(OutMeshNames);
	}
}

uint32 UDisplayClusterConfigurationData::GetNumberOfClusterNodes() const
{
	return Cluster ? static_cast<uint32>(Cluster->Nodes.Num()) : 0;
}

FString UDisplayClusterConfigurationData::GetPrimaryNodeAddress() const
{
	if (Cluster)
	{
		const FString& PrimaryNodeId = Cluster->PrimaryNode.Id;
		if (UDisplayClusterConfigurationClusterNode* const PrimaryNode = Cluster->GetNode(PrimaryNodeId))
		{
			return PrimaryNode->Host;
		}
	}

	return FString();
}

UDisplayClusterConfigurationData* UDisplayClusterConfigurationData::CreateNewConfigData(UObject* Owner, EObjectFlags ObjectFlags)
{
	UDisplayClusterConfigurationData* NewConfigData = NewObject<UDisplayClusterConfigurationData>(Owner ? Owner : GetTransientPackage(), NAME_None,
		ObjectFlags | RF_ArchetypeObject | RF_Public | RF_Transactional);

	NewConfigData->Scene = NewObject<UDisplayClusterConfigurationScene>(NewConfigData, NAME_None,
		RF_ArchetypeObject | RF_Public | RF_Transactional);

	NewConfigData->Cluster = NewObject<UDisplayClusterConfigurationCluster>(NewConfigData, NAME_None,
		RF_ArchetypeObject | RF_Public | RF_Transactional);

	return NewConfigData;
}

#if WITH_EDITOR
void UDisplayClusterConfigurationData::PostEditChangeChainProperty(struct FPropertyChangedChainEvent& PropertyChangedEvent)
{
	auto ChainContainsProperty = [&PropertyChangedEvent](const FName& InPropertyName)
	{
		TDoubleLinkedList<FProperty*>::TDoubleLinkedListNode* CurrentNode = PropertyChangedEvent.PropertyChain.GetActiveNode();
		while (CurrentNode)
		{
			if (FProperty* Property = CurrentNode->GetValue())
			{
				if (Property->GetFName() == InPropertyName)
				{
					return  true;
				}
			}

			CurrentNode = CurrentNode->GetPrevNode();
		}

		return false;
	};
	
	const FName PropertyName = PropertyChangedEvent.GetPropertyName();

	// Script edits may change a method or its parameters by writing the whole StageSettings (Python reports only the member property)
	const bool bIsWholeStageSettingsEdit = PropertyName == GET_MEMBER_NAME_CHECKED(UDisplayClusterConfigurationData, StageSettings);
	const bool bIsOuterUpscalerEdit = bIsWholeStageSettingsEdit || ChainContainsProperty(GET_MEMBER_NAME_CHECKED(FDisplayClusterConfigurationICVFX_StageSettings, OuterViewportUpscalerSettings));
	const bool bIsInnerUpscalerEdit = bIsWholeStageSettingsEdit || ChainContainsProperty(GET_MEMBER_NAME_CHECKED(FDisplayClusterConfigurationICVFX_StageSettings, GlobalInnerFrustumUpscalerSettings));

	// A new upscaling method gets that method's settings (as the details panel does before it sets the method)
	if (PropertyChangedEvent.ChangeType != EPropertyChangeType::Interactive && !GIsTransacting)
	{
		if (bIsOuterUpscalerEdit)
		{
			StageSettings.OuterViewportUpscalerSettings.RefreshEditingData();
		}

		if (bIsInnerUpscalerEdit)
		{
			StageSettings.GlobalInnerFrustumUpscalerSettings.RefreshEditingData();
		}
	}

	if (bIsWholeStageSettingsEdit && !GIsTransacting && Cluster)
	{
		// Neither the method nor the parameter values are known to have changed, so only update the viewports that differ
		for (TTuple<FString, TObjectPtr<UDisplayClusterConfigurationClusterNode>>& Node : Cluster->Nodes)
		{
			if (!IsValid(Node.Value))
			{
				continue;
			}

			for (TTuple<FString, TObjectPtr<UDisplayClusterConfigurationViewport>>& Viewport : Node.Value->Viewports)
			{
				if (!IsValid(Viewport.Value))
				{
					continue;
				}

				FDisplayClusterConfigurationUpscalerSettings& ViewportUpscalerSettings = Viewport.Value->RenderSettings.UpscalerSettings;
				if (ViewportUpscalerSettings.MethodName != StageSettings.OuterViewportUpscalerSettings.MethodName)
				{
					Viewport.Value->Modify();
					ViewportUpscalerSettings.MethodName = StageSettings.OuterViewportUpscalerSettings.MethodName;
					ViewportUpscalerSettings.EditingData = StageSettings.OuterViewportUpscalerSettings.EditingData;
					ViewportUpscalerSettings.ParameterOverrideGuids.Empty();
					continue;
				}

				// Parameters the viewport doesn't override follow the stage's values, as for an edit inside the property bag
				FInstancedPropertyBag MigratedEditingData = ViewportUpscalerSettings.EditingData;
				MigratedEditingData.MigrateToNewBagInstanceWithOverrides(StageSettings.OuterViewportUpscalerSettings.EditingData, ViewportUpscalerSettings.ParameterOverrideGuids);
				if (!MigratedEditingData.Identical(&ViewportUpscalerSettings.EditingData, PPF_None))
				{
					Viewport.Value->Modify();
					ViewportUpscalerSettings.EditingData = MoveTemp(MigratedEditingData);
				}
			}
		}
	}
	else if (PropertyName == GET_MEMBER_NAME_CHECKED(FDisplayClusterConfigurationUpscalerSettings, MethodName)
		&& ChainContainsProperty(GET_MEMBER_NAME_CHECKED(FDisplayClusterConfigurationICVFX_StageSettings, OuterViewportUpscalerSettings)))
	{
		Modify();
		
		// All viewport upscaling methods should match the global outer viewport upscaling method
		if (Cluster)
		{
			for (TTuple<FString, TObjectPtr<UDisplayClusterConfigurationClusterNode>>& Node : Cluster->Nodes)
			{
				if (!IsValid(Node.Value))
				{
					continue;
				}

				for (TTuple<FString, TObjectPtr<UDisplayClusterConfigurationViewport>>& Viewport : Node.Value->Viewports)
				{
					if (!IsValid(Viewport.Value))
					{
						continue;
					}

					Viewport.Value->Modify();

					Viewport.Value->RenderSettings.UpscalerSettings.MethodName = StageSettings.OuterViewportUpscalerSettings.MethodName;
					Viewport.Value->RenderSettings.UpscalerSettings.EditingData = StageSettings.OuterViewportUpscalerSettings.EditingData;
					Viewport.Value->RenderSettings.UpscalerSettings.ParameterOverrideGuids.Empty();
				}
			}
		}
	}
	else if (ChainContainsProperty(GET_MEMBER_NAME_CHECKED(FDisplayClusterConfigurationUpscalerSettings, EditingData))
		&& ChainContainsProperty(GET_MEMBER_NAME_CHECKED(FDisplayClusterConfigurationICVFX_StageSettings, OuterViewportUpscalerSettings)))
	{
		Modify();
		
		// A property in the upscaler settings property bag has changed. Propagate the global property bag values to the viewports, considering viewport overrides
		if (Cluster)
		{
			for (TTuple<FString, TObjectPtr<UDisplayClusterConfigurationClusterNode>>& Node : Cluster->Nodes)
			{
				if (!IsValid(Node.Value))
				{
					continue;
				}

				for (TTuple<FString, TObjectPtr<UDisplayClusterConfigurationViewport>>& Viewport : Node.Value->Viewports)
				{
					if (!IsValid(Viewport.Value))
					{
						continue;
					}

					Viewport.Value->Modify();

					Viewport.Value->RenderSettings.UpscalerSettings.EditingData.MigrateToNewBagInstanceWithOverrides(
						StageSettings.OuterViewportUpscalerSettings.EditingData,
						Viewport.Value->RenderSettings.UpscalerSettings.ParameterOverrideGuids);
				}
			}
		}
	}
	
	Super::PostEditChangeChainProperty(PropertyChangedEvent);
}
#endif
