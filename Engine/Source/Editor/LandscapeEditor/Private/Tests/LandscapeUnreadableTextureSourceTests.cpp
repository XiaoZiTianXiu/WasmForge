// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#if WITH_EDITOR

#include "Async/Async.h"
#include "CQTest.h"
#include "CoreGlobals.h"
#include "EditorWorldUtils.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "Interfaces/ITargetPlatform.h"
#include "Interfaces/ITargetPlatformManagerModule.h"
#include "Landscape.h"
#include "LandscapeComponent.h"
#include "LandscapeDataAccess.h"
#include "LandscapeEdit.h"
#include "LandscapeEditLayer.h"
#include "LandscapeHeightfieldCollisionComponent.h"
#include "LandscapeLayerInfoObject.h"
#include "LandscapeTextureStorageProvider.h"
#include "Misc/App.h"
#include "ShaderCompiler.h"
#include "Tests/AutomationEditorCommon.h"
#include "TextureCompiler.h"

namespace UE::Landscape::Test
{
	constexpr int32 NumSubsections = 1;
	constexpr int32 SubsectionSizeQuads = 63;
	constexpr int32 SizeVerts = SubsectionSizeQuads * NumSubsections + 1;
	const FName WeightLayerName(TEXT("UnreadableSourceTestLayer"));
	// Each logged message is matched by the first expected error it contains, so these don't overlap
	const TCHAR* const FinalTextureResetMessage = TEXT("is regenerated from the edit layers by the next layer update");
	const TCHAR* const DataLostMessage = TEXT("so that data is lost unless a previous revision of the package is restored");
	const TCHAR* const SourceOnlyResetMessage = TEXT("reset to default data and its resource was left alone");

	// A payload too small for the texture still makes a valid source, but one whose mips fail to lock, as those of a corrupt payload do
	static void MakeTextureSourceUnreadable(FAutomationTestBase& InTest, UTexture2D* InTexture)
	{
		InTest.AddExpectedError(TEXT("Invalid mip size in texture source init"), EAutomationExpectedErrorFlags::Contains, -1);
		InTest.AddExpectedError(TEXT("Mip Data is too small"), EAutomationExpectedErrorFlags::Contains, -1);
		InTest.AddExpectedError(TEXT("contains no miplevels"), EAutomationExpectedErrorFlags::Contains, -1);
		InTest.AddExpectedError(TEXT("Could not calculate the texture hash"), EAutomationExpectedErrorFlags::Contains, -1);
		InTest.AddExpectedError(TEXT("LockMipReadOnly failed in GetMipData"), EAutomationExpectedErrorFlags::Contains, -1);

		// The build started by the import must not read the source while it is replaced
		InTexture->BlockOnAnyAsyncBuild();
		const uint8 TruncatedPayload = 0;
		FTextureSource& Source = InTexture->Source;
		Source.Init(Source.GetSizeX(), Source.GetSizeY(), /*NewNumSlices = */1, Source.GetNumMips(), Source.GetFormat(),
			UE::Serialization::FEditorBulkData::FSharedBufferWithID(FSharedBuffer::Clone(&TruncatedPayload, sizeof(TruncatedPayload))));
		check(Source.IsValid());
	}

	static bool IsTextureSourceReadable(UTexture2D* InTexture)
	{
		if (InTexture->Source.LockMipReadOnly(0) == nullptr)
		{
			return false;
		}
		InTexture->Source.UnlockMip(0);
		return true;
	}

	static TArray64<uint8> GetTopMip(UTexture2D* InTexture)
	{
		TArray64<uint8> MipData;
		InTexture->Source.GetMipData(MipData, 0);
		return MipData;
	}

