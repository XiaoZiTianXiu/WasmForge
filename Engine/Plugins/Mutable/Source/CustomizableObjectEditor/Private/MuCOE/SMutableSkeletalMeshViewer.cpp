// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.


#include "SMutableSkeletalMeshViewer.h"

#include "Containers/UnrealString.h"
#include "Engine/TextureStreamingTypes.h"
#include "Framework/Views/TableViewMetadata.h"
#include "MuCOE/SMutableMeshViewer.h"
#include "MuR/LOD.h"
#include "MuR/ManagedPointer.h"
#include "MuR/Material.h"
#include "MuR/MeshPrivate.h"
#include "MuR/SkeletalMesh.h"
#include "Styling/StyleColors.h"
#include "Widgets/Layout/SExpandableArea.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SSplitter.h"
#include "Widgets/Views/SListView.h"

namespace UE::Mutable::Private
{
	class FLOD;
}

class ITableRow;
class STableViewBase;
class SWidget;

#define LOCTEXT_NAMESPACE "CustomizableObjectEditor"


/** Namespace containing the IDs for the header on the LODs list */
namespace MutableSkeletalMeshLODsListColumns
{
	static const FName LODIndexColumnID("LOD");
	static const FName MeshCountColumnID("Mesh Count");
	static const FName CPUAccessColumnID("CPU Access");
	static const FName SamplingColumnID("Uniform Sampling");
	static const FName MeshesColumnID("Meshes");
}


/** Row element generated on the LODs list. It represents the UI side of the per LOD configuration. */
class SMutableSkeletalMeshLODListRow : public SMultiColumnTableRow<TSharedPtr<FMutableSkeletalMeshLODElement>>
{
public:
	void Construct(const FArguments& Args, const TSharedRef<STableViewBase>& InOwnerTableView,
	               const TSharedPtr<FMutableSkeletalMeshLODElement>& InRowItem, TSharedPtr<SMutableSkeletalMeshViewer> InHost)
	{
		RowItem = InRowItem;
		HostViewer = InHost;

		SMultiColumnTableRow<TSharedPtr<FMutableSkeletalMeshLODElement>>::Construct(
			STableRow::FArguments()
			.ShowSelection(false)
			, InOwnerTableView
		);
	}

	virtual TSharedRef<SWidget> GenerateWidgetForColumn(const FName& InColumnName) override
	{
		// The "Meshes" column hosts the secondary list with the meshes contained inside this LOD
		if (InColumnName == MutableSkeletalMeshLODsListColumns::MeshesColumnID)
		{
			if (RowItem->Meshes->Num())
			{
				return SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()
				[
					HostViewer->GenerateMeshesListView(RowItem->Meshes)
				];
			}
			else
			{
				return SNew(SHorizontalBox)
					
				+ SHorizontalBox::Slot()
				.VAlign(VAlign_Center)
				.HAlign(HAlign_Center)
				.Padding(4, 0)
				[
					SNew(STextBlock).Text(FText(INVTEXT("N/A")))
				];
			}
		}
		
		FText CellText = FText::GetEmpty();

		if (InColumnName == MutableSkeletalMeshLODsListColumns::LODIndexColumnID)
		{
			CellText = RowItem->LODIndex;
		}
		else if (InColumnName == MutableSkeletalMeshLODsListColumns::MeshCountColumnID)
		{
			CellText = RowItem->MeshCount;
		}
		else if (InColumnName == MutableSkeletalMeshLODsListColumns::CPUAccessColumnID)
		{
			CellText = RowItem->AllowCPUAccess;
		}
		else if (InColumnName == MutableSkeletalMeshLODsListColumns::SamplingColumnID)
		{
			CellText = RowItem->SupportUniformlyDistributedSampling;
		}
		else
		{
			return SNullWidget::NullWidget;
		}

		return SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.VAlign(VAlign_Center)
			.Padding(4, 0)
			[
				SNew(STextBlock)
				.Text(CellText)
			];
	}

private:
	TSharedPtr<FMutableSkeletalMeshLODElement> RowItem;
	TSharedPtr<SMutableSkeletalMeshViewer> HostViewer;
};


/** Namespace containing the IDs for the header on the material slots list */
namespace MutableSkeletalMeshMaterialSlotsListColumns
{
	static const FName SlotIndexColumnID("Slot");
	static const FName SlotNameColumnID("Name");
	static const FName SlotIdColumnID("Id");
	static const FName MaterialTypeColumnID("Material");
	static const FName OverlayMaterialTypeColumnID("OverlayMaterial");
	static const FName UVChannelDensitiesColumnID("UVDensities");
}


