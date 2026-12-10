// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Containers/Map.h"
// FNodeWidgets is returned by value, so the full definition is needed rather than a forward declaration
#include "IDetailTreeNode.h"
#include "Param/ParamType.h"
#include "StructUtils/PropertyBag.h"
#include "Templates/SharedPointer.h"
#include "Templates/UnrealTemplate.h"
#include "Tools/Modes.h"
#include "UObject/SoftObjectPath.h"
#include "UObject/WeakObjectPtr.h"
#include "VariableWatchTraceReader.h"
#include "Variables/AnimNextVariableReference.h"
#include "Variables/VariablePickerArgs.h"
#include "Variables/UAFVariableScope.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/Views/STreeView.h"

class FMenuBuilder;
class IPropertyRowGenerator;
class UUAFComponent;
class UUAFVariableWatchSettings;
struct FAnimNextSoftVariableReference;
struct FPropertyChangedEvent;

namespace UE::Workspace
{
	class IWorkspaceEditor;
}

namespace UE::UAF::Editor
{

class IDebugObjectSelector;

// A row in the watch window. Groups are user-created folders; variables are the things actually
// being watched. Ungrouped variables sort above all groups.
struct FVariableWatchItem
{
	enum class EKind : uint8
	{
		Group,
		Variable,

		// One member inside a struct- or container-typed variable, expanded like a Details Panel
		// row. Carries no override of its own: overrides are per variable, whole value.
		StructMember,
	};

	EKind Kind = EKind::Variable;

	// Group
	FString GroupName;
	bool bExpanded = true;

	// Group children are its variables; Variable and StructMember children are the members of a
	// struct or container value
	TArray<TSharedPtr<FVariableWatchItem>> Children;

	// Variable
	FAnimNextVariableReference Variable;
	FAnimNextParamType Type;
	EUAFVariableScope Scope = EUAFVariableScope::Internal;

	// This variable's slot in the widget's two value bags. Distinct from the variable's own
	// name, which can collide between two watched variables declared on different assets.
	// StructMember items carry their owning variable's slot.
	FName ValueName;

	bool bOverrideEnabled = false;

	// Cleared when the last read off the debug target failed, so the row can say the value is
	// unavailable rather than showing a stale one
	bool bValueResolved = false;

	TWeakPtr<FVariableWatchItem> ParentGroup;

	// StructMember: child indices from the variable's generated root node down to this member.
	// Indices rather than names so array elements, which all share the inner property's name,
	// stay distinguishable.
	TArray<int32> NodePath;

	// StructMember: the variable this member belongs to, whose override state drives it
	TWeakPtr<FVariableWatchItem> OwningVariable;
};

// Live view of variable values on the workspace's debug target, with per-variable overrides that
// stomp those values at runtime.
//
// Values are read straight off the system running on the selected UUAFComponent, or out of the
// Rewind Debugger's recording at its current time while it is recording. Overrides are
// published to that component, which Run Anim Node applies at the top of every execution - the
// same path the UAF.SetOverrideVariable console commands drive.
class SVariableWatch : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SVariableWatch)
	{}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, const TWeakPtr<UE::Workspace::IWorkspaceEditor>& InWorkspaceEditor);

	virtual ~SVariableWatch() override;

	using FItemPtr = TSharedPtr<FVariableWatchItem>;

