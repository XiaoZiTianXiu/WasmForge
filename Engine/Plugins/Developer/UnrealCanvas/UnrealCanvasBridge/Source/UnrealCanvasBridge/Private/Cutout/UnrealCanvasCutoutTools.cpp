// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Cutout/UnrealCanvasCutoutTools.h"
#include "Cutout/UnrealCanvasCutoutActor.h"
#include "Cutout/UnrealCanvasCutoutTypes.h"
#include "UnrealCanvasAssetProvenance.h"
#include "UnrealCanvasExternalNames.h"
#include "UnrealCanvasBridgeModule.h"

#include "Editor.h"
#include "EngineUtils.h"
#include "Engine/World.h"
#include "Engine/Texture2D.h"
#include "IImageWrapperModule.h"
#include "IImageWrapper.h"
#include "ImageWrapperHelper.h"
#include "Misc/Base64.h"
#include "Modules/ModuleManager.h"
#include "PixelFormat.h"
#include "JsonDomBuilder.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "ModelContextProtocolToolResults.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "FileHelpers.h"
#include "HAL/FileManager.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "UObject/Package.h"

namespace
{
	/** Serialize a JsonDomBuilder object to a flat JSON string. The existing
	 *  Unreal Canvas tools use this exact idiom — TJsonWriter feeds FJsonSerializer
	 *  the FJsonObject view. */
	FString SerializeJson(const FJsonDomBuilder::FObject& Obj)
	{
		FString Out;
		TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Out);
		FJsonSerializer::Serialize(Obj.AsJsonObject(), Writer);
		return Out;
	}

	/** Returns the world the editor is currently viewing in the Levels tab. */
	UWorld* GetEditorWorld()
	{
		if (GEditor)
		{
			if (FWorldContext* Context = GEditor->GetEditorWorldContext().World()
				? &GEditor->GetEditorWorldContext()
				: nullptr)
			{
				return Context->World();
			}
		}
		return nullptr;
	}

	/** Pulls a 3-element number array out of a JSON field into a FVector.
	 *  Returns true only if the field existed, was a length>=3 array, and every
	 *  element decoded as a number. Leaves OutVec untouched on any miss — so a
	 *  malformed field like ["a","b","c"] reports failure instead of silently
	 *  spawning at the origin. */
	bool TryGetVector3Field(const TSharedPtr<FJsonObject>& Obj, const TCHAR* Field, FVector& OutVec)
	{
		const TArray<TSharedPtr<FJsonValue>>* Arr = nullptr;
		if (!Obj.IsValid() || !Obj->TryGetArrayField(Field, Arr) || !Arr || Arr->Num() < 3)
		{
			return false;
		}
		double X = 0.0, Y = 0.0, Z = 0.0;
		if (!(*Arr)[0]->TryGetNumber(X) ||
		    !(*Arr)[1]->TryGetNumber(Y) ||
		    !(*Arr)[2]->TryGetNumber(Z))
		{
			return false;
		}
		OutVec = FVector(X, Y, Z);
		return true;
	}

	/** Content folder where MCP-spawned cutout textures are written. Persisted as
	 *  real assets (not transient) so cutout actors' Variants[i].Texture references
	 *  serialize correctly and survive level reload / editor restart. */
	static const FString GeneratedCutoutTextureFolder = FString(UE::UnrealCanvas::ExternalNames::GeneratedContentRoot) / TEXT("Cutouts/Generated");

	/** Decode a base64-encoded PNG and persist it as a saveable UTexture2D asset
	 *  under GeneratedCutoutTextureFolder. Returns nullptr on any failure with
	 *  a description in OutError.
	 *
	 *  Why persist as a real asset (vs. CreateTransient): the actor's
	 *  Variants[i].Texture is a hard UPROPERTY reference. A transient texture
	 *  lives in the transient package, doesn't serialize with the level, and on
	 *  reload the actor's reference comes back null. Writing the texture to disk
	 *  as a .uasset means the level package can serialize the reference normally
	 *  and the texture loads with the level. */
	UTexture2D* CreatePersistedTextureFromBase64PNG(const FString& Base64In, const FString& ProvenancePath, FString& OutError)
	{
		TArray<uint8> Bytes;
		if (!FBase64::Decode(Base64In, Bytes) || Bytes.Num() == 0)
		{
			OutError = TEXT("png_bytes_base64 failed to decode (invalid base64 or empty).");
			return nullptr;
		}

		IImageWrapperModule& WrapperModule =
			FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
		const EImageFormat Detected = WrapperModule.DetectImageFormat(Bytes.GetData(), Bytes.Num());
		if (Detected == EImageFormat::Invalid)
		{
			OutError = TEXT("png_bytes_base64 is not a recognized image format.");
			return nullptr;
		}

		TSharedPtr<IImageWrapper> Wrapper = WrapperModule.CreateImageWrapper(Detected);
		if (!Wrapper.IsValid() || !Wrapper->SetCompressed(Bytes.GetData(), Bytes.Num()))
		{
			OutError = TEXT("ImageWrapper rejected the compressed bytes.");
			return nullptr;
		}

		TArray64<uint8> Raw;
		if (!Wrapper->GetRaw(ERGBFormat::BGRA, 8, Raw))
		{
			OutError = TEXT("Failed to decode image bytes to BGRA8.");
			return nullptr;
		}

		const int32 Width  = Wrapper->GetWidth();
		const int32 Height = Wrapper->GetHeight();
		if (Width <= 0 || Height <= 0)
		{
			OutError = TEXT("Decoded image had zero or negative dimensions.");
			return nullptr;
		}

		// Per-call GUID keeps asset names collision-free without an asset-registry
		// lookup. Short GUID format is filesystem-safe and ~22 chars.
		const FString AssetName = FString::Printf(TEXT("T_Cutout_%s"),
			*FGuid::NewGuid().ToString(EGuidFormats::Short));
		const FString PackageName = FString(GeneratedCutoutTextureFolder) / AssetName;

		// SavePackage will refuse if the on-disk folder doesn't exist. Materialize
		// it eagerly — same recipe used by the asset import path
		// (UnrealCanvasBridgeTools.cpp around the bSkipDialog branch).
		IAssetRegistry& AssetRegistry =
			FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry").Get();
		const FString GeneratedFolder(GeneratedCutoutTextureFolder);
		if (!AssetRegistry.PathExists(GeneratedFolder))
		{
			const FString FolderDiskPath = FPaths::ConvertRelativePathToFull(
				FPackageName::LongPackageNameToFilename(GeneratedFolder + TEXT("/")));
			if (!FolderDiskPath.IsEmpty() && !IFileManager::Get().DirectoryExists(*FolderDiskPath))
			{
				IFileManager::Get().MakeDirectory(*FolderDiskPath, /*Tree=*/true);
			}
			AssetRegistry.AddPath(GeneratedFolder);
		}

		UPackage* Package = CreatePackage(*PackageName);
		if (!Package)
		{
			OutError = FString::Printf(TEXT("CreatePackage failed for %s."), *PackageName);
			return nullptr;
		}
		Package->FullyLoad();

		UTexture2D* Tex = NewObject<UTexture2D>(Package, FName(*AssetName),
			RF_Public | RF_Standalone | RF_Transactional);
		if (!Tex)
		{
			OutError = FString::Printf(TEXT("NewObject<UTexture2D> failed for %s."), *PackageName);
			return nullptr;
		}

		// Editor source data is what serializes to the .uasset. The platform-data
		// (runtime mip chain) is regenerated from Source on PostEditChange and on
		// load, so without Source the saved asset would deserialize as a blank
		// 1x1 fallback.
		Tex->Source.Init(Width, Height, /*NumSlices=*/1, /*NumMips=*/1,
		                 ETextureSourceFormat::TSF_BGRA8, Raw.GetData());
		Tex->SRGB = true;
		Tex->Filter = TextureFilter::TF_Default;
		Tex->LODGroup = TEXTUREGROUP_UI;
		Tex->MipGenSettings = TMGS_NoMipmaps;
		// TC_EditorIcon = BGRA8 uncompressed, honors sRGB. Cutouts feed image-gen
		// conditioning where alpha quality matters; DXT/BC compression would mush
		// the matte edges that the generator keys off.
		Tex->CompressionSettings = TC_EditorIcon;
		Tex->NeverStream = true;
		Tex->PostEditChange();

		FAssetRegistryModule::AssetCreated(Tex);
		Package->MarkPackageDirty();

		// Built from decoded pixels, so no import gives it the manifest of the bytes the app sent. Saved below.
		UE::UnrealCanvasBridge::Provenance::AttachFromManifest(
			ProvenancePath, Bytes, ImageWrapperHelper::GetFormatExtension(Detected), { Tex });

		// Save immediately so the asset survives editor restart even if the user
		// closes without explicitly saving the level. We use the same
		// UEditorLoadingAndSavingUtils::SavePackages path the import tool uses
		// (UnrealCanvasBridgeTools.cpp around the post-import save). A save failure is
		// non-fatal — the texture is still usable in-memory for the current
		// session — but warn so the level-reload symptom is diagnosable.
		TArray<UPackage*> ToSave;
		ToSave.Add(Package);
		if (!UEditorLoadingAndSavingUtils::SavePackages(ToSave, /*bOnlyDirty=*/false))
		{
			UE_LOGF(LogUnrealCanvasBridge, Warning,
				"[UnrealCanvasCutout] Failed to save generated texture package %ls. "
				"Texture will be lost on editor restart.", *PackageName);
		}

		return Tex;
	}

	/** Find an AUnrealCanvasCutoutActor by its CutoutID GUID in the editor world. */
	AUnrealCanvasCutoutActor* FindCutoutByID(const FGuid& Id)
	{
		UWorld* World = GetEditorWorld();
		if (!World || !Id.IsValid())
		{
			return nullptr;
		}
		for (TActorIterator<AUnrealCanvasCutoutActor> It(World); It; ++It)
		{
			if (It->CutoutID == Id)
			{
				return *It;
			}
		}
		return nullptr;
	}

	/** Common JSON property block: a 3-number array. */
	FJsonDomBuilder::FObject MakeNumArray3Prop(const TCHAR* Description)
	{
		FJsonDomBuilder::FObject Prop;
		Prop.Set(TEXT("type"), TEXT("array"));
		Prop.Set(TEXT("description"), Description);
		FJsonDomBuilder::FObject Item;
		Item.Set(TEXT("type"), TEXT("number"));
		Prop.Set(TEXT("items"), Item);
		return Prop;
	}
}


