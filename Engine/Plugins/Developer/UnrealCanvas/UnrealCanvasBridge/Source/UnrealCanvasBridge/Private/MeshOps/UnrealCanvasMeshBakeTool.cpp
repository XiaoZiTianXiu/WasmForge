// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MeshOps/UnrealCanvasMeshBakeTool.h"

#include "Async/Async.h"
#include "Dom/JsonObject.h"
#include "DynamicMesh/DynamicMesh3.h"
#include "DynamicMesh/DynamicMeshAttributeSet.h"
#include "Engine/Texture2D.h"
#include "GeometryScript/GeometryScriptTypes.h"
#include "GeometryScript/MeshBakeFunctions.h"
#include "GeometryScript/MeshNormalsFunctions.h"
#include "ImageCore.h"
#include "ImageUtils.h"
#include "JsonDomBuilder.h"
#include "MaterialDomain.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceConstant.h"
#include "UnrealCanvasBridgeJsonHelpers.h"
#include "UnrealCanvasGltfExport.h"
#include "MeshOps/UnrealCanvasMeshIO.h"
#include "MeshOps/UnrealCanvasMeshSidecar.h"
#include "Misc/Paths.h"
#include "ModelContextProtocolToolResults.h"
#include "UDynamicMesh.h"
#include "UObject/GCObject.h"
#include "UObject/Package.h"
#include "VectorUtil.h"

using UE::ModelContextProtocol::MakeErrorResult;
using UE::ModelContextProtocol::MakeTextResult;

namespace UE::UnrealCanvasBridge::MeshOps
{
namespace
{
	/** The glTF maps transferred from the source's material, by the texture
	 *  parameter Interchange's glTF materials (and the glTF exporter) use. */
	struct FTransferMap
	{
		const TCHAR* Key;
		const TCHAR* Param;
		/** Data rather than color: glTF reads it as linear. */
		bool bLinear;
	};
	const FTransferMap GTransferMaps[] = {
		{ TEXT("baseColor"), TEXT("BaseColorTexture"), false },
		{ TEXT("metallicRoughness"), TEXT("MetallicRoughnessTexture"), true },
		{ TEXT("occlusion"), TEXT("OcclusionTexture"), true },
		{ TEXT("emissive"), TEXT("EmissiveTexture"), false },
	};
	const TCHAR* NormalParam = TEXT("NormalTexture");
	const TCHAR* OcclusionParam = TEXT("OcclusionTexture");

	constexpr int32 MaxResolution = 4096;
	constexpr int32 MaxSamples = 16;

	EGeometryScriptBakeResolution ToResolution(int32 Pixels)
	{
		if (Pixels <= 256) { return EGeometryScriptBakeResolution::Resolution256; }
		if (Pixels <= 512) { return EGeometryScriptBakeResolution::Resolution512; }
		if (Pixels <= 1024) { return EGeometryScriptBakeResolution::Resolution1024; }
		if (Pixels <= 2048) { return EGeometryScriptBakeResolution::Resolution2048; }
		return EGeometryScriptBakeResolution::Resolution4096;
	}

	EGeometryScriptBakeSamplesPerPixel ToSamples(int32 Samples)
	{
		if (Samples <= 1) { return EGeometryScriptBakeSamplesPerPixel::Sample1; }
		if (Samples <= 4) { return EGeometryScriptBakeSamplesPerPixel::Sample4; }
		return EGeometryScriptBakeSamplesPerPixel::Sample16;
	}

	/** One BakeTexture call: its bake types, and per type the map's result key and the material parameter it fills. */
	struct FBakeCall
	{
		TArray<FGeometryScriptBakeTypeOptions> Types;
		TArray<FString> Keys;
		TArray<FString> Params;
		/** A transfer of one source texture; any error from it fails the bake. */
		bool bTransfer = false;
	};