/** Row element generated on the material slots list. */
class SMutableSkeletalMeshMaterialSlotListRow : public SMultiColumnTableRow<TSharedPtr<FMutableSkeletalMeshMaterialSlotElement>>
{
public:
	void Construct(const FArguments& Args, const TSharedRef<STableViewBase>& InOwnerTableView,
	               const TSharedPtr<FMutableSkeletalMeshMaterialSlotElement>& InRowItem)
	{
		RowItem = InRowItem;

		SMultiColumnTableRow<TSharedPtr<FMutableSkeletalMeshMaterialSlotElement>>::Construct(
			STableRow::FArguments()
			.ShowSelection(false)
			, InOwnerTableView
		);
	}

	virtual TSharedRef<SWidget> GenerateWidgetForColumn(const FName& InColumnName) override
	{
		FText CellText = FText::GetEmpty();

		if (InColumnName == MutableSkeletalMeshMaterialSlotsListColumns::SlotIndexColumnID)
		{
			CellText = RowItem->SlotIndex;
		}
		else if (InColumnName == MutableSkeletalMeshMaterialSlotsListColumns::SlotNameColumnID)
		{
			CellText = RowItem->SlotName;
		}
		else if (InColumnName == MutableSkeletalMeshMaterialSlotsListColumns::SlotIdColumnID)
		{
			CellText = RowItem->SlotId;
		}
		else if (InColumnName == MutableSkeletalMeshMaterialSlotsListColumns::MaterialTypeColumnID)
		{
			CellText = RowItem->MaterialType;
		}
		else if (InColumnName == MutableSkeletalMeshMaterialSlotsListColumns::OverlayMaterialTypeColumnID)
		{
			CellText = RowItem->OverlayMaterialType;
		}
		else if (InColumnName == MutableSkeletalMeshMaterialSlotsListColumns::UVChannelDensitiesColumnID)
		{
			CellText = RowItem->UVChannelDensities;
		}
		else
		{
			return SNullWidget::NullWidget;
		}

		return SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.Padding(4, 0)
			[
				SNew(STextBlock).Text(CellText)
			];
	}

private:
	TSharedPtr<FMutableSkeletalMeshMaterialSlotElement> RowItem;
};


/** Namespace containing the IDs for the header on each LOD's meshes secondary list */
namespace MutableSkeletalMeshMeshesListColumns
{
	static const FName MeshIndexColumnID("Mesh");
	static const FName VertexCountColumnID("Vertices");
	static const FName FaceCountColumnID("Faces");
}


/** Row generated on a LOD's meshes secondary list. It represents a single mesh contained inside the LOD. */
class SMutableSkeletalMeshMeshListRow : public SMultiColumnTableRow<TSharedPtr<FMutableSkeletalMeshMeshElement>>
{
public:
	void Construct(const FArguments& Args, const TSharedRef<STableViewBase>& InOwnerTableView,
	               const TSharedPtr<FMutableSkeletalMeshMeshElement>& InRowItem)
	{
		RowItem = InRowItem;

		SMultiColumnTableRow<TSharedPtr<FMutableSkeletalMeshMeshElement>>::Construct(
			STableRow::FArguments()
			.ShowSelection(true)
			, InOwnerTableView
		);
	}

	virtual TSharedRef<SWidget> GenerateWidgetForColumn(const FName& InColumnName) override
	{
		FText CellText = FText::GetEmpty();

		if (InColumnName == MutableSkeletalMeshMeshesListColumns::MeshIndexColumnID)
		{
			CellText = RowItem->MeshIndex;
		}
		else if (InColumnName == MutableSkeletalMeshMeshesListColumns::VertexCountColumnID)
		{
			CellText = RowItem->VertexCount;
		}
		else if (InColumnName == MutableSkeletalMeshMeshesListColumns::FaceCountColumnID)
		{
			CellText = RowItem->FaceCount;
		}
		else
		{
			return SNullWidget::NullWidget;
		}

		return SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.Padding(4, 0)
			[
				SNew(STextBlock).Text(CellText)
			];
	}

private:
	TSharedPtr<FMutableSkeletalMeshMeshElement> RowItem;
};


