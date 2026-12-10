// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MuR/Mesh.h"
#include "Widgets/SCompoundWidget.h"
#include "MuCOE/SCustomizableObjectLayoutGrid.h"
#include "MuR/SkeletalMesh.h"
#include "MuR/ManagedPointer.h"
#include "MuR/Material.h"

template <typename ItemType> class SListView;

class ITableRow;
class SBorder;
class SMutableMeshViewer;
class SScrollBox;
class SSplitter;
class STableViewBase;
class SWidget;
class USkeletalMesh;

namespace UE::Mutable::Private
{
	class FSkeletalMesh;
	class FMeshBufferSet;
}

struct FAssetData;


/** Element representing a single mutable FMesh found inside one of the LODs of the FSkeletalMesh. */
struct FMutableSkeletalMeshMeshElement
{
	FText MeshIndex;
	FText VertexCount;
	FText FaceCount;

	/** The actual mutable mesh this element points to. Used to feed the embedded mesh viewer when the row is selected. */
	UE::Mutable::Private::TManagedPtr<const UE::Mutable::Private::FMesh> Mesh = nullptr;
};


/** Element representing one of the LODs found inside the mutable FSkeletalMesh. It holds the per LOD configuration as UI ready text. */
struct FMutableSkeletalMeshLODElement
{
	FText LODIndex;
	FText MeshCount;
	FText AllowCPUAccess;
	FText SupportUniformlyDistributedSampling;

	/** The meshes contained inside this LOD. Displayed as a secondary list inside the LOD row. */
	TSharedPtr<TArray<TSharedPtr<FMutableSkeletalMeshMeshElement>>> Meshes;
};


/** Element representing one of the material slots found inside the mutable FSkeletalMesh. */
struct FMutableSkeletalMeshMaterialSlotElement
{
	FText SlotIndex;
	FText SlotName;
	FText SlotId;
	FText MaterialType;
	FText OverlayMaterialType;
	FText UVChannelDensities;
};


/** Widget designed to show all the data found on a Mutable FSkeletalMesh */
class SMutableSkeletalMeshViewer : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SMutableSkeletalMeshViewer) {}
		SLATE_ARGUMENT_DEFAULT(UE::Mutable::Private::TManagedPtr<const UE::Mutable::Private::FSkeletalMesh>, SkeletalMesh){nullptr};
	SLATE_END_ARGS()

	/** Builds the widget */
	void Construct(const FArguments& InArgs);

	/** Set the Mutable Skeletal Mesh to be used for this widget */
	void SetSkeletalMesh(const UE::Mutable::Private::TManagedPtr<const UE::Mutable::Private::FSkeletalMesh>& InSkeletalMesh);

	/**
	 * Generates the secondary list view used to display the meshes contained inside a LOD.
	 * Called by each LOD row to build the list shown on its "Meshes" column.
	 * @param InMeshElements - The mesh elements belonging to the LOD whose row is being built.
	 * @return A SListView showing the provided meshes.
	 */
	TSharedRef<SWidget> GenerateMeshesListView(
		const TSharedPtr<TArray<TSharedPtr<FMutableSkeletalMeshMeshElement>>>& InMeshElements);