// ===========================================================================
// FUnrealCanvasSpawnCutoutFromPNGTool
// ===========================================================================

FString FUnrealCanvasSpawnCutoutFromPNGTool::GetDescription() const
{
	return TEXT("Spawn a Unreal Canvas Cutout actor in the open editor world from a base64-encoded PNG. "
	            "The decoded image becomes Variants[0]. Returns the new actor's cutoutId.");
}

TSharedPtr<FJsonObject> FUnrealCanvasSpawnCutoutFromPNGTool::GetInputJsonSchema() const
{
	FJsonDomBuilder::FObject Schema;
	Schema.Set(TEXT("type"), TEXT("object"));

	FJsonDomBuilder::FObject PngProp;
	PngProp.Set(TEXT("type"), TEXT("string"));
	PngProp.Set(TEXT("description"), TEXT("Base64-encoded PNG bytes (or any IImageWrapper-recognized format)."));

	FJsonDomBuilder::FObject LocationProp = MakeNumArray3Prop(TEXT("World-space location [x, y, z] in Unreal units."));
	FJsonDomBuilder::FObject RotationProp = MakeNumArray3Prop(TEXT("Optional rotation [pitch, yaw, roll]. Defaults to (0, 0, 0); FaceCamera will yaw on first tick anyway."));

	FJsonDomBuilder::FObject LabelProp;
	LabelProp.Set(TEXT("type"), TEXT("string"));
	LabelProp.Set(TEXT("description"), TEXT("Optional label stored on Variants[0]; surfaces in ListCutouts response."));

	FJsonDomBuilder::FObject IntensityProp;
	IntensityProp.Set(TEXT("type"), TEXT("number"));
	IntensityProp.Set(TEXT("description"), TEXT("Optional emissive multiplier (default 0.3)."));

	FJsonDomBuilder::FObject Properties;
	Properties.Set(TEXT("png_bytes_base64"), PngProp);
	Properties.Set(TEXT("location"),         LocationProp);
	Properties.Set(TEXT("rotation"),         RotationProp);
	Properties.Set(TEXT("label"),            LabelProp);
	Properties.Set(TEXT("intensity"),        IntensityProp);
	Properties.Set(TEXT("provenance_path"),  UE::UnrealCanvasBridge::Provenance::MakeProvenancePathProperty(TEXT("png_bytes_base64")));
	Schema.Set(TEXT("properties"), Properties);

	FJsonDomBuilder::FArray Required;
	Required.Add(TEXT("png_bytes_base64"));
	Required.Add(TEXT("location"));
	Schema.Set(TEXT("required"), Required);

	return Schema.AsJsonObject().ToSharedPtr();
}