	/** The error messages Debug received from index From on, space-separated. */
	FString DebugErrors(const UGeometryScriptDebug* Debug, int32 From)
	{
		TArray<FString> Lines;
		for (int32 I = From; I < Debug->Messages.Num(); ++I)
		{
			if (Debug->Messages[I].MessageType == EGeometryScriptDebugMessageType::ErrorMessage)
			{
				Lines.Add(Debug->Messages[I].Message.ToString());
			}
		}
		return FString::Join(Lines, TEXT(" "));
	}

	/** Whether the transferred map with this result key holds linear data. */
	bool IsLinearTransfer(const FString& Key)
	{
		for (const FTransferMap& Map : GTransferMaps)
		{
			if (Key == Map.Key)
			{
				return Map.bLinear;
			}
		}
		return false;
	}

	/**
	 * Gives every corner whose tangent or bitangent is zero, NaN or unset a frame
	 * perpendicular to its normal. MikkTSpace leaves zero tangents on triangles
	 * with no UV area (remeshed slivers, charts the unwrap collapses), and
	 * BakeTexture rejects the whole mesh for a single one. Those triangles cover
	 * no texels, so the frame they get does not show. Returns the corners changed.
	 */
	int32 RepairTangents(UDynamicMesh* Mesh)
	{
		using namespace UE::Geometry;
		int32 Repaired = 0;
		Mesh->EditMesh([&Repaired](FDynamicMesh3& M)
		{
			FDynamicMeshAttributeSet* Attributes = M.Attributes();
			if (!Attributes || !Attributes->HasTangentSpace())
			{
				return;
			}
			const FDynamicMeshNormalOverlay* Normals = Attributes->PrimaryNormals();
			FDynamicMeshNormalOverlay* Tangents = Attributes->PrimaryTangents();
			FDynamicMeshNormalOverlay* Bitangents = Attributes->PrimaryBiTangents();
			auto Bad = [](const FVector3f& V) { return V.IsNearlyZero() || V.ContainsNaN(); };
			auto Frame = [&](int32 Tid, int32 Corner, FVector3f& OutT, FVector3f& OutB)
			{
				FVector3f N = FVector3f(M.GetTriNormal(Tid));
				if (Normals && Normals->IsSetTriangle(Tid))
				{
					Normals->GetTriElement(Tid, Corner, N);
				}
				N = Bad(N) ? FVector3f::UnitZ() : N.GetSafeNormal();
				VectorUtil::MakePerpVectors(N, OutT, OutB);
			};
			for (const int32 Tid : M.TriangleIndicesItr())
			{
				if (!Tangents->IsSetTriangle(Tid) || !Bitangents->IsSetTriangle(Tid))
				{
					FIndex3i TE, BE;
					for (int32 Corner = 0; Corner < 3; ++Corner)
					{
						FVector3f T, B;
						Frame(Tid, Corner, T, B);
						TE[Corner] = Tangents->AppendElement(T);
						BE[Corner] = Bitangents->AppendElement(B);
					}
					Tangents->SetTriangle(Tid, TE);
					Bitangents->SetTriangle(Tid, BE);
					Repaired += 3;
					continue;
				}
				const FIndex3i TE = Tangents->GetTriangle(Tid);
				const FIndex3i BE = Bitangents->GetTriangle(Tid);
				for (int32 Corner = 0; Corner < 3; ++Corner)
				{
					if (Bad(Tangents->GetElement(TE[Corner])) || Bad(Bitangents->GetElement(BE[Corner])))
					{
						FVector3f T, B;
						Frame(Tid, Corner, T, B);
						Tangents->SetElement(TE[Corner], T);
						Bitangents->SetElement(BE[Corner], B);
						++Repaired;
					}
				}
			}
		}, EDynamicMeshChangeType::AttributeEdit, EDynamicMeshAttributeChangeFlags::Unknown, /*bDeferChangeNotifications*/ false);
		return Repaired;
	}

	/** A texture set on this material itself (not inherited defaults), and the UV channel it reads. */
	UTexture2D* OwnTexture(const UMaterialInterface* Material, const TCHAR* Param, int32& OutUVChannel)
	{
		UTexture* Texture = nullptr;
		if (!Material || !Material->GetTextureParameterValue(FHashedMaterialParameterInfo(FName(Param)), Texture, /*bOveriddenOnly*/ true))
		{
			return nullptr;
		}
		float UV = 0.f;
		if (Material->GetScalarParameterValue(FHashedMaterialParameterInfo(FName(FString(Param) + TEXT("_TexCoord"))), UV))
		{
			OutUVChannel = FMath::RoundToInt(UV);
		}
		return Cast<UTexture2D>(Texture);
	}