private:
	// SWidget interface
	virtual void Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime) override;
	virtual FReply OnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent) override;
	virtual void OnDragEnter(const FGeometry& MyGeometry, const FDragDropEvent& DragDropEvent) override;
	virtual void OnDragLeave(const FDragDropEvent& DragDropEvent) override;
	virtual FReply OnDragOver(const FGeometry& MyGeometry, const FDragDropEvent& DragDropEvent) override;
	virtual FReply OnDrop(const FGeometry& MyGeometry, const FDragDropEvent& DragDropEvent) override;

	friend class SVariableWatchRow;

	// Debug target
	void HandleWorkspaceEditorModeChanged(const FEditorModeID& InEditorModeId, bool bIsEnteringMode);
	void HandleWorkspaceDebugObjectChanged();
	TSharedPtr<IDebugObjectSelector> GetDebugObjectSelector() const;
	UUAFComponent* GetDebugTarget() const;

	// Tree
	TSharedRef<ITableRow> TreeView_OnGenerateRow(FItemPtr InItem, const TSharedRef<STableViewBase>& InOwnerTable);
	void TreeView_OnGetChildren(FItemPtr InItem, TArray<FItemPtr>& OutChildren);
	void TreeView_OnExpansionChanged(FItemPtr InItem, bool bInExpanded);
	TSharedPtr<SWidget> TreeView_OnContextMenuOpening();
	void BuildMoveToGroupMenu(FMenuBuilder& InMenuBuilder, TArray<FItemPtr> InSelection);

	// Rebuilds RootItems from Groups and Variables and refreshes the tree
	void RefreshTree();

	// Toolbar
	TSharedRef<SWidget> MakeToolbar();
	void HandleVariablePicked(const FAnimNextSoftVariableReference& InSoftVariableReference, const FAnimNextParamType& InType);

	// Narrows the picker, which enumerates the whole asset registry, to this workspace's assets
	EFilterVariableResult FilterPickedVariable(const FAnimNextSoftVariableReference& InSoftVariableReference) const;

	FReply HandleAddGroupClicked();
	FReply HandleClearOverridesClicked();
	bool HasAnyOverrideEnabled() const;

	// Watch list mutation. Each of these ends by saving state and republishing overrides.
	FItemPtr AddVariable(const FAnimNextVariableReference& InVariable, const FAnimNextParamType& InType, EUAFVariableScope InScope, const FItemPtr& InGroup);
	void RemoveItems(TConstArrayView<FItemPtr> InItems);
	FItemPtr AddGroup(const FString& InPreferredName);
	void RenameGroup(const FItemPtr& InGroup, const FString& InNewName);
	void MoveVariableToGroup(const FItemPtr& InVariable, const FItemPtr& InGroup);
	void SetOverrideEnabled(const FItemPtr& InVariable, bool bInEnabled);

	// Unique group name derived from InPreferredName
	FString MakeUniqueGroupName(const FString& InPreferredName) const;

	// Value bags
	// Adds or removes a variable's slot in both bags and rebuilds the row generators.
	void AddValueSlot(const FVariableWatchItem& InItem);
	void RemoveValueSlots(TConstArrayView<FName> InValueNames);
	void RebuildValueGenerators();

	// Rebuilds the StructMember child items of every watched variable from the generated node
	// tree. Called whenever the generators are rebuilt, since the nodes are what they mirror.
	void RebuildStructMembers();

	// Generated node for a value slot, optionally walking into a struct member. Null when the
	// generator produced no row for it.
	TSharedPtr<IDetailTreeNode> ResolveValueNode(FName InValueName, TConstArrayView<int32> InNodePath, bool bOverride) const;

	// Name and value widgets for a value slot or one of its members, from the live or the
	// override bag. Either may be null when the property editor cannot represent the type.
	FNodeWidgets GetValueNodeWidgets(FName InValueName, TConstArrayView<int32> InNodePath, bool bOverride) const;

	// Copies current values off the debug target into LiveValues
	void RefreshLiveValues();

	// Copies the debug target's values at the Rewind Debugger's current time into LiveValues.
	// Returns false when it is not recording, in which case the running system is read instead.
	bool RefreshValuesFromTrace();

	// Seeds an override with the variable's current live value, so enabling an override does not
	// snap the running system to a default
	void SeedOverrideFromLiveValue(const FVariableWatchItem& InItem);

	void HandleOverrideValueChanged(const FPropertyChangedEvent& InPropertyChangedEvent);

	// Overrides live on the debug target itself. Set and clear are targeted rather than
	// republishing the whole set, because clearing an override restores the variable's captured
	// pre-override value and a blanket clear would throw that capture away on every edit.
	void PushOverridesToTarget();
	void ClearOverrideOnTarget(const FItemPtr& InVariable);
	void ClearOverridesFromTarget();

	// Fully qualified Asset.Variable path, so a name shared by two workspace assets cannot
	// resolve to the wrong one
	static FString MakeOverridePath(const FVariableWatchItem& InVariable);

	// Persistence
	void SaveState() const;
	void LoadState();
	FSoftObjectPath GetWorkspacePath() const;
	static UUAFVariableWatchSettings* GetSettings();

private:
	TWeakPtr<UE::Workspace::IWorkspaceEditor> WorkspaceEditor;

	// Component whose overrides are currently registered. Kept so they can be withdrawn when
	// the selection moves on, rather than left stomping a component nobody is looking at.
	TWeakObjectPtr<UUAFComponent> RegisteredOverrideTarget;

	TSharedPtr<STreeView<FItemPtr>> TreeView;

	TArray<FItemPtr> RootItems;
	TArray<FItemPtr> Groups;
	TArray<FItemPtr> Variables;

	// Shared so the property row generators, which hold the bag for their own lifetime, cannot
	// outlive it during widget teardown
	TSharedRef<FInstancedPropertyBag> LiveValues = MakeShared<FInstancedPropertyBag>();
	TSharedRef<FInstancedPropertyBag> OverrideValues = MakeShared<FInstancedPropertyBag>();

	TSharedPtr<IPropertyRowGenerator> LiveValueGenerator;
	TSharedPtr<IPropertyRowGenerator> OverrideValueGenerator;

	// Value slot name to the generated node supplying its value widget
	TMap<FName, TSharedPtr<IDetailTreeNode>> LiveValueNodes;
	TMap<FName, TSharedPtr<IDetailTreeNode>> OverrideValueNodes;

	// Distinguishes value slots for identically named variables from different assets
	int32 NextValueSlotId = 0;

	FVariableWatchTraceReader TraceReader;

	// Live values are polled rather than pushed, so this throttles the poll well below frame rate
	double TimeSinceLastRefresh = 0.0;

	// Set while a variable drag is over the widget, to draw the drop feedback border
	bool bDragOver = false;

	// Suppresses SaveState while LoadState is populating the list
	bool bLoadingState = false;
};

}
