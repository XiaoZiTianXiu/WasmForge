// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MuCOE/CustomizableObjectLayout.h"

#include "Engine/StaticMesh.h"
#include "MuCO/CustomizableObjectCompilerTypes.h"
#include "MuCO/CustomizableObjectInstancePrivate.h"
#include "MuCOE/CompilationOptions.h"
#include "MuCOE/CustomizableObjectCompiler.h"
#include "MuCOE/GenerateMutableSource/GenerateMutableSourceLayout.h"
#include "MuCOE/GenerateMutableSource/GenerateMutableSourceMesh.h"
#include "MuCOE/GraphTraversal.h"
#include "MuCOE/MutableUtils.h"
#include "MuCOE/CustomizableObjectEditor.h"
#include "MuCOE/CustomizableObjectGraph.h"
#include "MuCOE/Nodes/CustomizableObjectNodeSkeletalMesh.h"
#include "MuCOE/Nodes/CustomizableObjectNodeMeshInterface.h"
#include "MuCOE/Nodes/CustomizableObjectNodeTable.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(CustomizableObjectLayout)

#define LOCTEXT_NAMESPACE "CustomizableObjectEditor"

UCustomizableObjectLayout::UCustomizableObjectLayout()
{
	// Layout edits must be undoable: the layout editor modifies the layout, not its node
	SetFlags(RF_Transactional);

	GridSize = FIntPoint(4, 4);
	MaxGridSize = FIntPoint(4, 4);

	FCustomizableObjectLayoutBlock Block(FIntPoint(0, 0), FIntPoint(4, 4));
	Blocks.Add(Block);

	PackingStrategy = ECustomizableObjectTextureLayoutPackingStrategy::Resizable;
	BlockReductionMethod = ECustomizableObjectLayoutBlockReductionMethod::Halve;
}


void UCustomizableObjectLayout::SetLayout(int32 LODIndex, int32 MatIndex, int32 UVIndex)
{
	LOD = LODIndex;
	Material = MatIndex;
	UVChannel = UVIndex;
}

UE::Mutable::Private::EAutoBlocksStrategy ConvertAutomaticBlocksStrategy(const ECustomizableObjectLayoutAutomaticBlocksStrategy InAutomaticBlockStrategy)
{
	UE::Mutable::Private::EAutoBlocksStrategy AutoBlockStrategy = UE::Mutable::Private::EAutoBlocksStrategy::Rectangles;

	switch (InAutomaticBlockStrategy)
	{
	case ECustomizableObjectLayoutAutomaticBlocksStrategy::Rectangles:
		AutoBlockStrategy = UE::Mutable::Private::EAutoBlocksStrategy::Rectangles;
		break;

	case ECustomizableObjectLayoutAutomaticBlocksStrategy::UVIslands:
		AutoBlockStrategy = UE::Mutable::Private::EAutoBlocksStrategy::UVIslands;
		break;

	case ECustomizableObjectLayoutAutomaticBlocksStrategy::Ignore:
		AutoBlockStrategy = UE::Mutable::Private::EAutoBlocksStrategy::Ignore;
		break;

	default:
		checkNoEntry();
	}

	return AutoBlockStrategy;
}



UE::Mutable::Private::EPackStrategy ConvertLayoutStrategy(const ECustomizableObjectTextureLayoutPackingStrategy LayoutPackStrategy)
{
	UE::Mutable::Private::EPackStrategy PackStrategy = UE::Mutable::Private::EPackStrategy::Fixed;

	switch (LayoutPackStrategy)
	{
	case ECustomizableObjectTextureLayoutPackingStrategy::Fixed:
		PackStrategy = UE::Mutable::Private::EPackStrategy::Fixed;
		break;

	case ECustomizableObjectTextureLayoutPackingStrategy::Resizable:
		PackStrategy = UE::Mutable::Private::EPackStrategy::Resizeable;
		break;

	case ECustomizableObjectTextureLayoutPackingStrategy::Overlay:
		PackStrategy = UE::Mutable::Private::EPackStrategy::Overlay;
		break;

	default:
		checkNoEntry();
	}

	return PackStrategy;
}


void UCustomizableObjectLayout::SetGridSize(FIntPoint Size)
{
	GridSize = Size;
}


void UCustomizableObjectLayout::ResizeGrid(FIntPoint Size)
{
	ScaleBlocks(Blocks, GridSize, Size);
	GridSize = Size;
}