void SMutableSkeletalMeshViewer::Construct(const FArguments& InArgs)
{
	// Splitter values
	constexpr float TablesSplitterValue = 0.90f;
	constexpr float MeshViewerSplitterValue = 0.10f;

	ChildSlot
	[
		SAssignNew(SpaceSplitter, SSplitter)
		.Orientation(Orient_Vertical)

		// Data tables (general data, LODs, material slots)
		+ SSplitter::Slot()
		.Value(TablesSplitterValue)
		[
			GenerateDataTableSlates()
		]

		// Mesh preview, kept at the bottom. The splitter lets the user rescale it.
		+ SSplitter::Slot()
		.Value(MeshViewerSplitterValue)
		[
			GenerateMeshViewerSlates()
		]
	];

	// If a skeletal mesh has been provided then do set it for this object
	if (InArgs._SkeletalMesh)
	{
		SetSkeletalMesh(InArgs._SkeletalMesh);
	}
}


void SMutableSkeletalMeshViewer::SetSkeletalMesh(const UE::Mutable::Private::TManagedPtr<const UE::Mutable::Private::FSkeletalMesh>& InSkeletalMesh)
{
	if (InSkeletalMesh != MutableSkeletalMesh)
	{
		MutableSkeletalMesh = InSkeletalMesh;
		
		OnSkeletalMeshChanged();
	}
}


TSharedRef<SWidget> SMutableSkeletalMeshViewer::GenerateMeshViewerSlates()
{
	return SNew(SVerticalBox)

	// Section title
	+ SVerticalBox::Slot()
	.AutoHeight()
	[
		SNew(STextBlock).Text(LOCTEXT("SkM_MeshPreviewTitle", "Mesh Preview"))
	]

	// Guidance message, shown while no mesh is selected
	+ SVerticalBox::Slot()
	.FillHeight(1.0f)
	.HAlign(HAlign_Center)
	.VAlign(VAlign_Center)
	[
		SNew(STextBlock)
		.Text(LOCTEXT("SkM_NoMeshSelectedMessage", "Select a LOD Mesh to preview it here"))
		.Visibility(this, &SMutableSkeletalMeshViewer::GetNoMeshMessageVisibility)
	]

	// Actual mesh viewer, shown while a mesh is selected
	+ SVerticalBox::Slot()
	.FillHeight(1.0f)
	[
		SAssignNew(MeshViewer, SMutableMeshViewer)
		.Visibility(this, &SMutableSkeletalMeshViewer::GetMeshViewerVisibility)
	];
}


EVisibility SMutableSkeletalMeshViewer::GetMeshViewerVisibility() const
{
	return bMeshSelected ? EVisibility::Visible : EVisibility::Collapsed;
}


EVisibility SMutableSkeletalMeshViewer::GetNoMeshMessageVisibility() const
{
	return bMeshSelected ? EVisibility::Collapsed : EVisibility::Visible;
}


