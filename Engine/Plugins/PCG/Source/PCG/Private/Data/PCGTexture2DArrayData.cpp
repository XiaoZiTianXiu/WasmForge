// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Data/PCGTexture2DArrayData.h"

#include "PCGContext.h"
#include "PCGData.h"
#include "PCGDataLog.h"
#include "PCGModule.h"
#include "PCGTextureReadback.h"
#include "Data/PCGBasePointData.h"
#include "Data/PCGPointArrayData.h"
#include "Data/PCGPointData.h"
#include "Helpers/PCGHelpers.h"
#include "Metadata/PCGMetadata.h"
#include "Metadata/PCGMetadataAttributeTpl.h"

#include "RHIStaticStates.h"
#include "TextureResource.h"
#include "Engine/Texture.h"
#include "Misc/StringBuilder.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(PCGTexture2DArrayData)

PCG_DEFINE_TYPE_INFO(FPCGDataTypeInfoTexture2DArray, UPCGTexture2DArrayData)

namespace PCGTexture2DArrayData
{
	constexpr FLazyName ArraySliceAttributeName(TEXT("ArraySlice"));
}

void UPCGTexture2DArrayData::AddToCrc(FArchiveCrc32& Ar, bool bFullDataCrc) const
{
	Super::AddToCrc(Ar, bFullDataCrc);

	// This data does not have a bespoke CRC implementation so just use a global unique data CRC.
	AddUIDToCrc(Ar);
}