FModelContextProtocolToolResult FUnrealCanvasSpawnCutoutFromPNGTool::Run(const TSharedPtr<FJsonObject>& Params)
{
	using UE::ModelContextProtocol::MakeErrorResult;
	using UE::ModelContextProtocol::MakeTextResult;

	if (!Params.IsValid())
	{
		return MakeErrorResult(TEXT("Missing params."));
	}

	FString PngB64;
	if (!Params->TryGetStringField(TEXT("png_bytes_base64"), PngB64) || PngB64.IsEmpty())
	{
		return MakeErrorResult(TEXT("'png_bytes_base64' is required."));
	}

	FVector Location;
	if (!TryGetVector3Field(Params, TEXT("location"), Location))
	{
		return MakeErrorResult(TEXT("'location' is required and must be a 3-number array."));
	}

	FRotator Rotation = FRotator::ZeroRotator;
	FVector RotVec;
	if (TryGetVector3Field(Params, TEXT("rotation"), RotVec))
	{
		Rotation = FRotator(RotVec.X, RotVec.Y, RotVec.Z);
	}

	FString Label;
	Params->TryGetStringField(TEXT("label"), Label);

	double Intensity = 0.3;
	const bool bHasIntensity = Params->TryGetNumberField(TEXT("intensity"), Intensity);

	FString ProvenancePath;
	Params->TryGetStringField(TEXT("provenance_path"), ProvenancePath);

	UWorld* World = GetEditorWorld();
	if (!World)
	{
		return MakeErrorResult(TEXT("No editor world available."));
	}

	FString DecodeError;
	UTexture2D* Tex = CreatePersistedTextureFromBase64PNG(PngB64, ProvenancePath, DecodeError);
	if (!Tex)
	{
		return MakeErrorResult(DecodeError);
	}

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	AUnrealCanvasCutoutActor* Actor =
		World->SpawnActor<AUnrealCanvasCutoutActor>(AUnrealCanvasCutoutActor::StaticClass(),
			Location, Rotation, SpawnParams);
	if (!Actor)
	{
		// Persisted texture stays on disk under GeneratedCutoutTextureFolder
		// even though we failed to spawn its owner — orphan asset cleanup is the
		// user's responsibility (no tracked-by-cutout-id GC yet).
		return MakeErrorResult(TEXT("SpawnActor<AUnrealCanvasCutoutActor> returned null."));
	}

	FCutoutVariant V;
	V.Texture = Tex;
	V.Label   = Label;
	Actor->Variants.Add(V);
	Actor->ActiveVariantIndex = 0;
	if (bHasIntensity)
	{
		Actor->Intensity = static_cast<float>(FMath::Clamp(Intensity, 0.0, 5.0));
	}
	// Mark the level dirty so the spawn + variant reference get captured on
	// the next save. Without this, Ctrl+S-then-close keeps the actor but
	// SpawnActor alone doesn't always flip the dirty flag on the level package.
	Actor->MarkPackageDirty();

	// Force the material update synchronously so the first frame in the viewport shows correctly.
	Actor->SetActiveVariant(0);

	FJsonDomBuilder::FObject Result;
	Result.Set(TEXT("cutout_id"), Actor->CutoutID.ToString(EGuidFormats::DigitsWithHyphens));
	Result.Set(TEXT("actor_path"), Actor->GetPathName());

	return MakeTextResult(SerializeJson(Result));
}