TSharedRef<SWidget> SMutableSkeletalMeshViewer::GenerateDataTableSlates()
{
	// Formatting
	constexpr int32 IndentationSpace = 16;
	constexpr int32 SimpleSpacing = 1;

	constexpr int32 AfterTitleSpacing = 4;
	constexpr int32 EndOfSectionSpacing = 12;

	// Horizontal gap separating the two columns of the General Data section
	constexpr int32 ColumnSpacing = 46;

	// Naming
	const FText GeneralDataTitle = LOCTEXT("SkM_GeneralDataTitle", "General Data");
	const FText NameTitle = LOCTEXT("SkM_NameTitle", "Name : ");
	const FText LODCountTitle = LOCTEXT("SkM_LODCountTitle", "LOD count : ");
	const FText MaterialSlotCountTitle = LOCTEXT("SkM_MaterialSlotCountTitle", "Material slot count : ");
	const FText FirstLODAvailableTitle = LOCTEXT("SkM_FirstLODAvailableTitle", "First LOD available : ");
	const FText FirstLODResidentTitle = LOCTEXT("SkM_FirstLODResidentTitle", "First LOD resident : ");
	const FText MinLODTitle = LOCTEXT("SkM_MinLODTitle", "Min LOD : ");
	const FText MinQualityLevelLODTitle = LOCTEXT("SkM_MinQualityLevelLODTitle", "Min quality level LOD : ");

	const FText LODsTitle = LOCTEXT("SkM_LODsTitle", "LODs");
	const FText MaterialSlotsTitle = LOCTEXT("SkM_MaterialSlotsTitle", "Material Slots");

	// Helper lambda to build a "Title : Value" row, where the value comes from a member getter
	auto MakeDataRow = [this](const FText& InTitle, FText(SMutableSkeletalMeshViewer::*InGetter)() const) -> TSharedRef<SWidget>
	{
		return SNew(SHorizontalBox)

		+ SHorizontalBox::Slot()
		.AutoWidth()
		[
			SNew(STextBlock).Text(InTitle)
		]

		+ SHorizontalBox::Slot()
		.AutoWidth()
		[
			SNew(STextBlock).Text(this, InGetter)
		];
	};

	return SNew(SScrollBox)
	+ SScrollBox::Slot()
	[
		SNew(SVerticalBox)

		// General data ----------------------------------------------------------------
		+ SVerticalBox::Slot()
		.AutoHeight()
		[
			SNew(STextBlock).Text(GeneralDataTitle)
		]

		+ SVerticalBox::Slot()
		.Padding(IndentationSpace, AfterTitleSpacing)
		.AutoHeight()
		[
			// General data laid out in two columns to save on vertical space
			SNew(SHorizontalBox)

			// Left column
			+ SHorizontalBox::Slot()
			.AutoWidth()
			[
				SNew(SVerticalBox)
				
				+ SVerticalBox::Slot().Padding(0, SimpleSpacing).AutoHeight()
				[
					MakeDataRow(LODCountTitle, &SMutableSkeletalMeshViewer::GetLODCount)
				]

				+ SVerticalBox::Slot().Padding(0, SimpleSpacing).AutoHeight()
				[
					MakeDataRow(MinLODTitle, &SMutableSkeletalMeshViewer::GetMinLOD)
				]

				+ SVerticalBox::Slot().Padding(0, SimpleSpacing).AutoHeight()
				[
					MakeDataRow(MinQualityLevelLODTitle, &SMutableSkeletalMeshViewer::GetMinQualityLevelLOD)
				]
				
				+ SVerticalBox::Slot().Padding(0, SimpleSpacing).AutoHeight()
				[
					MakeDataRow(MaterialSlotCountTitle, &SMutableSkeletalMeshViewer::GetMaterialSlotCount)
				]
			]

			// Right column
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.Padding(ColumnSpacing, 0, 0, 0)
			[
				SNew(SVerticalBox)

				+ SVerticalBox::Slot().Padding(0, SimpleSpacing).AutoHeight()
				[
					MakeDataRow(NameTitle, &SMutableSkeletalMeshViewer::GetName)
				]
				
				+ SVerticalBox::Slot().Padding(0, SimpleSpacing).AutoHeight()
				[
					MakeDataRow(FirstLODResidentTitle, &SMutableSkeletalMeshViewer::GetFirstLODResident)
				]

				+ SVerticalBox::Slot().Padding(0, SimpleSpacing).AutoHeight()
				[
					MakeDataRow(FirstLODAvailableTitle, &SMutableSkeletalMeshViewer::GetFirstLODAvailable)
				]
			]
		]

		// LODs Data -----------------------------------------------------------------
		+ SVerticalBox::Slot()
		.Padding(0, EndOfSectionSpacing)
		.AutoHeight()
		[
			SNew(SExpandableArea)
			.InitiallyCollapsed(false)
			.AreaTitle(LODsTitle)
			.Padding(FMargin(IndentationSpace, AfterTitleSpacing))
			.BodyContent()
			[
				GenerateLODsListView()
			]
		]

		// Material Slots Data -------------------------------------------------------
		+ SVerticalBox::Slot()
		.Padding(0, EndOfSectionSpacing)
		.AutoHeight()
		[
			SNew(SExpandableArea)
			.InitiallyCollapsed(false)
			.AreaTitle(MaterialSlotsTitle)
			.Padding(FMargin(IndentationSpace, AfterTitleSpacing))
			.BodyContent()
			[
				GenerateMaterialSlotsListView()
			]
		]
	];
}


