// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "HolePunch/UnrealCanvasPunchStill.h"

#include "AdvancedPreviewScene.h"
#include "Cache/UnrealCanvasAssetConversionCache.h"
#include "CanvasTypes.h"
#include "Components/PrimitiveComponent.h"
#include "Containers/Ticker.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "DummyViewport.h"
#include "Editor.h"
#include "EditorViewportClient.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture.h"
#include "Engine/World.h"
#include "HAL/PlatformTime.h"
#include "HolePunch/UnrealCanvasHolePunchBinding.h"
#include "HolePunch/UnrealCanvasHolePunchViewport.h"
#include "HolePunch/UnrealCanvasPunchContentHandler.h"
#include "HolePunch/UnrealCanvasPunchFrameCapture.h"
#include "HolePunch/UnrealCanvasPunchFraming.h"
#include "HolePunch/UnrealCanvasPunchPreviewScene.h"
#include "MaterialShared.h"
#include "Materials/MaterialInterface.h"
#include "Misc/App.h"
#include "Misc/CoreDelegates.h"
#include "Misc/Paths.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "RenderingThread.h"
#include "RHIGlobals.h"
#include "RHIShaderPlatform.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "UnrealEngine.h"
#include "UObject/SoftObjectPath.h"
#include "UObject/WeakObjectPtr.h"
#include "Viewports.h"

DEFINE_LOG_CATEGORY_STATIC(LogUnrealCanvasPunchStill, Log, All);

namespace PunchFraming = UE::UnrealCanvas::PunchFraming;

bool FUnrealCanvasPunchStillRequest::Parse(const FString& Json, FUnrealCanvasPunchStillRequest& Out)
{
	TSharedPtr<FJsonObject> Object;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Json);
	if (!FJsonSerializer::Deserialize(Reader, Object) || !Object.IsValid())
	{
		return false;
	}
	Out = FUnrealCanvasPunchStillRequest();
	Object->TryGetStringField(TEXT("view"), Out.View);
	Object->TryGetStringField(TEXT("file"), Out.File);
	Object->TryGetStringField(TEXT("hash"), Out.Hash);
	Object->TryGetStringField(TEXT("src"), Out.SrcFile);
	Object->TryGetBoolField(TEXT("recenter"), Out.bRecenter);
	// Cache keys are lowercase hex.
	Out.Hash.ToLowerInline();

	double Width = 0.0;
	double Height = 0.0;
	if (Object->TryGetNumberField(TEXT("w"), Width) && Object->TryGetNumberField(TEXT("h"), Height)
		&& FMath::IsFinite(Width) && FMath::IsFinite(Height) && Width > 0.0 && Height > 0.0)
	{
		const int32 MaxSize = UE::UnrealCanvas::PunchStill::MaxSize;
		const int32 MinSize = UE::UnrealCanvas::PunchStill::MinSize;
		const double Scale = FMath::Min(1.0, double(MaxSize) / FMath::Max(Width, Height));
		Out.Size = FIntPoint(
			FMath::Max(MinSize, FMath::RoundToInt32(Width * Scale)),
			FMath::Max(MinSize, FMath::RoundToInt32(Height * Scale)));
	}
	Out.Light = FUnrealCanvasPunchLight::Parse(*Object);
	return !Out.View.IsEmpty() && !Out.File.IsEmpty();
}

FString FUnrealCanvasPunchStillRequest::GetKey() const
{
	const FString LightKey = Light.IsSet()
		? FString::Printf(TEXT("%g,%g,%g,%d"), Light->Key.Intensity, Light->Key.Yaw, Light->Key.Pitch, Light->bFloor ? 1 : 0)
		: FString();
	return FString::Printf(TEXT("%s|%s|%s|%s|%d|%dx%d|%s"), *View, *File, *Hash, *SrcFile, bRecenter ? 1 : 0, Size.X, Size.Y, *LightKey);
}