// ===========================================================================
// FUnrealCanvasListCutoutsTool
// ===========================================================================

FString FUnrealCanvasListCutoutsTool::GetDescription() const
{
	return TEXT("List every AUnrealCanvasCutoutActor in the open editor world with its cutoutId, "
	            "transform, pivot type, variant count, and active variant index.");
}

TSharedPtr<FJsonObject> FUnrealCanvasListCutoutsTool::GetInputJsonSchema() const
{
	FJsonDomBuilder::FObject Schema;
	Schema.Set(TEXT("type"), TEXT("object"));
	FJsonDomBuilder::FObject Properties;
	Schema.Set(TEXT("properties"), Properties);
	return Schema.AsJsonObject().ToSharedPtr();
}

FModelContextProtocolToolResult FUnrealCanvasListCutoutsTool::Run(const TSharedPtr<FJsonObject>& /*Params*/)
{
	using UE::ModelContextProtocol::MakeErrorResult;
	using UE::ModelContextProtocol::MakeTextResult;

	UWorld* World = GetEditorWorld();
	if (!World)
	{
		return MakeErrorResult(TEXT("No editor world available."));
	}

	FJsonDomBuilder::FArray Cutouts;
	for (TActorIterator<AUnrealCanvasCutoutActor> It(World); It; ++It)
	{
		AUnrealCanvasCutoutActor* A = *It;
		if (!A)
		{
			continue;
		}

		const FVector  Loc = A->GetActorLocation();
		const FRotator Rot = A->GetActorRotation();

		FJsonDomBuilder::FArray LocArr;
		LocArr.Add(Loc.X); LocArr.Add(Loc.Y); LocArr.Add(Loc.Z);

		FJsonDomBuilder::FArray RotArr;
		RotArr.Add(Rot.Pitch); RotArr.Add(Rot.Yaw); RotArr.Add(Rot.Roll);

		FJsonDomBuilder::FArray Labels;
		for (const FCutoutVariant& V : A->Variants)
		{
			Labels.Add(V.Label);
		}

		FJsonDomBuilder::FObject CutoutObj;
		CutoutObj.Set(TEXT("cutout_id"),            A->CutoutID.ToString(EGuidFormats::DigitsWithHyphens));
		CutoutObj.Set(TEXT("actor_path"),           A->GetPathName());
		CutoutObj.Set(TEXT("location"),             LocArr);
		CutoutObj.Set(TEXT("rotation"),             RotArr);
		CutoutObj.Set(TEXT("variant_count"),        A->Variants.Num());
		CutoutObj.Set(TEXT("active_variant_index"), A->ActiveVariantIndex);
		CutoutObj.Set(TEXT("labels"),               Labels);
		Cutouts.Add(CutoutObj);
	}

	FJsonDomBuilder::FObject Result;
	Result.Set(TEXT("cutouts"), Cutouts);
	return MakeTextResult(SerializeJson(Result));
}