void UCustomizableObjectLayout::ScaleBlocks(TArray<FCustomizableObjectLayoutBlock>& InOutBlocks, FIntPoint FromGridSize, FIntPoint ToGridSize)
{
	if (FromGridSize == ToGridSize || FromGridSize.X <= 0 || FromGridSize.Y <= 0 || ToGridSize.X <= 0 || ToGridSize.Y <= 0)
	{
		return;
	}

	for (FCustomizableObjectLayoutBlock& Block : InOutBlocks)
	{
		for (int32 Axis = 0; Axis < 2; ++Axis)
		{
			const int64 From = FromGridSize[Axis];
			const int64 To = ToGridSize[Axis];

			// Rounded outwards so the block keeps covering its UVs, and at least one cell
			const int64 Min = FMath::Clamp(FMath::DivideAndRoundDown(int64(Block.Min[Axis]) * To, From), int64(0), To - 1);
			const int64 Max = FMath::Clamp(FMath::DivideAndRoundUp(int64(Block.Max[Axis]) * To, From), Min + 1, To);
			Block.Min[Axis] = static_cast<int32>(Min);
			Block.Max[Axis] = static_cast<int32>(Max);
		}
	}
}


void UCustomizableObjectLayout::SetMaxGridSize(FIntPoint Size)
{
	MaxGridSize = Size;
}


void UCustomizableObjectLayout::SetLayoutName(FString Name)
{
	LayoutName = Name;
}


void UCustomizableObjectLayout::GenerateAutomaticBlocksFromUVs()
{
	// Cleared first, so that none are left if none can be made
	AutomaticBlocks.Empty();

	UCustomizableObjectNode* Node = Cast<UCustomizableObjectNode>(GetOuter());
	TSoftObjectPtr<const UObject> Mesh = GetMesh();

	// Loaded below if needed
	if (!Node || Mesh.IsNull())
	{
		return;
	}

	// The object whose graph holds the node, as GetGraphEditor finds it. None in a macro's graph
	const UCustomizableObjectGraph* Graph = Node->GetCustomizableObjectGraph();
	UCustomizableObject* Object = Graph ? Cast<UCustomizableObject>(Graph->GetOuter()) : nullptr;

	// A chain of parents that loops has no root, which the compilation options are read from
	if (AutomaticBlocksStrategy == ECustomizableObjectLayoutAutomaticBlocksStrategy::Ignore || !Object || !GraphTraversal::GetRootObject(Object))
	{
		return;
	}

	// Create a GenerationContext
	TSharedRef<FCustomizableObjectCompiler> Compiler = MakeShared<FCustomizableObjectCompiler>();

	FCompilationOptions Options = GetCompilationOptions(*Object);

	TSharedPtr<FMutableCompilationContext> CompilationContext = MakeShared<FMutableCompilationContext>(Object, Compiler, Options);
	FMutableGraphGenerationContext GenerationContext(CompilationContext);

	UE::Mutable::Private::Ptr<UE::Mutable::Private::NodeLayout> LayoutNode = CreateMutableLayoutNode(this, false);
	check(LayoutNode);

	if (PackingStrategy == ECustomizableObjectTextureLayoutPackingStrategy::Overlay)
	{
		// Legacy behavior
		if (Blocks.IsEmpty())
		{
			LayoutNode->Blocks.SetNum(1);
			LayoutNode->Blocks[0].Min = { 0,0 };
			LayoutNode->Blocks[0].Size = LayoutNode->Size;
			LayoutNode->Blocks[0].Priority = 0;
			LayoutNode->Blocks[0].bReduceBothAxes = false;
			LayoutNode->Blocks[0].bReduceByTwo = false;
		}
	}
	else // Convert Mesh and generate blocks
	{
		UE::Mutable::Private::TManagedPtr<UE::Mutable::Private::FMesh> MutableMesh;

		if (USkeletalMesh* SkeletalMesh = Cast<USkeletalMesh>(GenerationContext.LoadObject(GetMesh())))
		{
			// We don't need all the data to generate the blocks
			const EMutableMeshConversionFlags ShapeFlags =
				EMutableMeshConversionFlags::IgnoreSkinning |
				EMutableMeshConversionFlags::IgnorePhysics |
				EMutableMeshConversionFlags::IgnoreMorphs |
				EMutableMeshConversionFlags::IgnoreAUD;

			GenerationContext.MeshGenerationFlags.Push(ShapeFlags);

			bool bForceImmediateConversion = true;
			FMutableSourceMeshData Source;
			Source.Mesh = SkeletalMesh;
			MutableMesh = ConvertSkeletalMeshToMutable(Source, GetLOD(), GetMaterial(), GenerationContext, nullptr, bForceImmediateConversion);

			GenerationContext.MeshGenerationFlags.Pop();
		}
		else if (UStaticMesh* StaticMesh = Cast<UStaticMesh>(GenerationContext.LoadObject(GetMesh())))
		{
			MutableMesh = ConvertStaticMeshToMutable(StaticMesh, GetLOD(), GetMaterial(), GenerationContext, nullptr);
		}

		// As compiling does: no blocks if the mesh lacks the layout's UV channel (e.g. reimported with fewer)
		int32 TexCoordsBufferIndex = -1;
		int32 TexCoordsChannelIndex = -1;
		if (MutableMesh)
		{
			MutableMesh->GetVertexBuffers().FindChannel(UE::Mutable::Private::EMeshBufferSemantic::TexCoords, GetUVChannel(), &TexCoordsBufferIndex, &TexCoordsChannelIndex);
		}

		if (TexCoordsBufferIndex >= 0)
		{
			// Generating blocks with the mutable mesh
			if (AutomaticBlocksStrategy == ECustomizableObjectLayoutAutomaticBlocksStrategy::Rectangles)
			{
				LayoutNode->GenerateLayoutBlocks(MutableMesh, GetUVChannel());
			}
			else if (AutomaticBlocksStrategy == ECustomizableObjectLayoutAutomaticBlocksStrategy::UVIslands)
			{
				LayoutNode->GenerateLayoutBlocksFromUVIslands(MutableMesh, GetUVChannel());
			}
			else
			{
				// Unimplemented
				check(false);
			}
		}
	}

	// Generate the editor layout blocks from the mutable layout
	for (int32 i = 0; i < LayoutNode->Blocks.Num(); ++i)
	{
		FIntPoint Min = FIntPoint(LayoutNode->Blocks[i].Min.X, LayoutNode->Blocks[i].Min.Y);
		FIntPoint Size = FIntPoint(LayoutNode->Blocks[i].Size.X, LayoutNode->Blocks[i].Size.Y);

		// Ignore blocks contained inside any block in the initial block set.
		bool bContainedInInitialSet = false;
		for (const FCustomizableObjectLayoutBlock& Block : Blocks)
		{
			FInt32Rect ExistingRect(Block.Min, Block.Max + FIntPoint(1));
			if (ExistingRect.Contains(Min) && ExistingRect.Contains(Min + Size))
			{
				bContainedInInitialSet = true;
				break;
			}
		}
		if (bContainedInInitialSet)
		{
			continue;
		}

		FCustomizableObjectLayoutBlock Block(FIntPoint(Min.X, Min.Y), FIntPoint(Min.X + Size.X, Min.Y + Size.Y));
		Block.bIsAutomatic = true;
		Block.Id = FGuid::NewGuid();

		UE::Mutable::Private::TManagedPtr<UE::Mutable::Private::FImage> Mask = LayoutNode->Blocks[i].Mask;
		if (Mask)
		{
			UTexture2D* UnrealImage = NewObject<UTexture2D>(UTexture2D::StaticClass());

			FMutableModelImageProperties Props;
			Props.Filter = TF_Nearest;
			Props.SRGB = true;
			Props.LODBias = 0;
			ConvertImage(UnrealImage, Mask, Props);
			UnrealImage->NeverStream = true;
			UnrealImage->UpdateResource();

			Block.Mask = UnrealImage;
		}
		AutomaticBlocks.Add(Block);
	}
}