TSharedRef<SWidget> SMutableSkeletalMeshViewer::GenerateLODsListView()
{
	return SAssignNew(LODsSlateView, SListView<TSharedPtr<FMutableSkeletalMeshLODElement>>)
		.ListItemsSource(&LODs)
		.OnGenerateRow(this, &SMutableSkeletalMeshViewer::OnGenerateLODRow)
		.SelectionMode(ESelectionMode::None)
		.ConsumeMouseWheel(EConsumeMouseWheel::Never)
		.HeaderRow
		(
			SNew(SHeaderRow)

			+ SHeaderRow::Column(MutableSkeletalMeshLODsListColumns::LODIndexColumnID)
				.DefaultLabel(LOCTEXT("LODIndexLabel", "LOD"))
				.FillWidth(0.06f)

			+ SHeaderRow::Column(MutableSkeletalMeshLODsListColumns::MeshCountColumnID)
				.DefaultLabel(LOCTEXT("LODMeshCountLabel", "Mesh Count"))
				.FillWidth(0.1f)

			+ SHeaderRow::Column(MutableSkeletalMeshLODsListColumns::CPUAccessColumnID)
				.DefaultLabel(LOCTEXT("LODCPUAccessLabel", "CPU Access"))
				.FillWidth(0.1f)

			+ SHeaderRow::Column(MutableSkeletalMeshLODsListColumns::SamplingColumnID)
				.DefaultLabel(LOCTEXT("LODSamplingLabel", "Uniform Sampling"))
				.FillWidth(0.13f)

			+ SHeaderRow::Column(MutableSkeletalMeshLODsListColumns::MeshesColumnID)
				.DefaultLabel(LOCTEXT("LODMeshesLabel", "Meshes"))
				.FillWidth(0.61f)
		);
}


TSharedRef<SWidget> SMutableSkeletalMeshViewer::GenerateMaterialSlotsListView()
{
	return SAssignNew(MaterialSlotsSlateView, SListView<TSharedPtr<FMutableSkeletalMeshMaterialSlotElement>>)
		.ListItemsSource(&MaterialSlots)
		.OnGenerateRow(this, &SMutableSkeletalMeshViewer::OnGenerateMaterialSlotRow)
		.SelectionMode(ESelectionMode::None)
		.ConsumeMouseWheel(EConsumeMouseWheel::Never)
		.HeaderRow
		(
			SNew(SHeaderRow)

			+ SHeaderRow::Column(MutableSkeletalMeshMaterialSlotsListColumns::SlotIndexColumnID)
				.DefaultLabel(LOCTEXT("MaterialSlotIndexLabel", "Slot"))
				.FillWidth(0.1f)

			+ SHeaderRow::Column(MutableSkeletalMeshMaterialSlotsListColumns::SlotNameColumnID)
				.DefaultLabel(LOCTEXT("MaterialSlotNameLabel", "Name"))
				.FillWidth(0.4f)

			+ SHeaderRow::Column(MutableSkeletalMeshMaterialSlotsListColumns::SlotIdColumnID)
				.DefaultLabel(LOCTEXT("MaterialSlotIdLabel", "Id"))
				.FillWidth(0.2f)

			+ SHeaderRow::Column(MutableSkeletalMeshMaterialSlotsListColumns::MaterialTypeColumnID)
				.DefaultLabel(LOCTEXT("MaterialSlotTypeLabel", "Material"))
				.FillWidth(0.3f)

			+ SHeaderRow::Column(MutableSkeletalMeshMaterialSlotsListColumns::OverlayMaterialTypeColumnID)
				.DefaultLabel(LOCTEXT("MaterialSlotOverlayTypeLabel", "Overlay Material"))
				.FillWidth(0.3f)

			+ SHeaderRow::Column(MutableSkeletalMeshMaterialSlotsListColumns::UVChannelDensitiesColumnID)
				.DefaultLabel(LOCTEXT("MaterialSlotUVDensitiesLabel", "UV Densities"))
				.FillWidth(0.3f)
		);
}