#if !NO_LOGGING
bool UPCGTexture2DArrayData::GetDescriptionString(const FPCGDescriptionParams& Params, FString* OutDescription) const
{
	check(IsInGameThread());

	if (Params.bDeepDescription)
	{
		const_cast<UPCGTexture2DArrayData*>(this)->RequestCPUReadback();
	}

	const bool bReady = !Params.bDeepDescription || IsReadbackComplete();

	if (!OutDescription)
	{
		return bReady;
	}

	const FIntPoint Res = GetResolution();
	const uint16 NumSlices = GetArraySize();

	// Resolve the underlying source so we can spot empty/placeholder arrays (e.g. /MeshPartition/Textures/Void2DArray).
	FString SourceName;
	if (ResourceType == EPCGTextureResourceType::TextureObject)
	{
		const UTexture* Tex = Texture.Get();
		SourceName = Tex ? Tex->GetPathName() : TEXT("<null texture (stale/unresident)>");
	}
	else
	{
		SourceName = TextureHandle.IsValid() ? TEXT("<exported render target>") : TEXT("<null render target handle>");
	}

	TStringBuilder<2048> Description;
	Description.Appendf(TEXT("%s (Type: %s)  (Resolution: %dx%d, Slices: %u, Mips: %u, Format: %s, Resource: %s, RHI: %s, Source: %s)"),
		*GetName(),
		*GetClass()->GetName(),
		Res.X, Res.Y,
		static_cast<uint32>(NumSlices),
		static_cast<uint32>(GetNumMips()),
		GetPixelFormatString(GetFormat()),
		(ResourceType == EPCGTextureResourceType::TextureObject ? TEXT("TextureObject") : TEXT("ExportedTexture")),
		GetRHI().IsValid() ? TEXT("valid") : TEXT("NULL (not resident)"),
		*SourceName);

	// Arrays are spatial data and may carry metadata - include the standard domain description (mirrors PCGTextureData.cpp).
	Description.Append(PCGDataLog::BuildMetadataDomainsDescription(*this, Params));

	if (!Params.bDeepDescription)
	{
		*OutDescription = Description.ToString();
		return true;
	}

	const int32 Width = Res.X;
	const int32 Height = Res.Y;
	const int32 SliceCount = FMath::Max<int32>(0, NumSlices);
	const bool bHaveCPUData = Width > 0 && Height > 0 && SliceCount > 0 && IsReadbackComplete() && ColorData.Num() >= Width * Height * SliceCount;
	if (!bHaveCPUData)
	{
		if (!IsReadbackComplete())
		{
			Description.Append(TEXT("\n  (CPU readback pending - per-slice thumbnails will be logged once the array has been read back)"));
			*OutDescription = Description.ToString();
			return false; // Not ready - poll again.
		}

		// Readback concluded but produced no usable CPU data: this is final, do not poll.
		Description.Append(TEXT("\n  (no CPU pixel data available - thumbnails unavailable)"));
		*OutDescription = Description.ToString();
		return true;
	}

	constexpr int32 ThumbnailCols = 16;
	constexpr int32 ThumbnailRows = 16;

	// Single-channel formats store a scalar value; use it directly. Multi-channel uses Rec.601 luma. Non-UNORM (float) arrays
	// also get a min/max-normalized view. (Slice-major ColorData is nearest-sampled - fine for a coarse thumbnail.)
	const bool bSingleChannel = GPixelFormats[GetFormat()].NumComponents == 1;
	const bool bShowNormalized = IsFloatFormat(GetFormat());

	// Cap the number of rendered slices so a large array does not flood the log. MaxElementCount doubles as the slice cap.
	const int32 MaxSlicesToShow = FMath::Min<int32>(SliceCount, static_cast<int32>(FMath::Max<uint32>(1u, Params.MaxElementCount)));

	Description.Appendf(TEXT("\n  %dx%d thumbnails:"), ThumbnailCols, ThumbnailRows);

	TArray<float> Luminances;
	Luminances.SetNumUninitialized(ThumbnailCols * ThumbnailRows);
	for (int32 Slice = 0; Slice < MaxSlicesToShow; ++Slice)
	{
		const int32 SliceOffset = Slice * Width * Height;
		for (int32 Row = 0; Row < ThumbnailRows; ++Row)
		{
			const double V = (static_cast<double>(Row) + 0.5) / ThumbnailRows;
			const int32 Y = FMath::Clamp(static_cast<int32>(V * Height), 0, Height - 1);
			for (int32 Col = 0; Col < ThumbnailCols; ++Col)
			{
				const double U = (static_cast<double>(Col) + 0.5) / ThumbnailCols;
				const int32 X = FMath::Clamp(static_cast<int32>(U * Width), 0, Width - 1);

				const FLinearColor& Texel = ColorData[SliceOffset + Y * Width + X];
				Luminances[Row * ThumbnailCols + Col] = bSingleChannel ? static_cast<float>(Texel.R) : static_cast<float>(Texel.R * 0.299 + Texel.G * 0.587 + Texel.B * 0.114);
			}
		}

		Description.Append(TEXT("\n"));
		Description.Append(PCGDataLog::RenderTextureThumbnail(Luminances, ThumbnailCols, ThumbnailRows, bShowNormalized, FString::Printf(TEXT("Slice %d"), Slice), TEXT("    ")));
	}

	if (MaxSlicesToShow < SliceCount)
	{
		Description.Appendf(TEXT("\n  ... %d more slice(s) not shown (pcg.GraphExecution.LogOutputDataMaxElements=%u)"), SliceCount - MaxSlicesToShow, Params.MaxElementCount);
	}

	*OutDescription = Description.ToString();

	return true;
}
#endif // !NO_LOGGING

UPCGSpatialData* UPCGTexture2DArrayData::CopyInternal(FPCGContext* Context) const
{
	UPCGTexture2DArrayData* NewData = FPCGContext::NewObject_AnyThread<UPCGTexture2DArrayData>(Context);

	CopyTexture2DArrayData(NewData);

	return NewData;
}

const UPCGPointData* UPCGTexture2DArrayData::CreatePointData(FPCGContext* InContext) const
{
	return CastChecked<UPCGPointData>(CreateBasePointData(InContext, UPCGPointData::StaticClass()));
}

const UPCGPointArrayData* UPCGTexture2DArrayData::CreatePointArrayData(FPCGContext* InContext, const FBox& InBounds) const
{
	return CastChecked<UPCGPointArrayData>(CreateBasePointData(InContext, UPCGPointArrayData::StaticClass()));
}

bool UPCGTexture2DArrayData::Initialize(UTexture* InTexture, const FPCGTexture2DArrayDataInitParams& InParams)
{
	Texture = InTexture;
	ResourceType = EPCGTextureResourceType::TextureObject;

	return InitializeInternal(InParams);
}

bool UPCGTexture2DArrayData::Initialize(TRefCountPtr<IPooledRenderTarget> InExportedTextureHandle, const FPCGTexture2DArrayDataInitParams& InParams)
{
	TextureHandle = InExportedTextureHandle;
	ResourceType = EPCGTextureResourceType::ExportedTexture;

	return InitializeInternal(InParams);
}