	static TArray<uint16> GetHeights(UTexture2D* InHeightmap)
	{
		const TArray64<uint8> MipData = GetTopMip(InHeightmap);
		check(!MipData.IsEmpty());
		const FColor* Texels = reinterpret_cast<const FColor*>(MipData.GetData());
		const int32 Stride = InHeightmap->Source.GetSizeX();

		TArray<uint16> Heights;
		Heights.Reserve(SizeVerts * SizeVerts);
		for (int32 Y = 0; Y < SizeVerts; ++Y)
		{
			for (int32 X = 0; X < SizeVerts; ++X)
			{
				const FColor& Texel = Texels[X + Y * Stride];
				Heights.Add(static_cast<uint16>((Texel.R << 8) | Texel.G));
			}
		}
		return Heights;
	}

	static uint16 GetHeight(UTexture2D* InHeightmap, int32 InX, int32 InY)
	{
		return GetHeights(InHeightmap)[InX + InY * SizeVerts];
	}

	static bool AreAllHeightsEqualTo(UTexture2D* InHeightmap, uint16 InHeight)
	{
		for (uint16 Height : GetHeights(InHeightmap))
		{
			if (Height != InHeight)
			{
				return false;
			}
		}
		return true;
	}

	static TArray<FColor> GetTopMipTexels(UTexture2D* InTexture)
	{
		const TArray64<uint8> MipData = GetTopMip(InTexture);
		return TArray<FColor>(reinterpret_cast<const FColor*>(MipData.GetData()), static_cast<int32>(MipData.Num() / sizeof(FColor)));
	}

	static bool AreAllTexelsEqualTo(const TArray<FColor>& InTexels, const FColor& InColor)
	{
		for (const FColor& Texel : InTexels)
		{
			if (Texel != InColor)
			{
				return false;
			}
		}
		return true;
	}

	// Reads the component's heightmap texels from a worker thread tagged as parallel game thread, as the workers of the PCG landscape cache's
	// ParallelFor are. A ParallelFor itself may run its iterations on the game thread, which would make the test pass for the wrong reason.
	// The single component covers its whole heightmap, so this is the top mip
	static TArray<FColor> ReadHeightmapTexelsFromParallelGameThread(ULandscapeComponent* InComponent, bool& bOutReadOnGameThread)
	{
		return Async(EAsyncExecution::Thread, [InComponent, &bOutReadOnGameThread]()
		{
			FTaskTagScope ParallelGameThreadScope(ETaskTag::EParallelGameThread);
			bOutReadOnGameThread = IsInGameThread();
			FLandscapeComponentDataInterface DataInterface(InComponent, /*InMipLevel = */0, /*InWorkOnEditingLayer = */false);
			TArray<FColor> Texels;
			DataInterface.GetHeightmapTextureData(Texels);
			return Texels;
		}).Get();
	}

	// Updates the edit layers until the landscape is up to date, like the editor ticks would (needs a GPU). The first update after an import only
	// initializes the edit layers and their resources
	static void Merge(ALandscape* InLandscape)
	{
		for (int32 Attempt = 0; Attempt < 8; ++Attempt)
		{
			FTextureCompilingManager::Get().FinishAllCompilation();
			if (GShaderCompilingManager != nullptr)
			{
				GShaderCompilingManager->FinishAllCompilation();
			}
			InLandscape->ForceUpdateLayersContent();
			if (InLandscape->IsUpToDate())
			{
				break;
			}
		}
	}

	// Sculpts a 4x4 square through the edit path, as a brush would
	static void SculptEditLayer(ALandscape* InLandscape, UTexture2D* InLayerHeightmap, uint16 InHeight)
	{
		TArray<uint16> SculptedData;
		SculptedData.Init(InHeight, 4 * 4);
		FLandscapeEditDataInterface LandscapeEdit(InLandscape->GetLandscapeInfo());
		LandscapeEdit.SetHeightData(8, 8, 11, 11, SculptedData.GetData(), /*InStride = */0, /*InCalcNormals = */false, nullptr, nullptr, nullptr,
			/*InCreateComponents = */false, InLayerHeightmap, nullptr, /*InUpdateBounds = */false, /*InUpdateCollision = */false, /*InGenerateMips = */false);
	}
}