// ===========================================================================
// FUnrealCanvasRemoveCutoutTool
// ===========================================================================

FString FUnrealCanvasRemoveCutoutTool::GetDescription() const
{
	return TEXT("Destroy a Unreal Canvas Cutout actor by its cutoutId. Returns {success: true} on hit, "
	            "or {success: false} when no actor matches the GUID.");
}

TSharedPtr<FJsonObject> FUnrealCanvasRemoveCutoutTool::GetInputJsonSchema() const
{
	FJsonDomBuilder::FObject Schema;
	Schema.Set(TEXT("type"), TEXT("object"));

	FJsonDomBuilder::FObject IdProp;
	IdProp.Set(TEXT("type"), TEXT("string"));
	IdProp.Set(TEXT("description"), TEXT("CutoutID GUID string (hyphenated form)."));

	FJsonDomBuilder::FObject Properties;
	Properties.Set(TEXT("cutout_id"), IdProp);
	Schema.Set(TEXT("properties"), Properties);

	FJsonDomBuilder::FArray Required;
	Required.Add(TEXT("cutout_id"));
	Schema.Set(TEXT("required"), Required);

	return Schema.AsJsonObject().ToSharedPtr();
}

FModelContextProtocolToolResult FUnrealCanvasRemoveCutoutTool::Run(const TSharedPtr<FJsonObject>& Params)
{
	using UE::ModelContextProtocol::MakeErrorResult;
	using UE::ModelContextProtocol::MakeTextResult;

	if (!Params.IsValid())
	{
		return MakeErrorResult(TEXT("Missing params."));
	}
	FString IdStr;
	if (!Params->TryGetStringField(TEXT("cutout_id"), IdStr) || IdStr.IsEmpty())
	{
		return MakeErrorResult(TEXT("'cutout_id' is required."));
	}
	FGuid Id;
	if (!FGuid::Parse(IdStr, Id))
	{
		return MakeErrorResult(FString::Printf(TEXT("'cutout_id' is not a valid GUID: %s"), *IdStr));
	}

	AUnrealCanvasCutoutActor* Actor = FindCutoutByID(Id);
	if (!Actor)
	{
		return MakeTextResult(FString::Printf(TEXT("{\"success\":false,\"reason\":\"no actor with cutout_id %s\"}"), *IdStr));
	}
	Actor->Destroy();
	return MakeTextResult(TEXT("{\"success\":true}"));
}


// ===========================================================================
// FUnrealCanvasAddCutoutVariantTool
// ===========================================================================

FString FUnrealCanvasAddCutoutVariantTool::GetDescription() const
{
	return TEXT("Append a texture variant to an existing cutout from a base64-encoded PNG. "
	            "Does NOT switch the active index — call SetCutoutActiveVariant separately to display it. "
	            "Returns the index of the new variant.");
}