bool UPCGTexture2DArrayData::RequestCPUReadback()
{
	TRACE_CPUPROFILER_EVENT_SCOPE(UPCGTexture2DArrayData::RequestCPUReadback);
	check(IsInGameThread());

	if (IsReadbackComplete())
	{
		return true;
	}

	if (bReadbackInitiated)
	{
		return bIsReadbackComplete;
	}

	// For asset-backed arrays, ensure the GPU resource exists and has finished streaming before dispatching.
	if (ResourceType == EPCGTextureResourceType::TextureObject)
	{
		if (!Texture.IsValid())
		{
			// Nothing to read back. Mark complete so we don't retry forever.
			// [READBACK] Diagnostic: log this otherwise-silent complete-with-empty path so a blank/absent thumbnail here is explained.
			UE_LOGF(LogPCG, Warning, "[READBACK] PCGTexture2DArrayData '%ls': source texture handle is invalid (TextureObject) - marking readback complete with no CPU data.", *GetName());
			bIsReadbackComplete = true;
			return true;
		}

		if (!Texture->GetResource())
		{
			Texture->UpdateResource();
		}

		if (Texture->HasPendingInitOrStreaming())
		{
			return false;
		}
	}

	const FTextureRHIRef TextureRHI = GetRHI();
	if (!TextureRHI)
	{
		UE_LOGF(LogPCG, Error, "PCGTexture2DArrayData failed to acquire texture resource for readback.");
		bIsReadbackComplete = true;
		return true;
	}

	const FIntVector TextureSize = TextureRHI->GetDesc().GetSize();
	const int32 SliceCount = FMath::Max<int32>(1, ArraySize);

	FPCGTextureReadbackDispatchParams Params;
	Params.SourceTexture = TextureRHI;
	// Point sampler for a 1:1 copy of the texels. Any filtering happens later on the CPU.
	Params.SourceSampler = TStaticSamplerState<SF_Point, AM_Clamp, AM_Clamp, AM_Clamp>::GetRHI();
	Params.SourceDimensions = FIntPoint(TextureSize.X, TextureSize.Y);
	Params.SourceTextureIndex = 0;
	Params.NumSlices = SliceCount;

	// Float (non-UNORM) source formats carry values outside [0,1]. A PF_B8G8R8A8 staging texture would clamp them and destroy the real range, so read float formats back to a full-precision float staging texture and copy FLinearColor through
	// unchanged. UNORM formats keep the cheaper 8-bit path. (Matches UPCGTextureData::DispatchReadbackFromGPU.)
	const bool bFloatReadback = IsFloatFormat(GetFormat());
	Params.OutputFormat = bFloatReadback ? PF_A32B32G32R32F : PF_B8G8R8A8;

	TWeakObjectPtr<UPCGTexture2DArrayData> ThisWeakPtr(this);
	const FIntPoint SliceDimensions(TextureSize.X, TextureSize.Y);
	const FString ResourceName = TextureRHI->GetName().ToString();

	FPCGTextureReadbackInterface::Dispatch(Params, [ThisWeakPtr, SliceDimensions, SliceCount, ResourceName, bFloatReadback](void* OutBuffer, int32 ReadbackWidth, int32 ReadbackHeight)
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(UPCGTexture2DArrayData::RequestCPUReadback::DispatchCallback);

		UPCGTexture2DArrayData* This = ThisWeakPtr.Get();
		if (!This)
		{
			return;
		}

		const int32 Width = SliceDimensions.X;
		const int32 Height = SliceDimensions.Y;

		// ReadbackWidth is the row pitch in pixels and may be padded by GPU alignment (e.g. D3D12 256-byte rows), so use it only as a row stride.
		// Slices are atlased into a Cols x Rows grid; slice S occupies cell (S % Cols, S / Cols).
		const FIntPoint AtlasGrid = FPCGTextureReadbackInterface::GetAtlasGridDimensions(SliceCount);
		const int32 Cols = AtlasGrid.X;
		const int32 Rows = AtlasGrid.Y;
		if (ReadbackWidth < Cols * Width || ReadbackHeight < Rows * Height)
		{
			UE_LOGF(LogPCG, Error,
				"PCGTexture2DArrayData readback has smaller dimensions than the source for '%ls'. Expected at least (%d, %d), received (%d, %d).",
				*ResourceName, Cols * Width, Rows * Height, ReadbackWidth, ReadbackHeight);
			This->bIsReadbackComplete = true;
			return;
		}

		if (OutBuffer)
		{
			// Float readback already produced FLinearColor texels (full range preserved); the 8-bit path produces FColor that we
			// reinterpret into linear. Row stride is ReadbackWidth (may be padded for GPU alignment) for either format.
			const FColor* FormattedImageData = bFloatReadback ? nullptr : reinterpret_cast<const FColor*>(OutBuffer);
			const FLinearColor* FloatImageData = bFloatReadback ? reinterpret_cast<const FLinearColor*>(OutBuffer) : nullptr;

			// Slice-major layout: ColorData[Slice * Width * Height + Y * Width + X].
			This->ColorData.SetNum(Width * Height * SliceCount);

			for (int32 Slice = 0; Slice < SliceCount; ++Slice)
			{
				const int32 CellOriginX = (Slice % Cols) * Width;
				const int32 CellOriginY = (Slice / Cols) * Height;
				const int32 DestSliceOffset = Slice * Width * Height;

				for (int32 TexelY = 0; TexelY < Height; ++TexelY)
				{
					for (int32 TexelX = 0; TexelX < Width; ++TexelX)
					{
						const int32 ReadbackTexelIndex = (CellOriginY + TexelY) * ReadbackWidth + (CellOriginX + TexelX);
						const int32 DestIndex = DestSliceOffset + TexelY * Width + TexelX;
						This->ColorData[DestIndex] = bFloatReadback ? FloatImageData[ReadbackTexelIndex] : FormattedImageData[ReadbackTexelIndex].ReinterpretAsLinear();
					}
				}
			}
		}
		else
		{
			UE_LOGF(LogPCG, Error, "PCGTexture2DArrayData unable to get readback results from '%ls'.", *ResourceName);
		}

		This->bIsReadbackComplete = true;
	});

	bReadbackInitiated = true;

	// Not complete yet. Poll until the async readback callback fires.
	return false;
}