void UCustomizableObjectLayout::ConsolidateAutomaticBlocks()
{
	Blocks.Append(AutomaticBlocks);
	AutomaticBlocks.Empty();
	for (FCustomizableObjectLayoutBlock& Block : Blocks)
	{
		Block.Id = FGuid::NewGuid();
		Block.bIsAutomatic = false;
	}
}


void UCustomizableObjectLayout::GetUVs(TArray<FVector2f>& UVs) const
{
	if (const UObject* Mesh = UE::Mutable::Private::LoadObject(GetMesh()))
	{
		if (const USkeletalMesh* SkeletalMesh = Cast<const USkeletalMesh>(Mesh))
		{
			UVs = GetUV(*SkeletalMesh, LOD, Material, UVChannel);
		}
		else if (const UStaticMesh* StaticMesh = Cast<const UStaticMesh>(Mesh))
		{
			UVs = GetUV(*StaticMesh, LOD, Material, UVChannel);
		}
	}
}


int32 UCustomizableObjectLayout::FindBlock(const FGuid& InId) const
{
	for (int32 Index = 0; Index < Blocks.Num(); ++Index)
	{
		if (Blocks[Index].Id == InId)
		{
			return Index;
		}
	}

	return -1;
}


void UCustomizableObjectLayout::SetIgnoreVertexLayoutWarnings(bool bValue)
{
	bIgnoreUnassignedVertexWarning = bValue;
}


void UCustomizableObjectLayout::SetIgnoreWarningsLOD(int32 LODValue)
{
	FirstLODToIgnore = LODValue;
}


TSoftObjectPtr<UStreamableRenderAsset> UCustomizableObjectLayout::GetMesh() const
{
	if (UObject* Node = GetOuter())
	{
		if (const ICustomizableObjectNodeMeshInterface* TypedNodeSkeletalMesh = Cast<ICustomizableObjectNodeMeshInterface>(Node))
		{
			return TypedNodeSkeletalMesh->GetMesh();
		}
		else if (const UCustomizableObjectNodeTable* TypedNodeTable = Cast<UCustomizableObjectNodeTable>(Node))
		{
			return TypedNodeTable->GetDefaultMeshForLayout(this);
		}
	}

	return nullptr;
}


#undef LOCTEXT_NAMESPACE