	/**
	 * One BakeMeshTextures call:
	 *   game thread   load the target and the source (FMeshLoad, in parallel)
	 *   game thread   bake (GeometryScript BakeTexture), build the material
	 *   game thread   write the textured .glb (WriteMeshOutput)
	 *   worker        write one .png per map
	 */
	class FBakeJob : public TSharedFromThis<FBakeJob>, public FGCObject
	{
	public:
		FString TargetPath;
		FString TargetHash;
		FString SourcePath;
		FString SourceHash;
		FString OutBase;
		int32 Resolution = 2048;
		int32 UVChannel = 0;
		int32 Samples = 4;
		double ProjectionDistance = 0.0;
		bool bAmbientOcclusion = false;
		IModelContextProtocolTool::FResultCallback OnComplete;

		void Start()
		{
			check(IsInGameThread());
			StartSeconds = FPlatformTime::Seconds();
			PruneOldOutputs();
			PruneSidecarStore();
			Debug = NewObject<UGeometryScriptDebug>(GetTransientPackage(), NAME_None, RF_Transient);

			Target = MakeShared<FMeshLoad>(TargetPath, TargetHash);
			Source = MakeShared<FMeshLoad>(SourcePath, SourceHash);
			auto OnLoaded = [Self = AsShared()](const FString& Error)
			{
				if (!Error.IsEmpty())
				{
					Self->Fail(Error);
				}
				else if (++Self->Loaded == 2)
				{
					Self->Bake();
				}
			};
			Target->Start(OnLoaded);
			Source->Start(OnLoaded);
		}

		virtual void AddReferencedObjects(FReferenceCollector& Collector) override
		{
			Collector.AddReferencedObject(Debug);
			Collector.AddReferencedObject(Material);
			Collector.AddReferencedObjects(Baked);
		}

		virtual FString GetReferencerName() const override
		{
			return TEXT("FBakeJob");
		}