FTextureRHIRef UPCGTexture2DArrayData::GetRHI() const
{
	if (ResourceType == EPCGTextureResourceType::TextureObject)
	{
		FTextureResource* Resource = Texture.IsValid() ? Texture->GetResource() : nullptr;
		return Resource ? Resource->GetTextureRHI() : nullptr;
	}
	else
	{
		return TextureHandle ? TextureHandle->GetRHI() : nullptr;
	}
}

bool UPCGTexture2DArrayData::InitializeInternal(const FPCGTexture2DArrayDataInitParams& InParams)
{
	if (ensure(GetRHI()))
	{
		const FRHITextureDesc& Desc = GetRHI()->GetDesc();
		Resolution = Desc.Extent;
		ArraySize = Desc.ArraySize;
		NumMips = Desc.NumMips;
		Format = Desc.Format;
	}

	Transform = InParams.Transform;
	Filter = InParams.Filter;

	Bounds = FBox(EForceInit::ForceInit);
	Bounds += FVector(-1.0f, -1.0f, 0.0f);
	Bounds += FVector(1.0f, 1.0f, 0.0f);
	Bounds = Bounds.TransformBy(Transform);

	return true;
}

const UPCGBasePointData* UPCGTexture2DArrayData::CreateBasePointData(FPCGContext* InContext, TSubclassOf<UPCGBasePointData> InPointDataClass) const
{
	TRACE_CPUPROFILER_EVENT_SCOPE(UPCGTexture2DArrayData::CreatePointData);

	UPCGBasePointData* Data = FPCGContext::NewObject_AnyThread<UPCGBasePointData>(InContext, GetTransientPackage(), InPointDataClass);
	Data->InitializeFromData(this);

	const int32 Width = Resolution.X;
	const int32 Height = Resolution.Y;
	const int32 SliceCount = FMath::Max<int32>(0, ArraySize);

	if (Width <= 0 || Height <= 0 || SliceCount <= 0)
	{
		UE_LOGF(LogPCG, Error, "PCGTexture2DArrayData has invalid dimensions (%dx%d, %d slices) - returning empty point data.", Width, Height, SliceCount);
		return Data;
	}

	// One point per texel per slice needs the pixels on the CPU. The caller (IPCGElement) drives RequestCPUReadback on the game
	// thread before reaching here; if it has not landed (or failed) there is nothing to sample, so return empty.
	if (ColorData.Num() < Width * Height * SliceCount)
	{
		UE_LOGF(LogPCG, Error, "PCGTexture2DArrayData was not read back to CPU (have %d of %d texels) - returning empty point data.", ColorData.Num(), Width * Height * SliceCount);
		return Data;
	}

	const int32 PointCount = Width * Height * SliceCount;

	Data->SetNumPoints(PointCount, /*bInitializeValues=*/false);
	Data->AllocateProperties(EPCGPointNativeProperties::Transform | EPCGPointNativeProperties::Seed | EPCGPointNativeProperties::Density | EPCGPointNativeProperties::Color | EPCGPointNativeProperties::MetadataEntry);

	// Constant per-texel extents: the local surface spans [-1,1], so physical size is 2*Scale and a texel half-extent is Scale/Count.
	const FVector Scale = Transform.GetScale3D();
	Data->SetExtents(FVector(Scale.X / Width, Scale.Y / Height, 1.0));

	// Per-point "Slice" attribute (Elements domain) records which array slice each point came from. The value is constant per
	// slice, so all points in a slice share one metadata entry - keeping the metadata tiny regardless of the (large) point count.
	UPCGMetadata* OutMetadata = Data->MutableMetadata();
	FPCGMetadataAttribute<int32>* SliceAttribute = OutMetadata ? OutMetadata->FindOrCreateAttribute<int32>(PCGTexture2DArrayData::ArraySliceAttributeName, 0, /*bAllowsInterpolation=*/false) : nullptr;

	TArray<PCGMetadataEntryKey> SliceEntryKeys;
	SliceEntryKeys.Init(PCGInvalidEntryKey, SliceCount);
	if (SliceAttribute)
	{
		for (int32 Slice = 0; Slice < SliceCount; ++Slice)
		{
			OutMetadata->InitializeOnSet(SliceEntryKeys[Slice]);
			SliceAttribute->SetValue(SliceEntryKeys[Slice], Slice);
		}
	}

	FPCGPointValueRanges OutRanges(Data, /*bAllocate=*/false);

	// All slices occupy the same XY plane (local Z = 0); the Slice attribute distinguishes them. ColorData is slice-major.
	for (int32 Slice = 0; Slice < SliceCount; ++Slice)
	{
		const int32 SliceOffset = Slice * Width * Height;
		const PCGMetadataEntryKey SliceEntryKey = SliceEntryKeys.IsValidIndex(Slice) ? SliceEntryKeys[Slice] : PCGInvalidEntryKey;

		for (int32 Y = 0; Y < Height; ++Y)
		{
			for (int32 X = 0; X < Width; ++X)
			{
				const int32 WriteIndex = SliceOffset + Y * Width + X;

				// Texel center in the data's [-1,1] local surface, transformed to world.
				const FVector2D LocalCoordinate((2.0 * X + 1.0) / Width - 1.0, (2.0 * Y + 1.0) / Height - 1.0);
				const FVector LocalPosition(LocalCoordinate, 0.0);

				FPCGPoint OutPoint(FTransform(Transform.TransformPosition(LocalPosition)), /*Density=*/1.0f, PCGHelpers::ComputeSeed(X, Y, Slice));
				OutPoint.Color = ColorData[WriteIndex];
				OutPoint.MetadataEntry = SliceEntryKey;

				OutRanges.SetFromPoint(WriteIndex, OutPoint);
			}
		}
	}

	return Data;
}

void UPCGTexture2DArrayData::CopyTexture2DArrayData(UPCGTexture2DArrayData* NewTextureData) const
{
	// Copies Format, NumMips, Filter, TextureHandle, Bounds, ColorData and resets readback state.
	CopyTexture2DBaseData(NewTextureData);

	NewTextureData->Texture = Texture;
	NewTextureData->ResourceType = ResourceType;
	NewTextureData->Resolution = Resolution;
	NewTextureData->ArraySize = ArraySize;
}