TSharedPtr<FJsonObject> FUnrealCanvasAddCutoutVariantTool::GetInputJsonSchema() const
{
	FJsonDomBuilder::FObject Schema;
	Schema.Set(TEXT("type"), TEXT("object"));

	FJsonDomBuilder::FObject IdProp;
	IdProp.Set(TEXT("type"), TEXT("string"));
	IdProp.Set(TEXT("description"), TEXT("CutoutID GUID."));

	FJsonDomBuilder::FObject PngProp;
	PngProp.Set(TEXT("type"), TEXT("string"));
	PngProp.Set(TEXT("description"), TEXT("Base64-encoded PNG bytes (or any IImageWrapper-recognized format)."));

	FJsonDomBuilder::FObject LabelProp;
	LabelProp.Set(TEXT("type"), TEXT("string"));
	LabelProp.Set(TEXT("description"), TEXT("Optional display label for the new variant."));

	FJsonDomBuilder::FObject Properties;
	Properties.Set(TEXT("cutout_id"),        IdProp);
	Properties.Set(TEXT("png_bytes_base64"), PngProp);
	Properties.Set(TEXT("label"),            LabelProp);
	Schema.Set(TEXT("properties"), Properties);

	FJsonDomBuilder::FArray Required;
	Required.Add(TEXT("cutout_id"));
	Required.Add(TEXT("png_bytes_base64"));
	Schema.Set(TEXT("required"), Required);

	return Schema.AsJsonObject().ToSharedPtr();
}

FModelContextProtocolToolResult FUnrealCanvasAddCutoutVariantTool::Run(const TSharedPtr<FJsonObject>& Params)
{
	using UE::ModelContextProtocol::MakeErrorResult;
	using UE::ModelContextProtocol::MakeTextResult;

	if (!Params.IsValid())
	{
		return MakeErrorResult(TEXT("Missing params."));
	}

	FString IdStr;
	if (!Params->TryGetStringField(TEXT("cutout_id"), IdStr))
	{
		return MakeErrorResult(TEXT("'cutout_id' is required."));
	}
	FGuid Id;
	if (!FGuid::Parse(IdStr, Id))
	{
		return MakeErrorResult(FString::Printf(TEXT("'cutout_id' is not a valid GUID: %s"), *IdStr));
	}

	FString PngB64;
	if (!Params->TryGetStringField(TEXT("png_bytes_base64"), PngB64) || PngB64.IsEmpty())
	{
		return MakeErrorResult(TEXT("'png_bytes_base64' is required."));
	}

	FString Label;
	Params->TryGetStringField(TEXT("label"), Label);

	AUnrealCanvasCutoutActor* Actor = FindCutoutByID(Id);
	if (!Actor)
	{
		return MakeErrorResult(FString::Printf(TEXT("No cutout with cutout_id %s."), *IdStr));
	}

	FString DecodeError;
	UTexture2D* Tex = CreatePersistedTextureFromBase64PNG(PngB64, /*ProvenancePath*/ FString(), DecodeError);
	if (!Tex)
	{
		return MakeErrorResult(DecodeError);
	}

	FCutoutVariant V;
	V.Texture = Tex;
	V.Label   = Label;
	const int32 NewIndex = Actor->Variants.Add(V);
	Actor->MarkPackageDirty();

	FJsonDomBuilder::FObject Result;
	Result.Set(TEXT("variant_index"), NewIndex);
	return MakeTextResult(SerializeJson(Result));
}


// ===========================================================================
// FUnrealCanvasSetCutoutActiveVariantTool
// ===========================================================================

FString FUnrealCanvasSetCutoutActiveVariantTool::GetDescription() const
{
	return TEXT("Switch which variant of a cutout is displayed. Returns {success: false} on out-of-range index.");
}

TSharedPtr<FJsonObject> FUnrealCanvasSetCutoutActiveVariantTool::GetInputJsonSchema() const
{
	FJsonDomBuilder::FObject Schema;
	Schema.Set(TEXT("type"), TEXT("object"));

	FJsonDomBuilder::FObject IdProp;
	IdProp.Set(TEXT("type"), TEXT("string"));
	IdProp.Set(TEXT("description"), TEXT("CutoutID GUID."));

	FJsonDomBuilder::FObject IndexProp;
	IndexProp.Set(TEXT("type"), TEXT("integer"));
	IndexProp.Set(TEXT("description"), TEXT("New active variant index (0-based)."));

	FJsonDomBuilder::FObject Properties;
	Properties.Set(TEXT("cutout_id"),     IdProp);
	Properties.Set(TEXT("variant_index"), IndexProp);
	Schema.Set(TEXT("properties"), Properties);

	FJsonDomBuilder::FArray Required;
	Required.Add(TEXT("cutout_id"));
	Required.Add(TEXT("variant_index"));
	Schema.Set(TEXT("required"), Required);

	return Schema.AsJsonObject().ToSharedPtr();
}