	private:
		/** Game thread, outside any ticker (delivered by FMeshLoad). */
		void Bake()
		{
			if (bFinished)
			{
				return;
			}
			ResolveMs = MsSince(StartSeconds);

			UDynamicMesh* TargetMesh = Target->Mesh;
			bool bHasUVs = false;
			TargetMesh->ProcessMesh([this, &bHasUVs](const UE::Geometry::FDynamicMesh3& M)
			{
				bHasUVs = M.HasAttributes() && M.Attributes()->NumUVLayers() > UVChannel;
				Triangles = M.TriangleCount();
			});
			if (!bHasUVs)
			{
				Fail(FString::Printf(TEXT("The mesh has no UV channel %d to bake into. Run UV Unwrap on it first."), UVChannel));
				return;
			}
			EnsureNormals(TargetMesh);
			// Tangents from the channel baked into: the normal map is written in
			// this frame, and the static mesh build gives the .glb the same
			// MikkTSpace tangents. Tangents the mesh came with follow its old UVs
			// once UV Unwrap has run, and some meshes have none.
			FGeometryScriptTangentsOptions TangentOptions;
			TangentOptions.Type = EGeometryScriptTangentTypes::StandardMikkT;
			TangentOptions.UVLayer = UVChannel;
			const int32 TangentMessages = Debug->Messages.Num();
			UGeometryScriptLibrary_MeshNormalsFunctions::ComputeTangents(TargetMesh, TangentOptions, Debug);
			const FString TangentErrors = DebugErrors(Debug, TangentMessages);
			if (!TangentErrors.IsEmpty())
			{
				Fail(TEXT("Could not compute the mesh's tangents. ") + TangentErrors);
				return;
			}
			RepairTangents(TargetMesh);

			// What to bake: every glTF map the source's materials set, transferred
			// per material slot, then a tangent-space normal map of the source surface.
			// Each transfer is its own BakeTexture call: within one call GeometryScript
			// reads the source image of the first texture bake only and reuses it for
			// the others.
			const TArray<TObjectPtr<UMaterialInterface>>& SourceMaterials = Source->Materials;
			TArray<FBakeCall> Calls;
			for (const FTransferMap& Map : GTransferMaps)
			{
				TArray<UTexture2D*> PerSlot;
				int32 SourceUV = 0;
				bool bAny = false;
				for (const TObjectPtr<UMaterialInterface>& Mat : SourceMaterials)
				{
					int32 SlotUV = 0;
					UTexture2D* Texture = OwnTexture(Mat, Map.Param, SlotUV);
					if (Texture && !bAny)
					{
						SourceUV = SlotUV;
					}
					bAny |= Texture != nullptr;
					PerSlot.Add(Texture);
				}
				if (!bAny)
				{
					continue;
				}
				FBakeCall& Transfer = Calls.AddDefaulted_GetRef();
				Transfer.Types.Add(PerSlot.Num() == 1
					? UGeometryScriptLibrary_MeshBakeFunctions::MakeBakeTypeTexture(PerSlot[0], SourceUV)
					: UGeometryScriptLibrary_MeshBakeFunctions::MakeBakeTypeMultiTexture(PerSlot, SourceUV));
				Transfer.Keys.Add(Map.Key);
				Transfer.Params.Add(Map.Param);
				Transfer.bTransfer = true;
			}
			if (SourceMaterials.Num() > 1)
			{
				BakeWarnings.Add(FString::Printf(TEXT("The source has %d materials. The maps carry each one's textures, but the "
					"output keeps only the first material's color and strength values, so parts from the others may look off."),
					SourceMaterials.Num()));
			}

			FGeometryScriptBakeSourceMeshOptions SourceOptions;
			if (SourceMaterials.Num() == 1)
			{
				int32 NormalUV = 0;
				if (UTexture2D* SourceNormal = OwnTexture(SourceMaterials[0], NormalParam, NormalUV))
				{
					SourceOptions.SourceNormalMap = SourceNormal;
					// The source's own tangents read its normal map; patch only the corners the bake would reject.
					RepairTangents(Source->Mesh);
					SourceOptions.SourceNormalUVLayer = NormalUV;
					SourceOptions.SourceNormalSpace = EGeometryScriptBakeNormalSpace::Tangent;
				}
			}
			FBakeCall& Geometric = Calls.AddDefaulted_GetRef();
			Geometric.Types.Add(UGeometryScriptLibrary_MeshBakeFunctions::MakeBakeTypeTangentNormal());
			Geometric.Keys.Add(TEXT("normal"));
			Geometric.Params.Add(NormalParam);
			if (bAmbientOcclusion)
			{
				Geometric.Types.Add(UGeometryScriptLibrary_MeshBakeFunctions::MakeBakeTypeAmbientOcclusion());
				Geometric.Keys.Add(TEXT("ambientOcclusion"));
				// Feeds the material's occlusion slot only when no occlusion map was transferred (set below).
				Geometric.Params.Add(FString());
			}

			FGeometryScriptBakeTextureOptions BakeOptions;
			BakeOptions.Resolution = ToResolution(Resolution);
			BakeOptions.SamplesPerPixel = ToSamples(Samples);
			BakeOptions.BitDepth = EGeometryScriptBakeBitDepth::ChannelBits8;
			// Fill well past each chart's edge. Viewers sample smaller mips at a
			// distance, and with the default 4 px the empty background bleeds in
			// as dark seams; 1/16 of the size keeps 1/16-size mips clean.
			BakeOptions.GutterSize = FMath::Max(4, (1 << (int32(BakeOptions.Resolution) + 4)) / 16);
			if (ProjectionDistance > 0.0)
			{
				BakeOptions.ProjectionDistance = float(ProjectionDistance);
			}
			else
			{
				// How far to look for the source surface. The target was derived
				// from the source, so it stays close; 1% of the source's size covers
				// simplification and remeshing at any scale.
				double Diagonal = 0.0;
				Source->Mesh->ProcessMesh([&Diagonal](const UE::Geometry::FDynamicMesh3& M) { Diagonal = M.GetBounds().DiagonalLength(); });
				BakeOptions.ProjectionDistance = float(FMath::Max(3.0, 0.01 * Diagonal));
			}
			FGeometryScriptBakeTargetMeshOptions TargetOptions;
			TargetOptions.TargetUVLayer = UVChannel;

			const double BakeStart = FPlatformTime::Seconds();
			for (const FBakeCall& Call : Calls)
			{
				const int32 MessagesBefore = Debug->Messages.Num();
				const TArray<UTexture2D*> Textures = UGeometryScriptLibrary_MeshBakeFunctions::BakeTexture(
					TargetMesh, FTransform::Identity, TargetOptions,
					Source->Mesh, FTransform::Identity, SourceOptions,
					Call.Types, BakeOptions, Debug);
				// GeometryScript reports a source texture it could not read as an
				// error but still returns a texture, a blank one. Leaving that map
				// out would not help: the output material would show the source's
				// own texture, misaligned on the new UVs. A source normal map it
				// could not read only loses detail, so that is a warning.
				const FString Errors = DebugErrors(Debug, MessagesBefore);
				const bool bMissing = Textures.Num() != Call.Types.Num() || Textures.Contains(nullptr);
				if (bMissing || (Call.bTransfer && !Errors.IsEmpty()))
				{
					Fail(FString::Printf(TEXT("Baking the %s map failed. %s"), *Call.Keys[0],
						Errors.IsEmpty() ? *DebugText(Debug, MessagesBefore) : *Errors));
					return;
				}
				if (!Errors.IsEmpty())
				{
					BakeWarnings.Add(Errors);
				}
				Baked.Append(Textures);
				Keys.Append(Call.Keys);
				Params.Append(Call.Params);
			}
			BakeMs = MsSince(BakeStart);
			const int32 AmbientOcclusion = Keys.IndexOfByKey(TEXT("ambientOcclusion"));
			if (AmbientOcclusion != INDEX_NONE && !Keys.Contains(TEXT("occlusion")))
			{
				Params[AmbientOcclusion] = OcclusionParam;
			}

			// The output material: the source's first material with the baked maps
			// in its texture slots, reading the target's UV channel. A glTF material
			// from Interchange is exported by those parameters, so the .glb gets
			// the baked textures without recompiling anything.
			UMaterialInterface* Base = SourceMaterials.Num() > 0 && SourceMaterials[0]
				? SourceMaterials[0].Get()
				: UMaterial::GetDefaultMaterial(MD_Surface);
			Material = NewObject<UMaterialInstanceConstant>(GetTransientPackage(), NAME_None, RF_Transient);
			Material->SetParentEditorOnly(Base, /*RecacheShader*/ false);
			for (int32 I = 0; I < Baked.Num(); ++I)
			{
				if (Params[I].IsEmpty())
				{
					continue;
				}
				Material->SetTextureParameterValueEditorOnly(FMaterialParameterInfo(FName(Params[I])), Baked[I]);
				Material->SetScalarParameterValueEditorOnly(FMaterialParameterInfo(FName(Params[I] + TEXT("_TexCoord"))), float(UVChannel));
			}

			// One texture set now covers the whole mesh: one material slot.
			TargetMesh->EditMesh([](UE::Geometry::FDynamicMesh3& M)
			{
				if (M.HasAttributes() && M.Attributes()->HasMaterialID())
				{
					UE::Geometry::FDynamicMeshMaterialAttribute* Ids = M.Attributes()->GetMaterialID();
					for (const int32 Tid : M.TriangleIndicesItr())
					{
						Ids->SetValue(Tid, 0);
					}
				}
			});

			// Keeps the tangents computed above, so the .glb's normal map and
			// tangents agree for any bake channel, not only UV channel 0.
			const TArray<TObjectPtr<UMaterialInterface>> OutMaterials = { Material.Get() };
			WriteMeshOutput(TargetMesh, OutMaterials, { FName(TEXT("Baked")) }, OutBase, Debug,
				[Self = AsShared()](const FString& Error, const FMeshOutput& Output)
			{
				if (!Error.IsEmpty())
				{
					Self->Fail(Error);
					return;
				}
				Self->WriteMaps(Output);
			}, /*bKeepTangents*/ true);
		}