TSharedRef<SWidget> SMutableSkeletalMeshViewer::GenerateMeshesListView(
	const TSharedPtr<TArray<TSharedPtr<FMutableSkeletalMeshMeshElement>>>& InMeshElements)
{
	// Heap cell holding a weak ptr to the list being built. It is captured by the selection delegate below so the
	// callback knows which list fired.
	using FMeshListView = SListView<TSharedPtr<FMutableSkeletalMeshMeshElement>>;
	TSharedRef<TWeakPtr<FMeshListView>> WeakListCell = MakeShared<TWeakPtr<FMeshListView>>();

	TSharedRef<FMeshListView> MeshListView =
		SNew(FMeshListView)
		.ListItemsSource(InMeshElements.Get())
		.OnGenerateRow(this, &SMutableSkeletalMeshViewer::OnGenerateMeshRow)
		.OnSelectionChanged_Lambda(
			[this, WeakListCell](TSharedPtr<FMutableSkeletalMeshMeshElement> InMesh, ESelectInfo::Type SelectInfo)
			{
				// Each time the Selected mesh changes we will know from which list that selection comes from
				OnMeshSelectionChanged(InMesh, *WeakListCell);
			})
		.SelectionMode(ESelectionMode::Single)
		.ConsumeMouseWheel(EConsumeMouseWheel::Never)
		.HeaderRow
		(
			SNew(SHeaderRow)

			+ SHeaderRow::Column(MutableSkeletalMeshMeshesListColumns::MeshIndexColumnID)
				.DefaultLabel(LOCTEXT("MeshIndexLabel", "Mesh"))
				.FillWidth(0.34f)

			+ SHeaderRow::Column(MutableSkeletalMeshMeshesListColumns::VertexCountColumnID)
				.DefaultLabel(LOCTEXT("MeshVertexCountLabel", "Vertices"))
				.FillWidth(0.33f)

			+ SHeaderRow::Column(MutableSkeletalMeshMeshesListColumns::FaceCountColumnID)
				.DefaultLabel(LOCTEXT("MeshFaceCountLabel", "Faces"))
				.FillWidth(0.33f)
		);

	*WeakListCell = MeshListView;

	return MeshListView;
}


void SMutableSkeletalMeshViewer::OnSkeletalMeshChanged()
{
	// The old LOD rows (and their meshes lists) are about to be discarded, so forget the tracked selection.
	SelectedMeshListView = nullptr;

	// Cache the data accessible from the FSkeletalMesh to be later used by the UI
	FillLODsDataArray();
	FillMaterialSlotsDataArray();
	
	// Make sure the lists get refreshed with the new contents
	if (LODsSlateView)
	{
		LODsSlateView->GetHeaderRow()->ResetColumnWidths();
		LODsSlateView->RequestListRefresh();
	}
	if (MaterialSlotsSlateView)
	{
		MaterialSlotsSlateView->GetHeaderRow()->ResetColumnWidths();
		MaterialSlotsSlateView->RequestListRefresh();
	}

	// A freshly set skeletal mesh has no selected mesh yet, so show the guidance message instead of
	// the previewer until the user picks a mesh on one of the LOD meshes lists.
	bMeshSelected = false;
	if (MeshViewer)
	{
		MeshViewer->SetMesh(nullptr);
	}
}


void SMutableSkeletalMeshViewer::FillLODsDataArray()
{
	using namespace UE::Mutable::Private;

	LODs.Empty();

	if (!MutableSkeletalMesh)
	{
		return;
	}

	const int32 LODCount = MutableSkeletalMesh->LODs.Num();
	for (int32 LODIndex = 0; LODIndex < LODCount; ++LODIndex)
	{
		TSharedPtr<FMutableSkeletalMeshLODElement> NewLOD = MakeShareable(new FMutableSkeletalMeshLODElement());

		NewLOD->LODIndex = FText::AsNumber(LODIndex);

		const TManagedPtr<const FLOD>& LOD = MutableSkeletalMesh->LODs[LODIndex];
		const int32 MeshCount = LOD ? LOD->Meshes.Num() : 0;
		NewLOD->MeshCount = FText::AsNumber(MeshCount);

		NewLOD->AllowCPUAccess = MutableSkeletalMesh->bAllowCPUAccess.IsValidIndex(LODIndex)
			? (MutableSkeletalMesh->bAllowCPUAccess[LODIndex] ? FText(INVTEXT("TRUE")) : FText(INVTEXT("FALSE")))
			: FText(INVTEXT("N/A"));

		NewLOD->SupportUniformlyDistributedSampling = MutableSkeletalMesh->bSupportUniformlyDistributedSampling.IsValidIndex(LODIndex)
			? (MutableSkeletalMesh->bSupportUniformlyDistributedSampling[LODIndex] ? FText(INVTEXT("TRUE")) : FText(INVTEXT("FALSE")))
			: FText(INVTEXT("N/A"));

		// Build the meshes contained inside this LOD, shown as a secondary list on the LOD row
		NewLOD->Meshes = MakeShareable(new TArray<TSharedPtr<FMutableSkeletalMeshMeshElement>>());
		for (int32 MeshIndex = 0; MeshIndex < MeshCount; ++MeshIndex)
		{
			const TManagedPtr<const FMesh>& Mesh = LOD->Meshes[MeshIndex];

			TSharedPtr<FMutableSkeletalMeshMeshElement> NewMesh = MakeShareable(new FMutableSkeletalMeshMeshElement());
			NewMesh->MeshIndex = FText::AsNumber(MeshIndex);
			NewMesh->VertexCount = FText::AsNumber(Mesh ? Mesh->GetVertexCount() : 0);
			NewMesh->FaceCount = FText::AsNumber(Mesh ? Mesh->GetFaceCount() : 0);
			NewMesh->Mesh = Mesh;

			NewLOD->Meshes->Add(NewMesh);
		}

		LODs.Add(NewLOD);
	}
}