namespace UE::UnrealCanvas::PunchStill::Private
{
	/** Frames drawn with nothing left to compile or stream before the still is taken: temporal AA converges over
	 *  them. */
	static constexpr int32 SettledFramesToCapture = 12;
	/** And for at least this long, as the punch keeps drawing new content for its first second: Nanite pages and a
	 *  splat's GPU data stream in over frames that nothing here can ask about. */
	static constexpr double MinSettledSeconds = 1.0;
	/** The longest a still waits for its content to compile and stream. Then it is taken as it is. */
	static constexpr double MaxSettleSeconds = 20.0;
	/** The longest a conversion is waited out. A large mesh converts in tens of seconds. */
	static constexpr double MaxConversionSeconds = 600.0;
	/** How long the preview scene stays up with nothing to render, for the rest of a batch (a drop of several files). */
	static constexpr double IdleSceneSeconds = 10.0;

	/** The textures Material draws with on Platform at the material quality in use: another quality level's or
	 *  platform's would be held resident and waited on for nothing. */
	static TArray<UTexture*> GetDrawnTextures(const UMaterialInterface& Material, EShaderPlatform Platform)
	{
		TArray<UTexture*> Textures;
		Material.GetUsedTextures(Textures, GetCachedScalabilityCVars().MaterialQualityLevel, Platform);
		return Textures;
	}

	/** The punch's preview scene (FUnrealCanvasPunchPreviewScene, the same profile), noting the primitives the content
	 *  handlers add to it: what a still waits on to compile and stream. */
	class FStillScene final : public FUnrealCanvasPunchPreviewScene
	{
	public:
		virtual void AddComponent(UActorComponent* Component, const FTransform& LocalToWorld, bool bAttachToRoot = false) override
		{
			FUnrealCanvasPunchPreviewScene::AddComponent(Component, LocalToWorld, bAttachToRoot);
			if (UPrimitiveComponent* Primitive = Cast<UPrimitiveComponent>(Component))
			{
				ContentComponents.Add(Primitive);
			}
		}

		/** The scene keeps these alive; weak so a component the scene drops is skipped. */
		TArray<TWeakObjectPtr<UPrimitiveComponent>> ContentComponents;
	};

	/** Draws the still scene the way the punch's viewport client draws its own: the same view family, exposure, FOV
	 *  and background, without the editor's overlays. It is never visible, so the editor never ticks it. */
	class FStillViewportClient final : public FEditorViewportClient
	{
	public:
		explicit FStillViewportClient(FAdvancedPreviewScene* InScene)
			: FEditorViewportClient(nullptr, InScene, TWeakPtr<SEditorViewport>())
		{
			// As the punch's: a view family drawn as realtime keeps temporal history from one frame to the next.
			SetRealtime(true);
			ExposureSettings.bFixed = true;
			ExposureSettings.FixedEV100 = PunchFraming::FixedEV100;
			bDrawAxes = false;
			ShowWidget(false);
		}

		virtual FLinearColor GetBackgroundColor() const override
		{
			return UUnrealCanvasHolePunchBinding::PunchBackgroundColor();
		}

		/** Frames Shown as a punch that shows it first frames it: mesh content from the front, a splat from the
		 *  editor's default angle, either farther in a picture that sees less than its FOV one way. */
		void FrameContent(const IUnrealCanvasPunchContentHandler& Shown, const FIntPoint& Size)
		{
			const FBoxSphereBounds Bounds = Shown.GetVisibleBounds();
			ViewFOV = PunchFraming::GetFOV();
			SetViewRotation(Shown.WantsSplatEnvironment() ? EditorViewportDefs::DefaultPerspectiveViewRotation : PunchFraming::FrontView);
			SetLookAtLocation(Bounds.Origin);
			SetViewLocationForOrbiting(Bounds.Origin,
				PunchFraming::OrbitDistance(Bounds, Shown.GetFramingDistanceMultiplier(), PunchFraming::ViewFit(Size, AspectRatio)));
		}
	};

	/** The offscreen target the still client draws into. FViewport keeps its render resource protected, so only a
	 *  subclass can initialize and release it. */
	class FStillViewport final : public FDummyViewport
	{
	public:
		static TUniquePtr<FStillViewport> Create(const TSharedRef<FStillViewportClient>& InClient, const FIntPoint& Size)
		{
			TUniquePtr<FStillViewport> Viewport(new FStillViewport());
			Viewport->SetViewportClient(InClient);
			Viewport->SetInitialSize(Size);
			BeginInitResource(Viewport.Get());
			return Viewport;
		}

		/** FDummyViewport's destructor drops the client without telling it (its Create never associates the two), so
		 *  the client would keep a pointer to this viewport, which its own destructor refuses. */
		virtual ~FStillViewport() override
		{
			SetViewportClient(TStrongPtrVariant<FViewportClient>(nullptr));
		}