		/** Game thread: copy the baked images out, then encode them on a worker. */
		void WriteMaps(const FMeshOutput& Output)
		{
			// Parallel to Keys. A map whose image could not be copied keeps its
			// slot, with no image, so every map is reported under its own key.
			TArray<TOptional<FImage>> Images;
			for (int32 I = 0; I < Baked.Num(); ++I)
			{
				FImage Image;
				if (!FImageUtils::GetTexture2DSourceImage(Baked[I].Get(), Image))
				{
					Images.Add(TOptional<FImage>());
					continue;
				}
				// GeometryScript stores a transferred map as sRGB color. glTF reads
				// metallic-roughness and occlusion as linear, so their .png gets the
				// linear values. The .glb needs nothing: the exporter converts each
				// texture to what its material slot expects.
				if (IsLinearTransfer(Keys[I]))
				{
					Image.ChangeFormat(ERawImageFormat::BGRA8, EGammaSpace::Linear);
				}
				Images.Add(MoveTemp(Image));
			}
			BeginMeshWork();
			Async(EAsyncExecution::ThreadPool, [Self = AsShared().ToSharedPtr(), Output, Images = MoveTemp(Images)]() mutable
			{
				TArray<FString> Written;
				for (int32 I = 0; I < Images.Num(); ++I)
				{
					const FString Path = Self->OutBase + TEXT("_") + Self->Keys[I] + TEXT(".png");
					Written.Add(Images[I].IsSet() && FImageUtils::SaveImageByExtension(*Path, *Images[I]) ? Path : FString());
				}
				// Hand this reference to the game thread, so the job is never
				// released (and destroyed) on a worker.
				AsyncTask(ENamedThreads::GameThread, [Self = MoveTemp(Self), Output, Written]() { Self->Succeed(Output, Written); });
				EndMeshWork();
			});
		}