TEST_CLASS_WITH_FLAGS(LandscapeUnreadableTextureSource, "Editor.Landscape.UnreadableTextureSource", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
{
	TUniquePtr<FScopedEditorWorld> ScopedEditorWorld;
	ALandscape* Landscape = nullptr;
	ULandscapeComponent* Component = nullptr;
	ULandscapeLayerInfoObject* LayerInfo = nullptr;

	BEFORE_EACH()
	{
		using namespace UE::Landscape::Test;

		FWorldInitializationValues InitializationValues = {};
		InitializationValues.CreateWorldPartition(false);
		InitializationValues.EnableWorldPartitionStreaming(false);
		ScopedEditorWorld = FAutomationEditorCommonUtils::CreateScopedEditorWorld(TEXT("Basic"), InitializationValues);
		UWorld* World = ScopedEditorWorld->GetWorld();
		ASSERT_THAT(IsNotNull(World));

		// A slope, so that regenerated or default data is distinguishable from the original data
		TArray<uint16> HeightData;
		HeightData.SetNum(SizeVerts * SizeVerts);
		for (int32 Y = 0; Y < SizeVerts; ++Y)
		{
			for (int32 X = 0; X < SizeVerts; ++X)
			{
				HeightData[X + Y * SizeVerts] = LandscapeDataAccess::GetTexHeight(static_cast<float>(X * 8));
			}
		}
		TMap<FGuid, TArray<uint16>> HeightDataPerLayer;
		HeightDataPerLayer.Add(FGuid(), MoveTemp(HeightData));

		LayerInfo = NewObject<ULandscapeLayerInfoObject>(GetTransientPackage(), NAME_None, RF_Transient);
		LayerInfo->SetLayerName(WeightLayerName, /*bInModify = */false);
		FLandscapeImportLayerInfo ImportLayerInfo(WeightLayerName);
		ImportLayerInfo.LayerInfo = LayerInfo;
		ImportLayerInfo.LayerData.Init(255, SizeVerts * SizeVerts);
		TMap<FGuid, TArray<FLandscapeImportLayerInfo>> MaterialLayerDataPerLayer;
		MaterialLayerDataPerLayer.Add(FGuid(), { ImportLayerInfo });

		Landscape = World->SpawnActor<ALandscape>(FVector::ZeroVector, FRotator::ZeroRotator);
		ASSERT_THAT(IsNotNull(Landscape));
		Landscape->Import(FGuid::NewGuid(), 0, 0, SizeVerts - 1, SizeVerts - 1, NumSubsections, SubsectionSizeQuads, HeightDataPerLayer, nullptr,
			MaterialLayerDataPerLayer, ELandscapeImportAlphamapType::Additive, TArrayView<const FLandscapeLayer>());

		// The edit layers aren't merged here, so that each test starts like a freshly loaded landscape, whose final textures have never been read back
		ASSERT_THAT(AreEqual(1, Landscape->LandscapeComponents.Num()));
		Component = Landscape->LandscapeComponents[0];
		ASSERT_THAT(IsNotNull(Component->GetHeightmap(/*InReturnEditingHeightmap = */false)));
	}

	AFTER_EACH()
	{
		if (Landscape != nullptr)
		{
			Landscape->Destroy();
		}
		// Texture builds reading the unreadable sources must report their errors within the test that expects them
		FTextureCompilingManager::Get().FinishAllCompilation();
		ScopedEditorWorld.Reset();
	}

	TEST_METHOD(UnreadableFinalHeightmap_IsResetWhenRead)
	{
		using namespace UE::Landscape::Test;

		UTexture2D* Heightmap = Component->GetHeightmap(/*InReturnEditingHeightmap = */false);
		MakeTextureSourceUnreadable(*TestRunner, Heightmap);
		ASSERT_THAT(IsFalse(IsTextureSourceReadable(Heightmap)));

		// The first reader resets the texture, and gets default data. Final data is regenerated, so this isn't reported in the map check
		TestRunner->AddExpectedError(FinalTextureResetMessage, EAutomationExpectedErrorFlags::Contains, 1);
		{
			FLandscapeComponentDataInterface DataInterface(Component, /*InMipLevel = */0, /*InWorkOnEditingLayer = */false);
			ASSERT_THAT(AreEqual(static_cast<uint16>(LandscapeDataAccess::MidValue), DataInterface.GetHeight(SizeVerts / 2, SizeVerts / 2)));
		}
		ASSERT_THAT(IsTrue(IsTextureSourceReadable(Heightmap)));
		ASSERT_THAT(IsTrue(AreAllHeightsEqualTo(Heightmap, static_cast<uint16>(LandscapeDataAccess::MidValue))));

		// The next readers work as usual on the default data
		ASSERT_THAT(IsTrue(Component->UpdateCachedBounds(/*bInApproximateBounds = */false)));
		ASSERT_THAT(IsTrue(FMath::IsNearlyZero(Component->CachedLocalBox.GetCenter().Z) && FMath::IsNearlyEqual(Component->CachedLocalBox.GetExtent().Z, 1.0)));
		Component->UpdateCollisionData();
		{
			ULandscapeHeightfieldCollisionComponent* CollisionComponent = Component->GetCollisionComponent();
			ASSERT_THAT(IsNotNull(CollisionComponent));
			const uint16 CollisionHeight = static_cast<const uint16*>(CollisionComponent->CollisionHeightData.LockReadOnly())[0];
			CollisionComponent->CollisionHeightData.Unlock();
			ASSERT_THAT(AreEqual(static_cast<uint16>(LandscapeDataAccess::MidValue), CollisionHeight));
		}
		Component->ComputeLayerHash(/*InReturnEditingHash = */false);
	}

	TEST_METHOD(UnreadableFinalHeightmap_IsNotResetWhenReadFromParallelGameThread)
	{
		using namespace UE::Landscape::Test;

		UTexture2D* Heightmap = Component->GetHeightmap(/*InReturnEditingHeightmap = */false);
		bool bReadOnGameThread = true;
		ASSERT_THAT(IsTrue(ReadHeightmapTexelsFromParallelGameThread(Component, bReadOnGameThread) == GetTopMipTexels(Heightmap)));
		ASSERT_THAT(IsFalse(bReadOnGameThread));
		MakeTextureSourceUnreadable(*TestRunner, Heightmap);

		// A parallel game thread reader gets the default data and leaves the source alone
		const TArray<FColor> Texels = ReadHeightmapTexelsFromParallelGameThread(Component, bReadOnGameThread);
		ASSERT_THAT(IsFalse(bReadOnGameThread));
		ASSERT_THAT(AreEqual(SizeVerts * SizeVerts, Texels.Num()));
		ASSERT_THAT(IsTrue(AreAllTexelsEqualTo(Texels, LandscapeDataAccess::GetDefaultPackedHeightColor())));
		ASSERT_THAT(IsFalse(IsTextureSourceReadable(Heightmap)));

		// The next game thread reader resets it, and gets the same default data
		TestRunner->AddExpectedError(FinalTextureResetMessage, EAutomationExpectedErrorFlags::Contains, 1);
		{
			FLandscapeComponentDataInterface DataInterface(Component, /*InMipLevel = */0, /*InWorkOnEditingLayer = */false);
			TArray<FColor> GameThreadTexels;
			DataInterface.GetHeightmapTextureData(GameThreadTexels);
			ASSERT_THAT(IsTrue(GameThreadTexels == Texels));
		}
		ASSERT_THAT(IsTrue(IsTextureSourceReadable(Heightmap)));
		ASSERT_THAT(IsTrue(AreAllHeightsEqualTo(Heightmap, static_cast<uint16>(LandscapeDataAccess::MidValue))));
	}

	TEST_METHOD(UnreadableWeightmap_IsResetWhenLocked)
	{
		using namespace UE::Landscape::Test;

		// Without a GPU, the final weightmaps aren't merged and the imported weights only exist in the edit layer
		const ULandscapeEditLayerBase* EditLayer = Landscape->GetEditLayerConst(0);
		ASSERT_THAT(IsNotNull(EditLayer));
		const TArray<UTexture2D*>& FinalWeightmaps = Component->GetWeightmapTextures(/*InReturnEditingWeightmap = */false);
		const bool bIsFinalData = !FinalWeightmaps.IsEmpty();
		const TArray<UTexture2D*>& Weightmaps = bIsFinalData ? FinalWeightmaps : Component->GetWeightmapTextures(EditLayer->GetGuid());
		ASSERT_THAT(IsFalse(Weightmaps.IsEmpty()));
		UTexture2D* Weightmap = Weightmaps[0];
		MakeTextureSourceUnreadable(*TestRunner, Weightmap);

		TestRunner->AddExpectedError(bIsFinalData ? FinalTextureResetMessage : DataLostMessage, EAutomationExpectedErrorFlags::Contains, 1);
		if (!bIsFinalData)
		{
			Landscape->SetEditingLayer(EditLayer->GetGuid());
		}
		FLandscapeComponentDataInterface DataInterface(Component, /*InMipLevel = */0, /*InWorkOnEditingLayer = */false);
		TArray<uint8> Weights;
		ASSERT_THAT(IsTrue(DataInterface.GetWeightmapTextureData(LayerInfo, Weights, /*bInUseEditingWeightmap = */!bIsFinalData)));
		ASSERT_THAT(IsFalse(Weights.IsEmpty()));
		ASSERT_THAT(AreEqual(0, static_cast<int32>(Weights[0])));
		ASSERT_THAT(IsTrue(IsTextureSourceReadable(Weightmap)));
	}

	TEST_METHOD(UnreadableFinalHeightmap_CookStoresDefaultData)
	{
		using namespace UE::Landscape::Test;

		ITargetPlatform* TargetPlatform = GetTargetPlatformManagerRef().GetRunningTargetPlatform();
		ASSERT_THAT(IsNotNull(TargetPlatform));

		UTexture2D* Heightmap = Component->GetHeightmap(/*InReturnEditingHeightmap = */false);
		MakeTextureSourceUnreadable(*TestRunner, Heightmap);

		// Installs the heightmap storage provider, which compresses the heightmap from its source mips
		TestRunner->AddExpectedError(SourceOnlyResetMessage, EAutomationExpectedErrorFlags::Contains, 1);
		Landscape->BeginCacheForCookedPlatformData(TargetPlatform);

		ASSERT_THAT(IsNotNull(Heightmap->GetAssetUserDataOfClass(ULandscapeTextureStorageProviderFactory::StaticClass())));
		ASSERT_THAT(IsTrue(IsTextureSourceReadable(Heightmap)));
		ASSERT_THAT(IsTrue(AreAllHeightsEqualTo(Heightmap, static_cast<uint16>(LandscapeDataAccess::MidValue))));
	}

	TEST_METHOD(UnreadableEditLayerHeightmap_IsResetAndReportedWhenEdited)
	{
		using namespace UE::Landscape::Test;

		const ULandscapeEditLayerBase* EditLayer = Landscape->GetEditLayerConst(0);
		ASSERT_THAT(IsNotNull(EditLayer));
		UTexture2D* LayerHeightmap = Component->GetHeightmap(EditLayer->GetGuid());
		ASSERT_THAT(IsNotNull(LayerHeightmap));
		MakeTextureSourceUnreadable(*TestRunner, LayerHeightmap);

		// The stroke finds the texture, which is reset and reported once (in the map check, mirrored to the log).
		// The stroke then applies to the default data
		TestRunner->AddExpectedError(DataLostMessage, EAutomationExpectedErrorFlags::Contains, 1);
		const uint16 SculptedHeight = LandscapeDataAccess::GetTexHeight(100.0f);
		SculptEditLayer(Landscape, LayerHeightmap, SculptedHeight);
		ASSERT_THAT(IsTrue(IsTextureSourceReadable(LayerHeightmap)));
		ASSERT_THAT(AreEqual(SculptedHeight, GetHeight(LayerHeightmap, 9, 9)));
		ASSERT_THAT(AreEqual(static_cast<uint16>(LandscapeDataAccess::MidValue), GetHeight(LayerHeightmap, 20, 20)));

		// A second stroke on the reset texture reports nothing: the expected error count above is exactly one
		SculptEditLayer(Landscape, LayerHeightmap, SculptedHeight);
		ASSERT_THAT(IsTrue(LayerHeightmap->GetPackage()->IsDirty()));
	}

	TEST_METHOD(UnreadableFinalHeightmap_IsRegeneratedByMerge)
	{
		using namespace UE::Landscape::Test;
		if (!FApp::CanEverRender())
		{
			TestRunner->AddInfo(TEXT("Skipped: regenerating needs the edit layer merge, which needs a GPU."));
			return;
		}

		const ULandscapeEditLayerBase* EditLayer = Landscape->GetEditLayerConst(0);
		ASSERT_THAT(IsNotNull(EditLayer));
		UTexture2D* Heightmap = Component->GetHeightmap(/*InReturnEditingHeightmap = */false);
		const TArray<uint16> LayerHeights = GetHeights(Component->GetHeightmap(EditLayer->GetGuid()));
		MakeTextureSourceUnreadable(*TestRunner, Heightmap);
		const FTextureResource* ResourceBeforeMerge = Heightmap->GetResource();
		ASSERT_THAT(IsNotNull(ResourceBeforeMerge));

		// The readback of the merged data finds the texture, resets its source and writes the merged data to it. The resource already holds
		// that data, so it isn't rebuilt
		TestRunner->AddExpectedError(SourceOnlyResetMessage, EAutomationExpectedErrorFlags::Contains, 1);
		Merge(Landscape);
		ASSERT_THAT(IsTrue(IsTextureSourceReadable(Heightmap)));
		ASSERT_THAT(IsTrue(LayerHeights == GetHeights(Heightmap)));
		ASSERT_THAT(AreEqual(ResourceBeforeMerge, Heightmap->GetResource()));
	}

	TEST_METHOD(UnreadableFinalHeightmap_ResetAfterMerge_IsRegeneratedByNextMerge)
	{
		using namespace UE::Landscape::Test;
		if (!FApp::CanEverRender())
		{
			TestRunner->AddInfo(TEXT("Skipped: regenerating needs the edit layer merge, which needs a GPU."));
			return;
		}

		const ULandscapeEditLayerBase* EditLayer = Landscape->GetEditLayerConst(0);
		ASSERT_THAT(IsNotNull(EditLayer));
		UTexture2D* Heightmap = Component->GetHeightmap(/*InReturnEditingHeightmap = */false);
		Merge(Landscape);
		const TArray<uint16> LayerHeights = GetHeights(Component->GetHeightmap(EditLayer->GetGuid()));
		ASSERT_THAT(IsTrue(LayerHeights == GetHeights(Heightmap)));
		MakeTextureSourceUnreadable(*TestRunner, Heightmap);

		// The readback wrote this data before and skips data it already wrote, unless the reset forgets it
		TestRunner->AddExpectedError(FinalTextureResetMessage, EAutomationExpectedErrorFlags::Contains, 1);
		{
			FLandscapeComponentDataInterface DataInterface(Component, /*InMipLevel = */0, /*InWorkOnEditingLayer = */false);
		}
		ASSERT_THAT(IsTrue(AreAllHeightsEqualTo(Heightmap, static_cast<uint16>(LandscapeDataAccess::MidValue))));
		ASSERT_THAT(IsFalse(Landscape->IsUpToDate()));
		Merge(Landscape);
		ASSERT_THAT(IsTrue(LayerHeights == GetHeights(Heightmap)));
	}

	TEST_METHOD(UnreadableFinalHeightmapWithoutResource_IsRebuiltAndRegenerated)
	{
		using namespace UE::Landscape::Test;
		if (!FApp::CanEverRender())
		{
			TestRunner->AddInfo(TEXT("Skipped: edit layer updates need a GPU."));
			return;
		}

		// Rebuilding the resource of an unreadable source fails when it isn't in the DDC. The update finds the texture without a resource, resets it and
		// rebuilds it before rendering, rather than rendering without it
		const ULandscapeEditLayerBase* EditLayer = Landscape->GetEditLayerConst(0);
		ASSERT_THAT(IsNotNull(EditLayer));
		UTexture2D* Heightmap = Component->GetHeightmap(/*InReturnEditingHeightmap = */false);
		const TArray<uint16> LayerHeights = GetHeights(Component->GetHeightmap(EditLayer->GetGuid()));
		MakeTextureSourceUnreadable(*TestRunner, Heightmap);
		Heightmap->UpdateResource();
		FTextureCompilingManager::Get().FinishCompilation({ Heightmap });
		ASSERT_THAT(IsNull(Heightmap->GetResource()));

		TestRunner->AddExpectedError(FinalTextureResetMessage, EAutomationExpectedErrorFlags::Contains, 1);
		Merge(Landscape);
		ASSERT_THAT(IsNotNull(Heightmap->GetResource()));
		ASSERT_THAT(IsTrue(IsTextureSourceReadable(Heightmap)));
		ASSERT_THAT(IsTrue(LayerHeights == GetHeights(Heightmap)));
	}

	TEST_METHOD(UnreadableEditLayerHeightmap_FinalDataIsRegeneratedFromDefaultData)
	{
		using namespace UE::Landscape::Test;
		if (!FApp::CanEverRender())
		{
			TestRunner->AddInfo(TEXT("Skipped: edit layer updates need a GPU."));
			return;
		}

		const ULandscapeEditLayerBase* EditLayer = Landscape->GetEditLayerConst(0);
		ASSERT_THAT(IsNotNull(EditLayer));
		UTexture2D* LayerHeightmap = Component->GetHeightmap(EditLayer->GetGuid());
		UTexture2D* Heightmap = Component->GetHeightmap(/*InReturnEditingHeightmap = */false);
		Merge(Landscape);
		ASSERT_THAT(IsFalse(AreAllHeightsEqualTo(Heightmap, static_cast<uint16>(LandscapeDataAccess::MidValue))));
		MakeTextureSourceUnreadable(*TestRunner, LayerHeightmap);

		// The reset rebuilds the resource from the default data and requests an update of the component
		TestRunner->AddExpectedError(DataLostMessage, EAutomationExpectedErrorFlags::Contains, 1);
		Landscape->SetEditingLayer(EditLayer->GetGuid());
		{
			FLandscapeComponentDataInterface DataInterface(Component, /*InMipLevel = */0, /*InWorkOnEditingLayer = */true);
			ASSERT_THAT(AreEqual(static_cast<uint16>(LandscapeDataAccess::MidValue), DataInterface.GetHeight(SizeVerts / 2, SizeVerts / 2)));
		}
		Landscape->SetEditingLayer();
		ASSERT_THAT(IsTrue(IsTextureSourceReadable(LayerHeightmap)));
		ASSERT_THAT(IsFalse(Landscape->IsUpToDate()));
		Merge(Landscape);
		ASSERT_THAT(IsTrue(Landscape->IsUpToDate()));
		ASSERT_THAT(IsTrue(AreAllHeightsEqualTo(Heightmap, static_cast<uint16>(LandscapeDataAccess::MidValue))));
	}
};

#endif // WITH_EDITOR

#endif // WITH_DEV_AUTOMATION_TESTS