FModelContextProtocolToolResult FUnrealCanvasSetCutoutActiveVariantTool::Run(const TSharedPtr<FJsonObject>& Params)
{
	using UE::ModelContextProtocol::MakeErrorResult;
	using UE::ModelContextProtocol::MakeTextResult;

	if (!Params.IsValid())
	{
		return MakeErrorResult(TEXT("Missing params."));
	}

	FString IdStr;
	if (!Params->TryGetStringField(TEXT("cutout_id"), IdStr))
	{
		return MakeErrorResult(TEXT("'cutout_id' is required."));
	}
	FGuid Id;
	if (!FGuid::Parse(IdStr, Id))
	{
		return MakeErrorResult(FString::Printf(TEXT("'cutout_id' is not a valid GUID: %s"), *IdStr));
	}

	int32 Index = -1;
	if (!Params->TryGetNumberField(TEXT("variant_index"), Index))
	{
		return MakeErrorResult(TEXT("'variant_index' is required."));
	}

	AUnrealCanvasCutoutActor* Actor = FindCutoutByID(Id);
	if (!Actor)
	{
		return MakeErrorResult(FString::Printf(TEXT("No cutout with cutout_id %s."), *IdStr));
	}

	const bool bOk = Actor->SetActiveVariant(Index);
	if (!bOk)
	{
		return MakeTextResult(FString::Printf(
			TEXT("{\"success\":false,\"reason\":\"variant_index %d out of range (count=%d)\"}"),
			Index, Actor->Variants.Num()));
	}
	return MakeTextResult(TEXT("{\"success\":true}"));
}


// ===========================================================================
// FUnrealCanvasSpawnCutoutAtTool — spawn from existing UTexture2D asset paths
// ===========================================================================

FString FUnrealCanvasSpawnCutoutAtTool::GetDescription() const
{
	return TEXT("Spawn a Unreal Canvas Cutout actor at a given transform using one or more existing "
	            "UTexture2D asset paths. Each path becomes a Variant (in order). Labels can be "
	            "provided in parallel via 'labels'. Mirrors SpawnMeshAt's ergonomics for cutouts "
	            "when textures are already in the content browser. Returns cutoutId + actor path.");
}

TSharedPtr<FJsonObject> FUnrealCanvasSpawnCutoutAtTool::GetInputJsonSchema() const
{
	FJsonDomBuilder::FObject Schema;
	Schema.Set(TEXT("type"), TEXT("object"));

	FJsonDomBuilder::FObject PathsProp;
	PathsProp.Set(TEXT("type"), TEXT("array"));
	PathsProp.Set(TEXT("description"),
		TEXT("UTexture2D asset paths (e.g. '/Game/Heroes/T_Hero_Pose1'). First path is the active variant."));
	FJsonDomBuilder::FObject PathItem;
	PathItem.Set(TEXT("type"), TEXT("string"));
	PathsProp.Set(TEXT("items"), PathItem);

	FJsonDomBuilder::FObject LabelsProp;
	LabelsProp.Set(TEXT("type"), TEXT("array"));
	LabelsProp.Set(TEXT("description"),
		TEXT("Optional labels parallel to texture_paths. Pad with empty strings or omit for unlabeled."));
	FJsonDomBuilder::FObject LabelItem;
	LabelItem.Set(TEXT("type"), TEXT("string"));
	LabelsProp.Set(TEXT("items"), LabelItem);

	FJsonDomBuilder::FObject LocationProp = MakeNumArray3Prop(TEXT("World-space location [x, y, z] in Unreal units."));
	FJsonDomBuilder::FObject RotationProp = MakeNumArray3Prop(TEXT("Optional rotation [pitch, yaw, roll]. Defaults to (0, 0, 0)."));

	FJsonDomBuilder::FObject IntensityProp;
	IntensityProp.Set(TEXT("type"), TEXT("number"));
	IntensityProp.Set(TEXT("description"), TEXT("Optional emissive multiplier (default 0.3)."));

	FJsonDomBuilder::FObject Properties;
	Properties.Set(TEXT("texture_paths"), PathsProp);
	Properties.Set(TEXT("labels"),        LabelsProp);
	Properties.Set(TEXT("location"),      LocationProp);
	Properties.Set(TEXT("rotation"),      RotationProp);
	Properties.Set(TEXT("intensity"),     IntensityProp);
	Schema.Set(TEXT("properties"), Properties);

	FJsonDomBuilder::FArray Required;
	Required.Add(TEXT("texture_paths"));
	Required.Add(TEXT("location"));
	Schema.Set(TEXT("required"), Required);

	return Schema.AsJsonObject().ToSharedPtr();
}