		void Succeed(const FMeshOutput& Output, const TArray<FString>& Written)
		{
			FJsonDomBuilder::FObject Maps;
			TArray<FString> Warnings = Target->Warnings;
			Warnings.Append(Source->Warnings);
			Warnings.Append(BakeWarnings);
			Warnings.Append(Output.Warnings);
			for (int32 I = 0; I < Keys.Num(); ++I)
			{
				if (!Written[I].IsEmpty())
				{
					Maps.Set(Keys[I], ForwardSlashes(Written[I]));
				}
				else
				{
					Warnings.Add(FString::Printf(TEXT("Could not write the %s map as an image."), *Keys[I]));
				}
			}

			FJsonDomBuilder::FObject Inputs;
			Inputs.Set(TEXT("target"), Target->Source);
			Inputs.Set(TEXT("source"), Source->Source);

			FJsonDomBuilder::FObject Stats;
			Stats.Set(TEXT("triangles"), Triangles);
			Stats.Set(TEXT("resolution"), 1 << (int32(ToResolution(Resolution)) + 4));
			Stats.Set(TEXT("uvChannel"), UVChannel);

			FJsonDomBuilder::FObject Timings;
			Timings.Set(TEXT("resolveMs"), FMath::RoundToInt(ResolveMs));
			Timings.Set(TEXT("bakeMs"), FMath::RoundToInt(BakeMs));
			Timings.Set(TEXT("buildMs"), FMath::RoundToInt(Output.BuildMs));
			Timings.Set(TEXT("exportMs"), FMath::RoundToInt(Output.ExportMs));
			Timings.Set(TEXT("totalMs"), FMath::RoundToInt(MsSince(StartSeconds)));

			FJsonDomBuilder::FObject Result;
			Result.Set(TEXT("success"), true);
			Result.Set(TEXT("path"), ForwardSlashes(Output.GlbPath));
			if (!Output.SidecarPath.IsEmpty())
			{
				Result.Set(TEXT("sidecarPath"), ForwardSlashes(Output.SidecarPath));
			}
			Result.Set(TEXT("maps"), Maps);
			Result.Set(TEXT("inputSources"), Inputs);
			Result.Set(TEXT("stats"), Stats);
			if (Warnings.Num() > 0)
			{
				Result.Set(TEXT("warnings"), JsonStringArray(Warnings));
			}
			Result.Set(TEXT("timings"), Timings);
			Finish(MakeTextResult(Private::SerializeJson(Result)));
		}