private:
	
		/** Generates the tables showing all the data found on the mutable skeletal mesh */
	TSharedRef<SWidget> GenerateDataTableSlates();

	/** Generates the slate hosting the embedded mesh viewer */
	TSharedRef<SWidget> GenerateMeshViewerSlates();

	/** Visibility of the embedded mesh viewer: visible only while a mesh is selected */
	EVisibility GetMeshViewerVisibility() const;

	/** Visibility of the "select a mesh" guidance message: visible only while no mesh is selected */
	EVisibility GetNoMeshMessageVisibility() const;

	/** Method called each time the skeletal mesh selected changes so the UI gets updated reliably */
	void OnSkeletalMeshChanged();

	/* Generic UI callbacks used to display the general data of the skeletal mesh */
	FText GetName() const;
	FText GetLODCount() const;
	FText GetMaterialSlotCount() const;
	FText GetFirstLODAvailable() const;
	FText GetFirstLODResident() const;
	FText GetMinLOD() const;
	FText GetMinQualityLevelLOD() const;

	/** Fills the LODs array with the per LOD configuration found on the mutable skeletal mesh */
	void FillLODsDataArray();

	/** Fills the MaterialSlots array with the material slot data found on the mutable skeletal mesh */
	void FillMaterialSlotsDataArray();

	/** Builds the list view showing the per LOD configuration (including each LOD's meshes) */
	TSharedRef<SWidget> GenerateLODsListView();

	/** Builds the list view showing the material slots */
	TSharedRef<SWidget> GenerateMaterialSlotsListView();

	/** Row generation callbacks for each of the views */
	TSharedRef<ITableRow> OnGenerateLODRow(TSharedPtr<FMutableSkeletalMeshLODElement> InLOD, const TSharedRef<STableViewBase>& OwnerTable);
	TSharedRef<ITableRow> OnGenerateMaterialSlotRow(TSharedPtr<FMutableSkeletalMeshMaterialSlotElement> InMaterialSlot, const TSharedRef<STableViewBase>& OwnerTable);
	TSharedRef<ITableRow> OnGenerateMeshRow(TSharedPtr<FMutableSkeletalMeshMeshElement> InMesh, const TSharedRef<STableViewBase>& OwnerTable);

	/**
	 * Callback invoked when the user selects a mesh row on a LOD's meshes list. Feeds the selected FMesh to the
	 * embedded mesh viewer and clears the selection on whichever other LOD's list was selected before.
	 * @param InSourceList - The meshes list that fired this selection change, used to coordinate the single selection.
	 */
	void OnMeshSelectionChanged(TSharedPtr<FMutableSkeletalMeshMeshElement> InMesh,
		TWeakPtr<SListView<TSharedPtr<FMutableSkeletalMeshMeshElement>>> InSourceList);
	
	/** Data backend for the widget. It represents the skeletal mesh that is being "displayed" */
	UE::Mutable::Private::TManagedPtr<const UE::Mutable::Private::FSkeletalMesh> MutableSkeletalMesh = nullptr;

	/** Splitter separating the data tables from the mesh preview, letting the user rescale the preview */
	TSharedPtr<SSplitter> SpaceSplitter;

	/** Embedded mesh viewer used to inspect in detail the FMesh selected on the meshes list */
	TSharedPtr<SMutableMeshViewer> MeshViewer;

	/** Whether a mesh is currently selected. Drives the mesh viewer vs the guidance message visibility. */
	bool bMeshSelected = false;

	/**
	 * The per LOD meshes list that currently holds the selection. Each LOD row owns its own list, so this is
	 * used to keep a single selection across all of them: when a mesh is selected on a different list, the
	 * previously selected one is cleared. Held weakly as the owning row may be destroyed at any time.
	 */
	TWeakPtr<SListView<TSharedPtr<FMutableSkeletalMeshMeshElement>>> SelectedMeshListView;

	/** Guards against re-entrancy while we programmatically clear the previously selected meshes list. */
	bool bUpdatingMeshSelection = false;

	/*
	 * Slate list views for the data found on the skeletal mesh.
	 */
	TSharedPtr<SListView<TSharedPtr<FMutableSkeletalMeshLODElement>>> LODsSlateView;
	TSharedPtr<SListView<TSharedPtr<FMutableSkeletalMeshMaterialSlotElement>>> MaterialSlotsSlateView;

	/*
	 * Elements used to feed the views above.
	 */
	TArray<TSharedPtr<FMutableSkeletalMeshLODElement>> LODs;
	TArray<TSharedPtr<FMutableSkeletalMeshMaterialSlotElement>> MaterialSlots;
};