FModelContextProtocolToolResult FUnrealCanvasSpawnCutoutAtTool::Run(const TSharedPtr<FJsonObject>& Params)
{
	using UE::ModelContextProtocol::MakeErrorResult;
	using UE::ModelContextProtocol::MakeTextResult;

	if (!Params.IsValid())
	{
		return MakeErrorResult(TEXT("Missing params."));
	}

	const TArray<TSharedPtr<FJsonValue>>* PathsArr = nullptr;
	if (!Params->TryGetArrayField(TEXT("texture_paths"), PathsArr) || !PathsArr || PathsArr->Num() == 0)
	{
		return MakeErrorResult(TEXT("'texture_paths' is required and must be a non-empty array."));
	}

	FVector Location;
	if (!TryGetVector3Field(Params, TEXT("location"), Location))
	{
		return MakeErrorResult(TEXT("'location' is required and must be a 3-number array."));
	}

	FRotator Rotation = FRotator::ZeroRotator;
	FVector RotVec;
	if (TryGetVector3Field(Params, TEXT("rotation"), RotVec))
	{
		Rotation = FRotator(RotVec.X, RotVec.Y, RotVec.Z);
	}

	double Intensity = 0.3;
	const bool bHasIntensity = Params->TryGetNumberField(TEXT("intensity"), Intensity);

	// Optional parallel-array of labels; pad missing entries with empty strings.
	const TArray<TSharedPtr<FJsonValue>>* LabelsArr = nullptr;
	Params->TryGetArrayField(TEXT("labels"), LabelsArr);

	// Load each texture upfront — fail the whole call if any path is invalid
	// so we don't spawn a half-populated cutout.
	TArray<TObjectPtr<UTexture2D>> LoadedTextures;
	LoadedTextures.Reserve(PathsArr->Num());
	for (int32 i = 0; i < PathsArr->Num(); ++i)
	{
		FString Path;
		if (!(*PathsArr)[i]->TryGetString(Path) || Path.IsEmpty())
		{
			return MakeErrorResult(FString::Printf(
				TEXT("'texture_paths[%d]' is empty or not a string."), i));
		}
		UTexture2D* Tex = LoadObject<UTexture2D>(nullptr, *Path);
		if (!Tex)
		{
			return MakeErrorResult(FString::Printf(
				TEXT("Could not load UTexture2D at '%s'."), *Path));
		}
		LoadedTextures.Add(Tex);
	}

	UWorld* World = GetEditorWorld();
	if (!World)
	{
		return MakeErrorResult(TEXT("No editor world available."));
	}

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	AUnrealCanvasCutoutActor* Actor = World->SpawnActor<AUnrealCanvasCutoutActor>(
		AUnrealCanvasCutoutActor::StaticClass(), Location, Rotation, SpawnParams);
	if (!Actor)
	{
		return MakeErrorResult(TEXT("SpawnActor<AUnrealCanvasCutoutActor> returned null."));
	}

	for (int32 i = 0; i < LoadedTextures.Num(); ++i)
	{
		FCutoutVariant V;
		V.Texture = LoadedTextures[i];
		if (LabelsArr && LabelsArr->IsValidIndex(i))
		{
			(*LabelsArr)[i]->TryGetString(V.Label);
		}
		Actor->Variants.Add(V);
	}

	Actor->ActiveVariantIndex = 0;
	if (bHasIntensity)
	{
		Actor->Intensity = static_cast<float>(FMath::Clamp(Intensity, 0.0, 5.0));
	}

	// Force MID rebuild so the first frame in the viewport shows the chosen variant.
	Actor->SetActiveVariant(0);

	// Same level-dirty kick as SpawnCutoutFromPNG — SpawnActor alone doesn't
	// always flip the dirty flag on the level package, and without it a cutout
	// spawned this way can be silently dropped on save+close.
	Actor->MarkPackageDirty();

	FJsonDomBuilder::FObject Result;
	Result.Set(TEXT("cutout_id"),  Actor->CutoutID.ToString(EGuidFormats::DigitsWithHyphens));
	Result.Set(TEXT("actor_path"), Actor->GetPathName());
	return MakeTextResult(SerializeJson(Result));
}

namespace UE::UnrealCanvasBridge
{
	void AddCutoutTools(FUnrealCanvasToolList& OutTools)
	{
		OutTools.LevelTools.Append({
			MakeShared<FUnrealCanvasSpawnCutoutFromPNGTool>(),
			MakeShared<FUnrealCanvasSpawnCutoutAtTool>(),
			MakeShared<FUnrealCanvasListCutoutsTool>(),
			MakeShared<FUnrealCanvasRemoveCutoutTool>(),
			MakeShared<FUnrealCanvasAddCutoutVariantTool>(),
			MakeShared<FUnrealCanvasSetCutoutActiveVariantTool>(),
		});
	}
}