void SMutableSkeletalMeshViewer::FillMaterialSlotsDataArray()
{
	using namespace UE::Mutable::Private;

	MaterialSlots.Empty();

	if (!MutableSkeletalMesh)
	{
		return;
	}

	const int32 SlotCount = MutableSkeletalMesh->MaterialSlotMaterials.Num();

	// Every producer appends to the five material slot arrays together, so they are always the same length.
	check(MutableSkeletalMesh->MaterialSlotOverlayMaterials.Num() == SlotCount);
	check(MutableSkeletalMesh->MaterialSlotNames.Num() == SlotCount);
	check(MutableSkeletalMesh->MaterialSlotIds.Num() == SlotCount);
	check(MutableSkeletalMesh->MaterialSlotUVChannelDensities.Num() == SlotCount);

	for (int32 SlotIndex = 0; SlotIndex < SlotCount; ++SlotIndex)
	{
		TSharedPtr<FMutableSkeletalMeshMaterialSlotElement> NewSlot = MakeShareable(new FMutableSkeletalMeshMaterialSlotElement());

		NewSlot->SlotIndex = FText::AsNumber(SlotIndex);

		NewSlot->SlotName = FText::FromName(MutableSkeletalMesh->MaterialSlotNames[SlotIndex]);

		NewSlot->SlotId = FText::AsNumber(MutableSkeletalMesh->MaterialSlotIds[SlotIndex]);

		const UE::Mutable::Private::FMutableMeshUVChannelInfo& SlotDensities = MutableSkeletalMesh->MaterialSlotUVChannelDensities[SlotIndex];

		TArray<FString> DensityStrings;
		DensityStrings.Reserve(TEXSTREAM_MAX_NUM_UVCHANNELS);
		for (float Density : SlotDensities.Densities)
		{
			DensityStrings.Add(FString::SanitizeFloat(Density));
		}

		NewSlot->UVChannelDensities = FText::FromString(FString::Printf(TEXT("%s%s"),
			*FString::Join(DensityStrings, TEXT(", ")),
			SlotDensities.bOverrideDensities ? TEXT(" (override)") : TEXT("")));

		// The material slot can either hold a resolved material or the address the operation that produces it
		// will leave it at. The variant's first alternative (index 0) is the address, the second (index 1) is
		// the resolved material.
		// We discriminate by index to avoid naming the Mutable FMaterial, whose name collides with the engine's global FMaterial.
		// Overlay materials are optional: the address 0 means the slot has none.
		const auto MaterialTypeText = [](const auto& SlotMaterial, const bool bAddressZeroIsNone) -> FText
		{
			if (SlotMaterial.GetIndex() != 0)
			{
				return FText(INVTEXT("Material"));
			}

			const FOperation::ADDRESS Address = SlotMaterial.template Get<FCacheAddress>().At;
			if (bAddressZeroIsNone && Address == 0)
			{
				return FText(INVTEXT("None"));
			}

			FNumberFormattingOptions Options;
			Options.AlwaysSign = false;
			Options.UseGrouping = false;

			return FText::Format(LOCTEXT("MaterialSlotOperationAddress", "OP Address {0}"), FText::AsNumber(Address, &Options));
		};

		NewSlot->MaterialType = MaterialTypeText(MutableSkeletalMesh->MaterialSlotMaterials[SlotIndex], false);
		NewSlot->OverlayMaterialType = MaterialTypeText(MutableSkeletalMesh->MaterialSlotOverlayMaterials[SlotIndex], true);

		MaterialSlots.Add(NewSlot);
	}
}