		void Fail(const FString& Message)
		{
			Finish(MakeErrorResult(Message));
		}

		void Finish(const FModelContextProtocolToolResult& Result)
		{
			check(IsInGameThread());
			if (bFinished)
			{
				return;
			}
			bFinished = true;
			if (Target)
			{
				Target->Cancel();
			}
			if (Source)
			{
				Source->Cancel();
			}
			OnComplete(Result);
		}

		TSharedPtr<FMeshLoad> Target;
		TSharedPtr<FMeshLoad> Source;
		TObjectPtr<UGeometryScriptDebug> Debug;
		TObjectPtr<UMaterialInstanceConstant> Material;
		TArray<TObjectPtr<UTexture2D>> Baked;
		/** Parallel to Baked: the map's result key, and the material parameter it fills (empty for none). */
		TArray<FString> Keys;
		TArray<FString> Params;
		TArray<FString> BakeWarnings;
		int32 Loaded = 0;
		int32 Triangles = 0;
		double StartSeconds = 0.0;
		double ResolveMs = 0.0;
		double BakeMs = 0.0;
		bool bFinished = false;
	};

	int32 IntArg(const TSharedPtr<FJsonObject>& Params, const TCHAR* Name, int32 Default)
	{
		double Value = 0.0;
		return Params->TryGetNumberField(Name, Value) ? FMath::RoundToInt(Value) : Default;
	}
}
}

FString FUnrealCanvasBakeMeshTexturesTool::GetDescription() const
{
	return TEXT("Bakes a source mesh's look onto a target mesh's UVs: each glTF texture the source's materials set "
		"(base color, metallic-roughness, occlusion, emissive) is transferred, and a tangent-space normal map keeps the "
		"source's surface detail. Use it after retopology, remeshing, simplification or UV unwrapping, which leave the "
		"original textures misaligned. Both meshes are .glb files in Unreal Canvas storage, in the same space. Writes a textured "
		".glb (one material) and one .png per map. Returns JSON: {success, path, sidecarPath, maps{baseColor, "
		"metallicRoughness, occlusion, emissive, normal, ambientOcclusion}, inputSources, stats, warnings, timings}. "
		"Runs on the game thread.");
}