		/** Deleted only after the render thread has run the release (FlushRenderingCommands). */
		void BeginRelease()
		{
			BeginReleaseResource(this);
		}
	};

	static TSharedRef<FJsonObject> MakeCameraJson(const FVector& Location, const FRotator& Rotation, const FVector& LookAt)
	{
		const auto Triple = [](double X, double Y, double Z) -> TArray<TSharedPtr<FJsonValue>>
		{
			return { MakeShared<FJsonValueNumber>(X), MakeShared<FJsonValueNumber>(Y), MakeShared<FJsonValueNumber>(Z) };
		};
		const TSharedRef<FJsonObject> Camera = MakeShared<FJsonObject>();
		Camera->SetArrayField(TEXT("loc"), Triple(Location.X, Location.Y, Location.Z));
		Camera->SetArrayField(TEXT("rot"), Triple(Rotation.Pitch, Rotation.Yaw, Rotation.Roll));
		Camera->SetArrayField(TEXT("look"), Triple(LookAt.X, LookAt.Y, LookAt.Z));
		return Camera;
	}

	static FString ToJson(const TSharedRef<FJsonObject>& Object)
	{
		FString Out;
		const TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer =
			TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Out);
		FJsonSerializer::Serialize(Object, Writer);
		return Out;
	}

	static FString MakeErrorJson(const FString& Reason)
	{
		const TSharedRef<FJsonObject> Error = MakeShared<FJsonObject>();
		Error->SetStringField(TEXT("error"), Reason);
		return ToJson(Error);
	}

	static UUnrealCanvasAssetConversionCache* GetCache()
	{
		return GEditor ? GEditor->GetEditorSubsystem<UUnrealCanvasAssetConversionCache>() : nullptr;
	}

	class FRenderer final : public TSharedFromThis<FRenderer>
	{
	public:
		FRenderer()
			: FrameCapture(MakeUnique<FUnrealCanvasPunchFrameCapture>())
		{
		}

		~FRenderer()
		{
			FTSTicker::RemoveTicker(TickHandle);
			if (UUnrealCanvasAssetConversionCache* Cache = GetCache())
			{
				Cache->OnEntryReady.Remove(EntryReadyHandle);
			}
			TArray<FJob> Waiting = MoveTemp(Queue);
			for (FJob& Job : Waiting)
			{
				Answer(Job, MakeErrorJson(TEXT("Unreal is closing.")));
			}
			ReleaseScene();
		}

		/** After construction: the conversion cache calls back through a weak pointer. */
		void Init()
		{
			if (UUnrealCanvasAssetConversionCache* Cache = GetCache())
			{
				EntryReadyHandle = Cache->OnEntryReady.AddSP(this, &FRenderer::HandleEntryReady);
			}
		}

		void Add(const FUnrealCanvasPunchStillRequest& Request, TFunction<void(const FString&)> Done)
		{
			const FString Key = Request.GetKey();
			if (FJob* Existing = Queue.FindByPredicate([&Key](const FJob& Job) { return Job.Key == Key; }))
			{
				Existing->Waiters.Add(MoveTemp(Done));
				return;
			}
			FJob& Job = Queue.AddDefaulted_GetRef();
			Job.Key = Key;
			Job.Request = Request;
			Job.Waiters.Add(MoveTemp(Done));
			if (!TickHandle.IsValid())
			{
				TickHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateSP(this, &FRenderer::Tick));
			}
		}

	private:
		struct FJob
		{
			FString Key;
			FUnrealCanvasPunchStillRequest Request;
			TArray<TFunction<void(const FString&)>> Waiters;
		};

		enum class EPhase : uint8
		{
			Idle,
			Converting,
			Settling,
			Capturing,
		};

		static void Answer(FJob& Job, const FString& Json)
		{
			for (TFunction<void(const FString&)>& Waiter : Job.Waiters)
			{
				Waiter(Json);
			}
		}

		bool Tick(float /*DeltaSeconds*/)
		{
			const double Now = FPlatformTime::Seconds();
			switch (Phase)
			{
			case EPhase::Idle:
				if (!Queue.IsEmpty())
				{
					Start();
				}
				else if (Scene.IsValid() && Now - IdleSince > IdleSceneSeconds)
				{
					ReleaseScene();
				}
				break;
			case EPhase::Converting:
				if (bResolveAgain)
				{
					Start();
				}
				else if (Now - PhaseStartedAt > MaxConversionSeconds)
				{
					Fail(TEXT("Unreal took too long to import this."));
				}
				break;
			case EPhase::Settling:
				Settle(Now);
				break;
			case EPhase::Capturing:
				break;
			}

			const bool bBusy = Phase != EPhase::Idle || !Queue.IsEmpty() || Scene.IsValid();
			if (!bBusy)
			{
				TickHandle.Reset();
			}
			return bBusy;
		}

		/** Resolves the front request's content as the punch resolves a rect's. */
		void Start()
		{
			bResolveAgain = false;
			PhaseStartedAt = FPlatformTime::Seconds();
			const FUnrealCanvasPunchStillRequest& Request = Queue[0].Request;
			if (Request.View == TEXT("uasset"))
			{
				// The reference loads where it exists. Imported into another project, the artifact behind it
				// serves from the conversion cache.
				if (UObject* Referenced = FSoftObjectPath(Request.File).TryLoad(); Referenced && Show(Referenced, {}))
				{
					return;
				}
				const FUnrealCanvasConversionKindDesc* SourceKind =
					UUnrealCanvasAssetConversionCache::FindConversionKindForExtension(FPaths::GetExtension(Request.SrcFile));
				if (!SourceKind || Request.SrcFile.IsEmpty())
				{
					Fail(TEXT("This asset is not in this project."));
					return;
				}
				Resolve(*SourceKind, Request.SrcFile, Request.Hash);
				return;
			}
			const FUnrealCanvasConversionKindDesc* Kind = UUnrealCanvasAssetConversionCache::FindConversionKind(Request.View);
			if (!Kind)
			{
				Fail(FString::Printf(TEXT("Unreal cannot show '%s' content."), *Request.View));
				return;
			}
			Resolve(*Kind, Request.File, Request.Hash);
		}

		void Resolve(const FUnrealCanvasConversionKindDesc& Kind, const FString& File, const FString& Hash)
		{
			if (!UUnrealCanvasAssetConversionCache::IsValidArtifactHash(Hash))
			{
				// A file outside the blob store (an upload never run): a kind with a transient import shows it, as
				// the punch does.
				FString Error;
				UObject* Transient = Kind.TransientImport ? Kind.TransientImport(File, Error) : nullptr;
				if (!Transient || !Show(Transient, {}))
				{
					Fail(Error.IsEmpty() ? FString(TEXT("This file has no content hash.")) : Error);
				}
				return;
			}
			UUnrealCanvasAssetConversionCache* Cache = GetCache();
			if (!Cache)
			{
				Fail(TEXT("The conversion cache is unavailable."));
				return;
			}
			const FString Key = UUnrealCanvasAssetConversionCache::MakeKey(Hash, Kind.Recipe);
			FSoftObjectPath Primary;
			switch (Cache->ResolveOrEnqueue(Kind.Kind, File, Hash, Primary))
			{
			case UUnrealCanvasAssetConversionCache::EResolve::Hit:
				ShowEntry(*Cache, Key, Primary);
				break;
			case UUnrealCanvasAssetConversionCache::EResolve::Pending:
				Phase = EPhase::Converting;
				PendingKey = Key;
				UE_LOGF(LogUnrealCanvasPunchStill, Log, "still: converting %ls", *Key);
				break;
			case UUnrealCanvasAssetConversionCache::EResolve::Rejected:
				// Nothing was queued, so OnEntryReady will never come.
				Fail(TEXT("Unreal cannot import this file."));
				break;
			}
		}

		void HandleEntryReady(const FString& Key, bool bSuccess, const FSoftObjectPath& Primary)
		{
			if (Phase != EPhase::Converting || Key != PendingKey)
			{
				return;
			}
			PendingKey.Reset();
			UUnrealCanvasAssetConversionCache* Cache = GetCache();
			if (!bSuccess || !Cache)
			{
				Fail(TEXT("Unreal could not import this file."));
				return;
			}
			ShowEntry(*Cache, Key, Primary);
		}

		/** A converted entry, with the other parts of its import, healed as the punch heals one. */
		void ShowEntry(UUnrealCanvasAssetConversionCache& Cache, const FString& Key, const FSoftObjectPath& Primary)
		{
			UObject* Asset = Primary.TryLoad();
			TArray<UStaticMesh*> Meshes;
			const bool bPartsLoaded = Cache.LoadEntryMeshParts(Key, Meshes);
			if (Asset && bPartsLoaded && Show(Asset, TArray<UObject*>(Meshes)))
			{
				return;
			}
			if (Cache.IsMountSettling())
			{
				// The load raced a mount registered this frame. The entry is fine: try again next tick.
				Phase = EPhase::Converting;
				bResolveAgain = true;
				return;
			}
			FString Hash;
			FString Recipe;
			const bool bLoadFailed = !Asset || !bPartsLoaded;
			if (bLoadFailed && !bHealed && Key.Split(TEXT("_"), &Hash, &Recipe))
			{
				// A package this engine cannot read (a newer one wrote it): drop the entry and convert again, once.
				Cache.NotifyLoadFailed(Hash, Recipe);
				bHealed = true;
				Phase = EPhase::Converting;
				bResolveAgain = true;
				return;
			}
			Fail(bLoadFailed ? TEXT("Unreal could not load this content.") : TEXT("Unreal has no viewer for this content."));
		}

		/** Shows Asset through the first content handler that takes it, framed, and starts settling. */
		bool Show(UObject* Asset, TConstArrayView<UObject*> Parts)
		{
			EnsureScene();
			IUnrealCanvasPunchContentHandler* Chosen = nullptr;
			for (const TSharedPtr<IUnrealCanvasPunchContentHandler>& Handler : Handlers)
			{
				if (!Chosen && Handler->CanApply(Asset))
				{
					Chosen = Handler.Get();
				}
			}
			if (!Chosen)
			{
				return false;
			}
			for (const TSharedPtr<IUnrealCanvasPunchContentHandler>& Handler : Handlers)
			{
				if (Handler.Get() != Chosen)
				{
					Handler->Hide();
				}
			}
			const FUnrealCanvasPunchStillRequest& Request = Queue[0].Request;
			Chosen->SetRecentered(Request.bRecenter);
			Chosen->ApplyParts(Asset, Parts);
			// Lit as the punch lights it: the page's light, else the profile's. The HDRI backdrop never shows in the
			// punch, only its lighting.
			Scene->SetKeyLight(Request.Light.IsSet() ? TOptional<FUnrealCanvasPunchKeyLight>(Request.Light->Key) : TOptional<FUnrealCanvasPunchKeyLight>());
			Scene->SetFloor(Request.Light, Chosen->WantsSplatEnvironment());
			Scene->SetEnvironmentVisibility(false, /*bDirect*/ true);

			EnsureViewport(Request.Size);
			Client->FrameContent(*Chosen, Request.Size);
			PrepareContent();
			Phase = EPhase::Settling;
			PhaseStartedAt = FPlatformTime::Seconds();
			SettledFrames = 0;
			UE_LOGF(LogUnrealCanvasPunchStill, Log, "still: showing %ls (%ls) at %dx%d",
				*Asset->GetName(), *Asset->GetClass()->GetName(), Request.Size.X, Request.Size.Y);
			return true;
		}

		void ForEachContentMaterial(TFunctionRef<void(UMaterialInterface&)> Visit) const
		{
			for (const TWeakObjectPtr<UPrimitiveComponent>& Weak : Scene->ContentComponents)
			{
				const UPrimitiveComponent* Component = Weak.Get();
				if (!Component || !Component->IsVisible())
				{
					continue;
				}
				TArray<UMaterialInterface*> Materials;
				Component->GetUsedMaterials(Materials);
				for (UMaterialInterface* Material : Materials)
				{
					if (Material)
					{
						Visit(*Material);
					}
				}
			}
		}

		/** What the preview world renders with: the editor's preview platform when it previews another one. */
		EShaderPlatform GetShaderPlatform() const
		{
			return GShaderPlatformForFeatureLevel[Scene->GetWorld()->GetFeatureLevel()];
		}

		/** Asks for the shown content's shaders first and its textures at full resolution, as a thumbnail does. */
		void PrepareContent()
		{
			const EShaderPlatform Platform = GetShaderPlatform();
			ForEachContentMaterial([Platform](UMaterialInterface& Material)
			{
				FMaterialResource* Resource = Material.GetMaterialResource(Platform);
				if (Resource && !Resource->IsGameThreadShaderMapComplete())
				{
					Resource->SubmitCompileJobs_GameThread(EShaderCompileJobPriority::High);
				}
				for (UTexture* Texture : GetDrawnTextures(Material, Platform))
				{
					// A texture something else already holds resident keeps that request: setting this one
					// would end a longer one early, or drop its cinematic mips.
					if (Texture && !Texture->ShouldMipLevelsBeForcedResident())
					{
						Texture->SetForceMipLevelsToBeResident(MaxSettleSeconds);
					}
				}
			});
		}

		/** Nothing shown is still compiling (meshes, shaders, textures) or streaming in: what it draws now is final. */
		bool IsContentSettled() const
		{
			for (const TWeakObjectPtr<UPrimitiveComponent>& Weak : Scene->ContentComponents)
			{
				const UPrimitiveComponent* Component = Weak.Get();
				if (Component && Component->IsVisible() && Component->IsCompiling())
				{
					return false;
				}
			}
			bool bSettled = true;
			const EShaderPlatform Platform = GetShaderPlatform();
			ForEachContentMaterial([&bSettled, Platform](UMaterialInterface& Material)
			{
				const FMaterialResource* Resource = Material.GetMaterialResource(Platform);
				if (Material.IsCompiling() || (Resource && !Resource->IsCompilationFinished()))
				{
					bSettled = false;
					return;
				}
				for (UTexture* Texture : GetDrawnTextures(Material, Platform))
				{
					// A virtual texture streams its pages per view and never reports itself streamed in.
					if (Texture && (Texture->IsCompiling() || (!Texture->IsCurrentlyVirtualTextured() && !Texture->IsFullyStreamedIn())))
					{
						bSettled = false;
					}
				}
			});
			return bSettled;
		}

		void Settle(double Now)
		{
			DrawFrame();
			if (!IsContentSettled())
			{
				SettledFrames = 0;
			}
			else if (SettledFrames++ == 0)
			{
				SettledSince = Now;
			}
			const bool bSettled = SettledFrames >= SettledFramesToCapture && Now - SettledSince >= MinSettledSeconds;
			const bool bTimedOut = Now - PhaseStartedAt > MaxSettleSeconds;
			if (bSettled || bTimedOut)
			{
				if (!bSettled)
				{
					UE_LOGF(LogUnrealCanvasPunchStill, Warning, "still: content still compiling or streaming after %.0f s, taken as it is", MaxSettleSeconds);
				}
				Capture();
			}
		}

		/** One frame per tick: the view state carries temporal AA's history from one to the next. */
		void DrawFrame()
		{
			UWorld* World = Scene->GetWorld();
			FCanvas Canvas(Viewport.Get(), nullptr, World, World->GetFeatureLevel());
			Client->Draw(Viewport.Get(), &Canvas);
			Canvas.Flush_GameThread();
		}

		void Capture()
		{
			Phase = EPhase::Capturing;
			const FStillViewport* Target = Viewport.Get();
			const TWeakPtr<FRenderer> WeakThis = AsShared();
			// The viewport is released through the render thread, after the copy this queues.
			FrameCapture->Request(
				[Target]() -> FRHITexture* { return Target->GetRenderTargetTexture().GetReference(); },
				[WeakThis](const FString& Image)
				{
					if (const TSharedPtr<FRenderer> Pinned = WeakThis.Pin())
					{
						Pinned->HandleCaptured(Image);
					}
				});
		}

		void HandleCaptured(const FString& Image)
		{
			if (Phase != EPhase::Capturing)
			{
				return;
			}
			if (Image.IsEmpty())
			{
				Fail(TEXT("Unreal could not read the picture back."));
				return;
			}
			const TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
			Result->SetStringField(TEXT("image"), Image);
			Result->SetObjectField(TEXT("camera"), MakeCameraJson(Client->GetViewLocation(), Client->GetViewRotation(), Client->GetLookAtLocation()));
			Finish(ToJson(Result));
		}

		void Fail(const FString& Reason)
		{
			UE_LOGF(LogUnrealCanvasPunchStill, Warning, "still of %ls not rendered: %ls", *Queue[0].Request.File, *Reason);
			Finish(MakeErrorJson(Reason));
		}

		/** Answers the front request and moves on. The content goes, so cache eviction can reclaim it. */
		void Finish(const FString& Json)
		{
			FJob Job = MoveTemp(Queue[0]);
			Queue.RemoveAt(0);
			for (const TSharedPtr<IUnrealCanvasPunchContentHandler>& Handler : Handlers)
			{
				Handler->Hide();
			}
			Phase = EPhase::Idle;
			PendingKey.Reset();
			bHealed = false;
			bResolveAgain = false;
			IdleSince = FPlatformTime::Seconds();
			Answer(Job, Json);
		}

		void EnsureScene()
		{
			if (Scene.IsValid())
			{
				return;
			}
			Scene = MakeShared<FStillScene>();
			Client = MakeShared<FStillViewportClient>(Scene.Get());
			UE::UnrealCanvas::HolePunch::EnsureBuiltInContentHandlersRegistered();
			for (const FString& ViewKind : FUnrealCanvasPunchHandlerRegistry::GetViewKinds())
			{
				if (const TArray<FUnrealCanvasPunchHandlerRegistry::FFactory>* Factories = FUnrealCanvasPunchHandlerRegistry::Find(ViewKind))
				{
					for (const FUnrealCanvasPunchHandlerRegistry::FFactory& Factory : *Factories)
					{
						Handlers.Add(Factory(*Scene));
					}
				}
			}
		}

		void EnsureViewport(const FIntPoint& Size)
		{
			if (Viewport.IsValid() && Viewport->GetSizeXY() == Size)
			{
				return;
			}
			if (Viewport.IsValid())
			{
				Viewport->BeginRelease();
				Retired.Add(MoveTemp(Viewport));
			}
			Viewport = FStillViewport::Create(Client.ToSharedRef(), Size);
		}

		/** Viewports, then the client (it holds the scene by a raw pointer), then the scene. Only while no capture
		 *  is reading a viewport. */
		void ReleaseScene()
		{
			if (Viewport.IsValid())
			{
				Viewport->BeginRelease();
				Retired.Add(MoveTemp(Viewport));
			}
			if (!Retired.IsEmpty())
			{
				FlushRenderingCommands();
				Retired.Reset();
			}
			Handlers.Reset();
			Client.Reset();
			Scene.Reset();
		}

		TArray<FJob> Queue;
		EPhase Phase = EPhase::Idle;
		/** The conversion the front request waits on (UUnrealCanvasAssetConversionCache::MakeKey). */
		FString PendingKey;
		bool bResolveAgain = false;
		/** The front request already dropped an entry that would not load. */
		bool bHealed = false;
		double PhaseStartedAt = 0.0;
		double IdleSince = 0.0;
		int32 SettledFrames = 0;
		/** When the frames counted in SettledFrames began. */
		double SettledSince = 0.0;
		TSharedPtr<FStillScene> Scene;
		TSharedPtr<FStillViewportClient> Client;
		TArray<TSharedPtr<IUnrealCanvasPunchContentHandler>> Handlers;
		TUniquePtr<FStillViewport> Viewport;
		/** Viewports of another size, released through the render thread and deleted with the scene. */
		TArray<TUniquePtr<FStillViewport>> Retired;
		TUniquePtr<FUnrealCanvasPunchFrameCapture> FrameCapture;
		FTSTicker::FDelegateHandle TickHandle;
		FDelegateHandle EntryReadyHandle;
	};

	static TSharedPtr<FRenderer> GRenderer;
	static FDelegateHandle GEnginePreExitHandle;
}

namespace UE::UnrealCanvas::PunchStill
{
	void Render(const FUnrealCanvasPunchStillRequest& Request, TFunction<void(const FString&)> Done)
	{
		if (!FApp::CanEverRender())
		{
			Done(Private::MakeErrorJson(TEXT("This Unreal process does not render.")));
			return;
		}
		if (!Private::GRenderer.IsValid())
		{
			Private::GRenderer = MakeShared<Private::FRenderer>();
			Private::GRenderer->Init();
			if (!Private::GEnginePreExitHandle.IsValid())
			{
				Private::GEnginePreExitHandle = FCoreDelegates::OnEnginePreExit.AddStatic(&Shutdown);
			}
		}
		Private::GRenderer->Add(Request, MoveTemp(Done));
	}

	void Shutdown()
	{
		Private::GRenderer.Reset();
	}
}