FText SMutableSkeletalMeshViewer::GetName() const
{
	return MutableSkeletalMesh ? FText::FromName(MutableSkeletalMesh->Name) : FText::GetEmpty();
}


FText SMutableSkeletalMeshViewer::GetLODCount() const
{
	return FText::AsNumber(MutableSkeletalMesh ? MutableSkeletalMesh->LODs.Num() : 0);
}


FText SMutableSkeletalMeshViewer::GetMaterialSlotCount() const
{
	return FText::AsNumber(MutableSkeletalMesh ? MutableSkeletalMesh->MaterialSlotMaterials.Num() : 0);
}


FText SMutableSkeletalMeshViewer::GetFirstLODAvailable() const
{
	return FText::AsNumber(MutableSkeletalMesh ? MutableSkeletalMesh->FirstLODAvailable : 0);
}


FText SMutableSkeletalMeshViewer::GetFirstLODResident() const
{
	return FText::AsNumber(MutableSkeletalMesh ? MutableSkeletalMesh->FirstLODResident : 0);
}


FText SMutableSkeletalMeshViewer::GetMinLOD() const
{
	return FText::AsNumber(MutableSkeletalMesh ? MutableSkeletalMesh->MinLODs.Default : 0);
}


FText SMutableSkeletalMeshViewer::GetMinQualityLevelLOD() const
{
	return FText::AsNumber(MutableSkeletalMesh ? MutableSkeletalMesh->MinQualityLevelLODs.Default : 0);
}


TSharedRef<ITableRow> SMutableSkeletalMeshViewer::OnGenerateLODRow(
	TSharedPtr<FMutableSkeletalMeshLODElement> InLOD, const TSharedRef<STableViewBase>& OwnerTable)
{
	return SNew(SMutableSkeletalMeshLODListRow, OwnerTable, InLOD, SharedThis(this));
}


TSharedRef<ITableRow> SMutableSkeletalMeshViewer::OnGenerateMaterialSlotRow(
	TSharedPtr<FMutableSkeletalMeshMaterialSlotElement> InMaterialSlot, const TSharedRef<STableViewBase>& OwnerTable)
{
	return SNew(SMutableSkeletalMeshMaterialSlotListRow, OwnerTable, InMaterialSlot);
}


TSharedRef<ITableRow> SMutableSkeletalMeshViewer::OnGenerateMeshRow(
	TSharedPtr<FMutableSkeletalMeshMeshElement> InMesh, const TSharedRef<STableViewBase>& OwnerTable)
{
	return SNew(SMutableSkeletalMeshMeshListRow, OwnerTable, InMesh);
}


void SMutableSkeletalMeshViewer::OnMeshSelectionChanged(
	TSharedPtr<FMutableSkeletalMeshMeshElement> InMesh,
	TWeakPtr<SListView<TSharedPtr<FMutableSkeletalMeshMeshElement>>> InSourceList)
{
	// Ignore the selection-changed event caused by us clearing the previously selected list below. Otherwise
	// that "deselected" callback would immediately clobber the selection we are setting up.
	if (bUpdatingMeshSelection)
	{
		return;
	}

	if (InMesh)
	{
		// Only one mesh can be selected across every per LOD list. Selecting a mesh on one list clears the
		// selection on whichever other list was selected before, so its previously selected mesh gets deselected.
		TSharedPtr<SListView<TSharedPtr<FMutableSkeletalMeshMeshElement>>> PreviousListHostingSelection = SelectedMeshListView.Pin();
		if (PreviousListHostingSelection.IsValid() && PreviousListHostingSelection != InSourceList.Pin())
		{
			bUpdatingMeshSelection = true;
			PreviousListHostingSelection->ClearSelection();
			bUpdatingMeshSelection = false;
		}

		SelectedMeshListView = InSourceList;
	}
	else
	{
		// Selection was cleared by the user: no list holds the selection anymore.
		SelectedMeshListView = nullptr;
	}

	if (!MeshViewer)
	{
		return;
	}

	if (InMesh)
	{
		// A mesh got selected: feed it to the previewer
		bMeshSelected = true;
		MeshViewer->SetMesh(InMesh->Mesh);
	}
	else
	{
		// Selection was cleared (deselected): clear the mesh and fall back to the guidance message
		bMeshSelected = false;
		MeshViewer->SetMesh(nullptr);
	}
}


#undef LOCTEXT_NAMESPACE