TSharedPtr<FJsonObject> FUnrealCanvasBakeMeshTexturesTool::GetInputJsonSchema() const
{
	using namespace UE::UnrealCanvasBridge::MeshOps;
	auto Number = [](const TCHAR* Description)
	{
		FJsonDomBuilder::FObject Prop;
		Prop.Set(TEXT("type"), TEXT("number"));
		Prop.Set(TEXT("description"), Description);
		return Prop;
	};
	FJsonDomBuilder::FObject AO;
	AO.Set(TEXT("type"), TEXT("boolean"));
	AO.Set(TEXT("description"), TEXT("Also bake ambient occlusion from the source geometry. Default false."));

	FJsonDomBuilder::FObject Properties;
	Properties.Set(TEXT("targetPath"), JsonStringProperty(TEXT("Absolute path of the target .glb (the mesh to bake onto) inside Unreal Canvas storage.")));
	Properties.Set(TEXT("targetHash"), JsonStringProperty(TEXT("SHA-256 of the target .glb.")));
	Properties.Set(TEXT("sourcePath"), JsonStringProperty(TEXT("Absolute path of the source .glb (the original, textured mesh) inside Unreal Canvas storage.")));
	Properties.Set(TEXT("sourceHash"), JsonStringProperty(TEXT("SHA-256 of the source .glb.")));
	Properties.Set(TEXT("resolution"), Number(TEXT("Texture size in pixels: 256, 512, 1024, 2048 (default) or 4096.")));
	Properties.Set(TEXT("uvChannel"), Number(TEXT("The target's UV channel to bake into. Default 0.")));
	Properties.Set(TEXT("samples"), Number(TEXT("Samples per pixel: 1, 4 (default) or 16.")));
	Properties.Set(TEXT("projectionDistance"), Number(TEXT("How far from the target surface to look for the source, in world units. Default: 1% of the source's size.")));
	Properties.Set(TEXT("ambientOcclusion"), AO);
	Properties.Set(TEXT("outputName"), JsonStringProperty(TEXT("Optional output file name without extension. The files go in a new folder under <ProjectSaved>/UnrealCanvasMeshOps.")));

	FJsonDomBuilder::FArray Required;
	Required.Add(TEXT("targetPath"));
	Required.Add(TEXT("targetHash"));
	Required.Add(TEXT("sourcePath"));
	Required.Add(TEXT("sourceHash"));

	FJsonDomBuilder::FObject Schema;
	Schema.Set(TEXT("type"), TEXT("object"));
	Schema.Set(TEXT("properties"), Properties);
	Schema.Set(TEXT("required"), Required);
	return Schema.AsJsonObject().ToSharedPtr();
}

void FUnrealCanvasBakeMeshTexturesTool::RunAsync(
	const FModelContextProtocolToolRequestId& /*RequestId*/,
	const TSharedPtr<FJsonObject>& Params,
	const FResultCallback& OnComplete)
{
	using namespace UE::UnrealCanvasBridge::MeshOps;
	TSharedRef<FBakeJob> Job = MakeShared<FBakeJob>();
	Job->OnComplete = OnComplete;
	if (!Params.IsValid()
		|| !Params->TryGetStringField(TEXT("targetPath"), Job->TargetPath) || Job->TargetPath.IsEmpty()
		|| !Params->TryGetStringField(TEXT("targetHash"), Job->TargetHash) || Job->TargetHash.IsEmpty()
		|| !Params->TryGetStringField(TEXT("sourcePath"), Job->SourcePath) || Job->SourcePath.IsEmpty()
		|| !Params->TryGetStringField(TEXT("sourceHash"), Job->SourceHash) || Job->SourceHash.IsEmpty())
	{
		OnComplete(MakeErrorResult(TEXT("targetPath, targetHash, sourcePath and sourceHash are required.")));
		return;
	}
	Job->Resolution = IntArg(Params, TEXT("resolution"), 2048);
	Job->UVChannel = FMath::Max(0, IntArg(Params, TEXT("uvChannel"), 0));
	Job->Samples = IntArg(Params, TEXT("samples"), 4);
	// Baking runs on the game thread, so its cost is bounded: 4096 px at 16
	// samples per pixel is the most one call can ask for.
	if (Job->Resolution < 1 || Job->Resolution > MaxResolution || Job->Samples < 1 || Job->Samples > MaxSamples)
	{
		OnComplete(MakeErrorResult(FString::Printf(TEXT("resolution must be at most %d and samples at most %d."), MaxResolution, MaxSamples)));
		return;
	}
	Params->TryGetNumberField(TEXT("projectionDistance"), Job->ProjectionDistance);
	Params->TryGetBoolField(TEXT("ambientOcclusion"), Job->bAmbientOcclusion);

	FString OutputName;
	Params->TryGetStringField(TEXT("outputName"), OutputName);
	if (OutputName.IsEmpty())
	{
		OutputName = FPaths::GetBaseFilename(Job->TargetPath) + TEXT("_Baked");
	}
	Job->OutBase = MakeOutputBase(OutputName);

	UE::UnrealCanvasBridge::RunOnEditorTimer([Job]() { Job->Start(); },
		[OnComplete]() { OnComplete(MakeErrorResult(TEXT("Baking needs a running editor."))); });
}
