// Copyright Epic Games, Inc. All Rights Reserved.

#include "WasmWebBrowserProvider.h"
#include "WasmWebBrowserTexture2D.h"
#include "Features/IModularFeatures.h"
#include "Modules/ModuleManager.h"
#include "Slate/SlateTextures.h"
#include "RenderingThread.h"
#include "DynamicRHI.h"
#include "RHICommandList.h"
#include "WebGPURHI.h"
#include "Serialization/JsonSerializer.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "JsonObjectConverter.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Misc/ScopeExit.h"
#include "InputCoreTypes.h"
#include "Widgets/SWindow.h"
#include "UObject/Package.h"
#include "UObject/UnrealType.h"

#if PLATFORM_WASM
extern "C"
{
	int wasm_browser_open(const char* URL);
	int wasm_browser_open_ex(double URLPtr, double OptionsJsonPtr);
	void wasm_browser_close(int Id);
	int wasm_browser_command(int Id, const char* JSON);
	int wasm_browser_poll(int Id, char* JSON, int Capacity);
	int wasm_browser_poll_events(int Id, double OutputPtr, int Capacity);
	int wasm_browser_acquire(int Id, int* Size);
	void wasm_browser_release(int Token);
	int wasm_browser_upload(int Token, double QueuePtr, double PrimaryTexturePtr, double SecondaryTexturePtr, int Width, int Height);
}
#endif

namespace
{
	double AddressOf(const void* Pointer)
	{
		return static_cast<double>(reinterpret_cast<UPTRINT>(Pointer));
	}

	const TCHAR* ModeToSurfaceString(EWasmWebBrowserMode Mode)
	{
		switch (Mode)
		{
		case EWasmWebBrowserMode::DomIframe2D: return TEXT("dom-iframe");
		case EWasmWebBrowserMode::TextureCapture3D: return TEXT("texture-3d");
		default: return TEXT("auto");
		}
	}

	class FWasmBrowserWindow final : public FWasmWebBrowserWindowBase
	{
	public:
		explicit FWasmBrowserWindow(const FWasmBrowserWindowCreateParams& Params)
			: CurrentURL(Params.InitialURL)
			, Mode(Params.Mode)
			, bTransparent(Params.bUseTransparency)
		{
			OpenBackend(Params.InitialURL, Params.ContentsToLoad);
		}

		virtual ~FWasmBrowserWindow() override { CloseBrowser(true); }

		EWasmWebBrowserMode GetMode() const { return Mode; }

		void SetMode(EWasmWebBrowserMode NewMode)
		{
			if (Mode == NewMode) return;
			Mode = NewMode;
			if (Mode == EWasmWebBrowserMode::DomIframe2D)
			{
				if (Texture)
				{
					Texture->Cleanup();
					Texture = nullptr;
					TextureSize = FIntPoint::ZeroValue;
				}
				auto Data = Message(TEXT("mode"));
				Data->SetStringField(TEXT("surface"), TEXT("dom-iframe"));
				Send(Data);
			}
			else if (Mode == EWasmWebBrowserMode::TextureCapture3D)
			{
				bOverlayVisible = false;
				auto Data = Message(TEXT("mode"));
				Data->SetStringField(TEXT("surface"), TEXT("texture-3d"));
				Send(Data);
			}
		}

		void SetOverlayGeometry(bool bVisible, float X, float Y, float Width, float Height, float DPIScale)
		{
			LastOverlayUpdateFrame = GFrameCounter;
			if (!Id || Mode != EWasmWebBrowserMode::DomIframe2D) return;
			const bool bChanged = (bVisible != bOverlayVisible) ||
				!FMath::IsNearlyEqual(X, LastOverlayX, 0.5f) ||
				!FMath::IsNearlyEqual(Y, LastOverlayY, 0.5f) ||
				!FMath::IsNearlyEqual(Width, LastOverlayW, 0.5f) ||
				!FMath::IsNearlyEqual(Height, LastOverlayH, 0.5f) ||
				!FMath::IsNearlyEqual(DPIScale, LastOverlayDpr, 0.01f);
			if (!bChanged) return;

			bOverlayVisible = bVisible;
			LastOverlayX = X;
			LastOverlayY = Y;
			LastOverlayW = Width;
			LastOverlayH = Height;
			LastOverlayDpr = DPIScale;

			auto Data = Message(TEXT("overlay"));
			Data->SetBoolField(TEXT("visible"), bVisible);
			Data->SetNumberField(TEXT("x"), X);
			Data->SetNumberField(TEXT("y"), Y);
			Data->SetNumberField(TEXT("width"), Width);
			Data->SetNumberField(TEXT("height"), Height);
			Data->SetNumberField(TEXT("dpr"), DPIScale);
			Send(Data);
		}

		void BindDirectTexture(UWasmWebBrowserTexture2D* InTexture)
		{
			DirectTexture = InTexture;
			if (InTexture)
			{
				SetMode(EWasmWebBrowserMode::TextureCapture3D);
			}
		}

		UWasmWebBrowserTexture2D* GetDirectTexture() const { return DirectTexture.Get(); }

		virtual void LoadURL(FString URL) override
		{
			FWebNavigationRequest Request{};
			Request.bIsMainFrame = true;
			Request.bIsExplicitTransition = true;
			Request.TransitionSource = EWebTransitionSource::Explicit;
			if (OnBeforeBrowseDelegate.IsBound() && OnBeforeBrowseDelegate.Execute(URL, Request)) return;

			TemporaryBindings.Empty();
			if (!Id)
			{
				OpenBackend(URL, TOptional<FString>());
			}
			else
			{
				auto Data = Message(TEXT("navigate"));
				Data->SetStringField(TEXT("url"), URL);
				Send(Data);
				RebindPermanentObjects();
			}
			CurrentURL = URL;
			State = Id ? EWebBrowserDocumentState::Loading : EWebBrowserDocumentState::Error;
			OnDocumentStateChangedDelegate.Broadcast(State);
			OnUrlChangedDelegate.Broadcast(CurrentURL);
		}

		virtual void LoadString(FString Contents, FString DummyURL) override
		{
			TemporaryBindings.Empty();
			CurrentURL = DummyURL.IsEmpty() ? TEXT("about:blank") : DummyURL;
			if (!Id)
			{
				OpenBackend(CurrentURL, TOptional<FString>(Contents));
			}
			else
			{
				auto Data = Message(TEXT("loadstring"));
				Data->SetStringField(TEXT("contents"), Contents);
				Data->SetStringField(TEXT("url"), CurrentURL);
				Send(Data);
				RebindPermanentObjects();
			}
			State = Id ? EWebBrowserDocumentState::Loading : EWebBrowserDocumentState::Error;
			OnDocumentStateChangedDelegate.Broadcast(State);
			OnUrlChangedDelegate.Broadcast(CurrentURL);
		}

		virtual void SetViewportSize(FIntPoint Size, FIntPoint = FIntPoint::NoneValue) override
		{
			if (Size.X <= 0 || Size.Y <= 0) return;
			Size.X = FMath::Clamp(Size.X, 1, 4096);
			Size.Y = FMath::Clamp(Size.Y, 1, 4096);
			if (Size == ViewSize) return;
			ViewSize = Size;
			auto Data = Message(TEXT("resize"));
			Data->SetNumberField(TEXT("width"), Size.X);
			Data->SetNumberField(TEXT("height"), Size.Y);
			Send(Data);
		}

		virtual FIntPoint GetViewportSize() const override { return ViewSize; }

		virtual FSlateShaderResource* GetTexture(bool = false) override
		{
			if (Mode == EWasmWebBrowserMode::DomIframe2D) return nullptr;
			bSlateTextureRequested = true;
			return Texture;
		}

		virtual bool IsValid() const override { return Id != 0; }
		virtual bool IsInitialized() const override { return State == EWebBrowserDocumentState::Completed; }
		virtual bool IsClosing() const override { return Id == 0; }
		virtual EWebBrowserDocumentState GetDocumentLoadingState() const override { return State; }
		virtual FString GetTitle() const override { return Title; }
		virtual FString GetUrl() const override { return CurrentURL; }
		virtual int GetLoadError() override { return State == EWebBrowserDocumentState::Error ? -1 : 0; }
		virtual bool IsLoading() const override { return State == EWebBrowserDocumentState::Loading; }
		virtual bool CanGoBack() const override { return true; }
		virtual void GoBack() override { Send(Message(TEXT("goback"))); }
		virtual bool CanGoForward() const override { return true; }
		virtual void GoForward() override { Send(Message(TEXT("goforward"))); }
		virtual void Reload() override { Send(Message(TEXT("reload"))); }
		virtual void StopLoad() override { Send(Message(TEXT("stop"))); }
		virtual void SetIsDisabled(bool Value) override
		{
			auto Data = Message(TEXT("disabled"));
			Data->SetBoolField(TEXT("value"), Value);
			Send(Data);
		}

		virtual void ExecuteJavascript(const FString& Script) override
		{
			auto Data = Message(TEXT("eval"));
			Data->SetStringField(TEXT("script"), Script);
			Send(Data);
		}

		virtual void GetSource(TFunction<void (const FString&)> Callback) const override
		{
			if (!Id)
			{
				Callback(FString());
				return;
			}
			FWasmBrowserWindow* MutableThis = const_cast<FWasmBrowserWindow*>(this);
			const uint32 RequestId = MutableThis->NextSourceRequestId++;
			MutableThis->PendingSourceCallbacks.Add(RequestId, MoveTemp(Callback));
			auto Data = Message(TEXT("getsource"));
			Data->SetNumberField(TEXT("requestId"), static_cast<double>(RequestId));
			MutableThis->Send(Data);
		}

		virtual void BindUObject(const FString& Name, UObject* Object, bool bIsPermanent = true) override
		{
			if (!Object || Name.IsEmpty()) return;
			const FString LowerName = Name.ToLower();
			FBoundObjectEntry Entry;
			Entry.Object = Object;
			Entry.RawName = Name;
			if (bIsPermanent)
			{
				PermanentBindings.Add(LowerName, Entry);
			}
			else
			{
				TemporaryBindings.Add(LowerName, Entry);
			}
			SendBindCommand(LowerName, Name, Object, bIsPermanent);
		}

		virtual void UnbindUObject(const FString& Name, UObject* Object, bool bIsPermanent = true) override
		{
			const FString LowerName = Name.ToLower();
			TMap<FString, FBoundObjectEntry>& Map = bIsPermanent ? PermanentBindings : TemporaryBindings;
			if (const FBoundObjectEntry* Existing = Map.Find(LowerName))
			{
				if (!Object || Existing->Object.Get() == Object)
				{
					const FString RawName = Existing->RawName;
					Map.Remove(LowerName);
					auto Data = Message(TEXT("unbindobject"));
					Data->SetStringField(TEXT("name"), LowerName);
					Data->SetStringField(TEXT("rawName"), RawName);
					Send(Data);
					if (!bIsPermanent)
					{
						if (const FBoundObjectEntry* Perm = PermanentBindings.Find(LowerName))
						{
							if (UObject* PermObj = Perm->Object.Get())
							{
								SendBindCommand(LowerName, Perm->RawName, PermObj, true);
							}
						}
					}
				}
			}
		}

		virtual void CloseBrowser(bool, bool = false) override
		{
			for (auto& Pair : PendingSourceCallbacks)
			{
				if (Pair.Value) Pair.Value(FString());
			}
			PendingSourceCallbacks.Empty();
			PermanentBindings.Empty();
			TemporaryBindings.Empty();
#if PLATFORM_WASM
			if (Id) { wasm_browser_close(Id); Id = 0; }
#else
			Id = 0;
#endif
			if (Texture) { Texture->Cleanup(); Texture = nullptr; }
			TextureSize = FIntPoint::ZeroValue;
		}

		virtual TSharedPtr<SWindow> GetParentWindow() const override { return Parent.Pin(); }
		virtual void SetParentWindow(TSharedPtr<SWindow> Window) override { Parent = Window; }
		virtual void SetSupportsMouseWheel(bool Value) override { bMouseWheel = Value; }
		virtual bool GetSupportsMouseWheel() const override { return bMouseWheel; }
		virtual FCursorReply OnCursorQuery(const FGeometry&, const FPointerEvent&) override { return FCursorReply::Cursor(EMouseCursor::Default); }
		virtual bool OnKeyDown(const FKeyEvent& Event) override { return Key(TEXT("keydown"), Event); }
		virtual bool OnKeyUp(const FKeyEvent& Event) override { return Key(TEXT("keyup"), Event); }
		virtual bool OnKeyChar(const FCharacterEvent& Event) override
		{
			auto Data = Message(TEXT("text"));
			Data->SetStringField(TEXT("text"), FString::Chr(Event.GetCharacter()));
			return Send(Data);
		}
		virtual FReply OnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event, bool) override { return Pointer(TEXT("pointerdown"), Geometry, Event); }
		virtual FReply OnMouseButtonUp(const FGeometry& Geometry, const FPointerEvent& Event, bool) override { return Pointer(TEXT("pointerup"), Geometry, Event); }
		virtual FReply OnMouseMove(const FGeometry& Geometry, const FPointerEvent& Event, bool) override { return Pointer(TEXT("pointermove"), Geometry, Event); }
		virtual FReply OnMouseWheel(const FGeometry& Geometry, const FPointerEvent& Event, bool) override { return bMouseWheel ? Pointer(TEXT("wheel"), Geometry, Event) : FReply::Unhandled(); }
		virtual void OnMouseLeave(const FPointerEvent&) override { Send(Message(TEXT("pointerleave"))); }
		virtual void OnFocus(bool Focus, bool) override { Send(Message(Focus ? TEXT("focus") : TEXT("blur"))); }
		virtual void OnCaptureLost() override { Send(Message(TEXT("capturelost"))); }

		virtual void CheckTickActivity() override
		{
			if (!Id || LastTickFrame == GFrameCounter) return;
			LastTickFrame = GFrameCounter;

			if (Mode == EWasmWebBrowserMode::Auto)
			{
				if (TSharedPtr<SWindow> ParentWin = Parent.Pin())
				{
					const bool bOffscreen = ParentWin->IsVirtualWindow() ||
						(ParentWin->GetNativeWindow().IsValid() && ParentWin->GetNativeWindow()->IsRenderingOffScreen());
					SetMode(bOffscreen ? EWasmWebBrowserMode::TextureCapture3D : EWasmWebBrowserMode::DomIframe2D);
				}
				else if (++AutoTicksWithoutPaint >= 3)
				{
					SetMode(EWasmWebBrowserMode::TextureCapture3D);
				}
			}

			if (Mode == EWasmWebBrowserMode::DomIframe2D && bOverlayVisible &&
				LastOverlayUpdateFrame != MAX_uint64 && GFrameCounter > LastOverlayUpdateFrame + 2)
			{
				SetOverlayGeometry(false, 0.0f, 0.0f, 0.0f, 0.0f, LastOverlayDpr);
			}

#if PLATFORM_WASM
			char JSON[32768];
			TSharedPtr<FJsonObject> Data;
			// The bridge writes the state only when it differs from the previous poll, so most frames skip the parse.
			if (wasm_browser_poll(Id, JSON, UE_ARRAY_COUNT(JSON)) && FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(UTF8_TO_TCHAR(JSON)), Data) && Data.IsValid())
			{
				FString Status, NewTitle, NewUrl;
				Data->TryGetStringField(TEXT("state"), Status);
				const auto NewState = Status == TEXT("completed") ? EWebBrowserDocumentState::Completed :
					Status == TEXT("loading") ? EWebBrowserDocumentState::Loading :
					Status == TEXT("error") ? EWebBrowserDocumentState::Error : EWebBrowserDocumentState::NoDocument;
				if (NewState != State)
				{
					State = NewState;
					OnDocumentStateChangedDelegate.Broadcast(State);
					if (State == EWebBrowserDocumentState::Error)
					{
						FString Error;
						Data->TryGetStringField(TEXT("error"), Error);
						OnConsoleMessageDelegate.ExecuteIfBound(Error, TEXT("WasmWebBrowser"), 0, EWebBrowserConsoleLogSeverity::Error);
					}
				}
				if (Data->TryGetStringField(TEXT("title"), NewTitle) && NewTitle != Title)
				{
					Title = NewTitle;
					OnTitleChangedDelegate.Broadcast(Title);
				}
				if (Data->TryGetStringField(TEXT("url"), NewUrl) && !NewUrl.IsEmpty() && NewUrl != CurrentURL)
				{
					CurrentURL = NewUrl;
					OnUrlChangedDelegate.Broadcast(CurrentURL);
				}
			}

			DrainEvents();

			if (Mode != EWasmWebBrowserMode::TextureCapture3D) return;

			int Size[2] = {};
			const int Token = wasm_browser_acquire(Id, Size);
			if (!Token) return;
			if (!GDynamicRHI || !UE::WebGPU::GetNativeQueueHandle())
			{
				wasm_browser_release(Token);
				return;
			}

			UWasmWebBrowserTexture2D* DirectTex = DirectTexture.Get();
			FWasmWebBrowserTextureResource* DirectRes = DirectTex ? static_cast<FWasmWebBrowserTextureResource*>(DirectTex->GetResource()) : nullptr;
			if (DirectTex)
			{
				DirectTex->NotifyResized(Size[0], Size[1]);
				if (!DirectRes)
				{
					DirectTex->InitSurface(Size[0], Size[1]);
					DirectRes = static_cast<FWasmWebBrowserTextureResource*>(DirectTex->GetResource());
				}
			}

			if ((bSlateTextureRequested || !DirectRes) && (!Texture || TextureSize != FIntPoint(Size[0], Size[1])))
			{
				if (Texture) Texture->Cleanup();
				TextureSize = FIntPoint(Size[0], Size[1]);
				Texture = new FSlateTexture2DRHIRef(Size[0], Size[1], PF_B8G8R8A8, nullptr, ETextureCreateFlags::ShaderResource | ETextureCreateFlags::RenderTargetable, true);
				BeginInitResource(Texture);
			}

			FSlateTexture2DRHIRef* Target = Texture;
			const FIntPoint Extent(Size[0], Size[1]);
			ENQUEUE_RENDER_COMMAND(WasmBrowserUpload)([Target, DirectRes, Token, Extent](FRHICommandListImmediate& RHICmdList)
			{
				FRHITexture* SlateRHI = (Target && Target->GetRHIRef().IsValid()) ? Target->GetRHIRef().GetReference() : nullptr;
				FRHITexture* DirectRHI = (DirectRes && DirectRes->IsInitialized()) ? DirectRes->EnsureTextureSize_RenderThread(RHICmdList, Extent.X, Extent.Y) : nullptr;
				FRHITexture* PrimaryRHI = SlateRHI ? SlateRHI : DirectRHI;
				FRHITexture* SecondaryRHI = (PrimaryRHI && DirectRHI && PrimaryRHI != DirectRHI) ? DirectRHI : nullptr;

				if (PrimaryRHI)
				{
					FTextureRHIRef PrimaryRef(PrimaryRHI);
					FTextureRHIRef SecondaryRef(SecondaryRHI);
					RHICmdList.EnqueueLambda(TEXT("WasmBrowserUpload"), [PrimaryRef = MoveTemp(PrimaryRef), SecondaryRef = MoveTemp(SecondaryRef), Token, Extent](FRHICommandListBase&) mutable
					{
						UE::WebGPU::FlushAndRunOnExecutor([PrimaryRef = MoveTemp(PrimaryRef), SecondaryRef = MoveTemp(SecondaryRef), Token, Extent]() mutable
						{
							void* NativeQueue = UE::WebGPU::GetNativeQueueHandle();
							void* PrimaryNativeTex = UE::WebGPU::GetNativeTextureHandle(PrimaryRef.GetReference());
							void* SecondaryNativeTex = SecondaryRef.IsValid() ? UE::WebGPU::GetNativeTextureHandle(SecondaryRef.GetReference()) : nullptr;
							if (NativeQueue && PrimaryNativeTex)
							{
								wasm_browser_upload(
									Token,
									AddressOf(NativeQueue),
									AddressOf(PrimaryNativeTex),
									AddressOf(SecondaryNativeTex),
									Extent.X,
									Extent.Y);
							}
							else
							{
								wasm_browser_release(Token);
							}
						});
					});
				}
				else
				{
					wasm_browser_release(Token);
				}
			});
			OnNeedsRedrawDelegate.Broadcast();
#endif
		}

	private:
		struct FBoundObjectEntry
		{
			TWeakObjectPtr<UObject> Object;
			FString RawName;
		};

		void OpenBackend(const FString& URL, const TOptional<FString>& Contents)
		{
#if PLATFORM_WASM
			auto Opts = MakeShared<FJsonObject>();
			Opts->SetStringField(TEXT("surface"), ModeToSurfaceString(Mode));
			Opts->SetBoolField(TEXT("transparent"), bTransparent);
			if (Contents.IsSet())
			{
				Opts->SetStringField(TEXT("contents"), Contents.GetValue());
			}
			FString OptsJson;
			FJsonSerializer::Serialize(Opts, TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&OptsJson));
			FTCHARToUTF8 UrlUtf8(*URL);
			FTCHARToUTF8 OptsUtf8(*OptsJson);
			Id = wasm_browser_open_ex(AddressOf(UrlUtf8.Get()), AddressOf(OptsUtf8.Get()));
			if (!Id) State = EWebBrowserDocumentState::Error;
#else
			State = EWebBrowserDocumentState::Error;
#endif
		}

		void SendBindCommand(const FString& LowerName, const FString& RawName, UObject* Object, bool bIsPermanent)
		{
			if (!Id || !Object) return;
			TArray<TSharedPtr<FJsonValue>> Methods;
			UClass* ObjClass = Object->GetClass();
			for (TFieldIterator<UFunction> It(ObjClass); It; ++It)
			{
				UFunction* Func = *It;
				if (!Func || Func->GetOwnerClass() == UObject::StaticClass()) continue;
				if (Func->HasAnyFunctionFlags(FUNC_Delegate | FUNC_MulticastDelegate)) continue;
				if (!Func->HasAnyFunctionFlags(FUNC_BlueprintCallable | FUNC_Native | FUNC_Public)) continue;
				Methods.Add(MakeShared<FJsonValueString>(Func->GetName()));
			}
			auto Data = Message(TEXT("bindobject"));
			Data->SetStringField(TEXT("name"), LowerName);
			Data->SetStringField(TEXT("rawName"), RawName);
			Data->SetArrayField(TEXT("methods"), Methods);
			Data->SetBoolField(TEXT("permanent"), bIsPermanent);
			Send(Data);
		}

		void RebindPermanentObjects()
		{
			for (const auto& Pair : PermanentBindings)
			{
				if (UObject* Obj = Pair.Value.Object.Get())
				{
					SendBindCommand(Pair.Key, Pair.Value.RawName, Obj, true);
				}
			}
		}

		void DrainEvents()
		{
#if PLATFORM_WASM
			TArray<ANSICHAR> Buffer;
			Buffer.SetNumUninitialized(8192);
			int32 Bytes = wasm_browser_poll_events(Id, AddressOf(Buffer.GetData()), Buffer.Num());
			if (Bytes < 0)
			{
				Buffer.SetNumUninitialized(-Bytes);
				Bytes = wasm_browser_poll_events(Id, AddressOf(Buffer.GetData()), Buffer.Num());
			}
			if (Bytes <= 0) return;

			TArray<TSharedPtr<FJsonValue>> Events;
			if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(UTF8_TO_TCHAR(Buffer.GetData())), Events)) return;

			for (const TSharedPtr<FJsonValue>& Item : Events)
			{
				const TSharedPtr<FJsonObject>* ObjPtr = nullptr;
				if (!Item.IsValid() || !Item->TryGetObject(ObjPtr) || !ObjPtr) continue;
				const TSharedPtr<FJsonObject>& EventObj = *ObjPtr;
				FString Type;
				if (!EventObj->TryGetStringField(TEXT("type"), Type)) continue;

				if (Type == TEXT("source"))
				{
					double ReqIdNum = 0;
					FString Html;
					EventObj->TryGetNumberField(TEXT("requestId"), ReqIdNum);
					EventObj->TryGetStringField(TEXT("html"), Html);
					const uint32 ReqId = static_cast<uint32>(ReqIdNum);
					if (TFunction<void(const FString&)>* Callback = PendingSourceCallbacks.Find(ReqId))
					{
						TFunction<void(const FString&)> Fn = MoveTemp(*Callback);
						PendingSourceCallbacks.Remove(ReqId);
						if (Fn) Fn(Html);
					}
				}
				else if (Type == TEXT("uobject-call"))
				{
					FString CallId, ObjectName, MethodName;
					EventObj->TryGetStringField(TEXT("callId"), CallId);
					EventObj->TryGetStringField(TEXT("object"), ObjectName);
					EventObj->TryGetStringField(TEXT("method"), MethodName);
					const TArray<TSharedPtr<FJsonValue>>* ArgsPtr = nullptr;
					EventObj->TryGetArrayField(TEXT("args"), ArgsPtr);
					TArray<TSharedPtr<FJsonValue>> Args = ArgsPtr ? *ArgsPtr : TArray<TSharedPtr<FJsonValue>>();
					HandleUObjectCall(CallId, ObjectName, MethodName, Args);
				}
			}
#endif
		}

		UObject* FindBoundObject(const FString& LowerObjectName, const FString& MethodName, UFunction*& OutFunction) const
		{
			OutFunction = nullptr;
			auto FindFuncCI = [](UObject* Obj, const FString& TargetName) -> UFunction*
			{
				if (!Obj) return nullptr;
				if (UFunction* Exact = Obj->FindFunction(FName(*TargetName))) return Exact;
				for (TFieldIterator<UFunction> It(Obj->GetClass()); It; ++It)
				{
					if (It->GetName().Equals(TargetName, ESearchCase::IgnoreCase)) return *It;
				}
				return nullptr;
			};

			if (const FBoundObjectEntry* Temp = TemporaryBindings.Find(LowerObjectName))
			{
				if (UObject* Obj = Temp->Object.Get())
				{
					OutFunction = FindFuncCI(Obj, MethodName);
					return Obj;
				}
			}
			if (const FBoundObjectEntry* Perm = PermanentBindings.Find(LowerObjectName))
			{
				if (UObject* Obj = Perm->Object.Get())
				{
					OutFunction = FindFuncCI(Obj, MethodName);
					return Obj;
				}
			}
			if (LowerObjectName == TEXT("interface"))
			{
				auto SearchMap = [&](const TMap<FString, FBoundObjectEntry>& Map) -> UObject*
				{
					for (const auto& Pair : Map)
					{
						if (UObject* Obj = Pair.Value.Object.Get())
						{
							if (UFunction* Fn = FindFuncCI(Obj, MethodName)) { OutFunction = Fn; return Obj; }
							if (UFunction* Fallback = FindFuncCI(Obj, TEXT("OnWebMessage"))) { OutFunction = Fallback; return Obj; }
						}
					}
					return nullptr;
				};
				if (UObject* TempHit = SearchMap(TemporaryBindings)) return TempHit;
				if (UObject* PermHit = SearchMap(PermanentBindings)) return PermHit;
			}
			return nullptr;
		}

		void HandleUObjectCall(const FString& CallId, const FString& ObjectName, const FString& MethodName, const TArray<TSharedPtr<FJsonValue>>& Args)
		{
			UFunction* Function = nullptr;
			UObject* TargetObject = FindBoundObject(ObjectName.ToLower(), MethodName, Function);
			auto Reply = Message(TEXT("uobject-result"));
			Reply->SetStringField(TEXT("callId"), CallId);

			if (!TargetObject || !Function)
			{
				Reply->SetBoolField(TEXT("ok"), false);
				Reply->SetStringField(TEXT("error"), !TargetObject ? TEXT("Unknown UObject binding") : TEXT("Unknown UObject function"));
				Send(Reply);
				return;
			}

			TArray<uint8> ParamsMemory;
			ParamsMemory.AddZeroed(Function->ParmsSize);
			Function->InitializeStruct(ParamsMemory.GetData());
			ON_SCOPE_EXIT
			{
				Function->DestroyStruct(ParamsMemory.GetData());
			};

			FProperty* ReturnProp = nullptr;
			TArray<FProperty*> InputProps;
			for (TFieldIterator<FProperty> It(Function); It; ++It)
			{
				FProperty* Prop = *It;
				if (!(Prop->PropertyFlags & CPF_Parm)) continue;
				if (Prop->PropertyFlags & CPF_ReturnParm)
				{
					ReturnProp = Prop;
				}
				else if (!(Prop->PropertyFlags & CPF_OutParm) || (Prop->PropertyFlags & CPF_ReferenceParm))
				{
					InputProps.Add(Prop);
				}
			}

			// Handle window.ue.interface.broadcast(name, data) routed to OnWebMessage(Name, Data)
			TArray<TSharedPtr<FJsonValue>> EffectiveArgs = Args;
			if (ObjectName.Equals(TEXT("interface"), ESearchCase::IgnoreCase) &&
				Function->GetName().Equals(TEXT("OnWebMessage"), ESearchCase::IgnoreCase) &&
				InputProps.Num() >= 2)
			{
				EffectiveArgs.Insert(MakeShared<FJsonValueString>(MethodName), 0);
			}

			for (int32 Index = 0; Index < InputProps.Num() && Index < EffectiveArgs.Num(); ++Index)
			{
				FProperty* Prop = InputProps[Index];
				const TSharedPtr<FJsonValue>& Val = EffectiveArgs[Index];
				if (!Val.IsValid()) continue;
				void* ValuePtr = Prop->ContainerPtrToValuePtr<void>(ParamsMemory.GetData());
				FJsonObjectConverter::JsonValueToUProperty(Val, Prop, ValuePtr);
			}

			TargetObject->ProcessEvent(Function, ParamsMemory.GetData());

			Reply->SetBoolField(TEXT("ok"), true);
			if (ReturnProp)
			{
				void* ReturnPtr = ReturnProp->ContainerPtrToValuePtr<void>(ParamsMemory.GetData());
				TSharedPtr<FJsonValue> ReturnJson = FJsonObjectConverter::UPropertyToJsonValue(ReturnProp, ReturnPtr);
				Reply->SetField(TEXT("result"), ReturnJson.IsValid() ? ReturnJson : MakeShared<FJsonValueNull>());
			}
			else
			{
				Reply->SetField(TEXT("result"), MakeShared<FJsonValueNull>());
			}
			Send(Reply);
		}

		static TSharedRef<FJsonObject> Message(const TCHAR* Type)
		{
			auto Data = MakeShared<FJsonObject>();
			Data->SetStringField(TEXT("type"), Type);
			return Data;
		}

		bool Send(const TSharedRef<FJsonObject>& Data)
		{
#if PLATFORM_WASM
			if (!Id) return false;
			FString JSON;
			FJsonSerializer::Serialize(Data, TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&JSON));
			return wasm_browser_command(Id, TCHAR_TO_UTF8(*JSON)) != 0;
#else
			return false;
#endif
		}

		bool Key(const TCHAR* Type, const FKeyEvent& Event)
		{
			auto Data = Message(Type);
			Data->SetStringField(TEXT("key"), Event.GetKey().ToString());
			Data->SetNumberField(TEXT("keyCode"), Event.GetKeyCode());
			Data->SetBoolField(TEXT("shift"), Event.IsShiftDown());
			Data->SetBoolField(TEXT("control"), Event.IsControlDown());
			Data->SetBoolField(TEXT("alt"), Event.IsAltDown());
			Data->SetBoolField(TEXT("meta"), Event.IsCommandDown());
			Data->SetBoolField(TEXT("repeat"), Event.IsRepeat());
			return Send(Data);
		}

		FReply Pointer(const TCHAR* Type, const FGeometry& Geometry, const FPointerEvent& Event)
		{
			if (Mode == EWasmWebBrowserMode::DomIframe2D) return FReply::Unhandled();
			const FVector2D Local = Geometry.AbsoluteToLocal(Event.GetScreenSpacePosition());
			const FVector2D Size = Geometry.GetLocalSize();
			auto Data = Message(Type);
			Data->SetNumberField(TEXT("x"), FMath::Clamp(Local.X / FMath::Max(1.0, Size.X), 0.0, 1.0));
			Data->SetNumberField(TEXT("y"), FMath::Clamp(Local.Y / FMath::Max(1.0, Size.Y), 0.0, 1.0));
			Data->SetStringField(TEXT("button"), Event.GetEffectingButton().ToString());
			Data->SetNumberField(TEXT("wheel"), Event.GetWheelDelta());
			return Send(Data) ? FReply::Handled() : FReply::Unhandled();
		}

		int Id = 0;
		uint64 LastTickFrame = MAX_uint64;
		uint64 LastOverlayUpdateFrame = MAX_uint64;
		FIntPoint ViewSize = FIntPoint(1024, 768);
		FIntPoint TextureSize = FIntPoint::ZeroValue;
		FSlateTexture2DRHIRef* Texture = nullptr;
		TWeakObjectPtr<UWasmWebBrowserTexture2D> DirectTexture;
		TWeakPtr<SWindow> Parent;
		FString CurrentURL, Title;
		EWebBrowserDocumentState State = EWebBrowserDocumentState::Loading;
		EWasmWebBrowserMode Mode = EWasmWebBrowserMode::Auto;
		bool bTransparent = false;
		bool bMouseWheel = true;
		bool bOverlayVisible = false;
		bool bSlateTextureRequested = false;
		float LastOverlayX = 0.0f, LastOverlayY = 0.0f, LastOverlayW = 0.0f, LastOverlayH = 0.0f, LastOverlayDpr = 1.0f;
		uint32 AutoTicksWithoutPaint = 0;
		uint32 NextSourceRequestId = 1;
		TMap<uint32, TFunction<void(const FString&)>> PendingSourceCallbacks;
		TMap<FString, FBoundObjectEntry> PermanentBindings;
		TMap<FString, FBoundObjectEntry> TemporaryBindings;
	};

	class FWasmWebBrowserModule final : public IModuleInterface, public IWasmWebBrowserProvider
	{
		virtual void StartupModule() override { IModularFeatures::Get().RegisterModularFeature(FeatureName(), this); }
		virtual void ShutdownModule() override { IModularFeatures::Get().UnregisterModularFeature(FeatureName(), this); }

		virtual TSharedRef<IWebBrowserWindow> Create(const FString& URL, const TOptional<FString>& Contents) override
		{
			FWasmBrowserWindowCreateParams Params;
			Params.InitialURL = URL;
			Params.ContentsToLoad = Contents;
			return Create(Params);
		}

		virtual TSharedRef<IWebBrowserWindow> Create(const FWasmBrowserWindowCreateParams& Params) override
		{
			TSharedRef<FWasmBrowserWindow> Win = MakeShared<FWasmBrowserWindow>(Params);
			TrackedWindows.Add(Win);
			return Win;
		}

		virtual void SetBrowserMode(const TSharedPtr<IWebBrowserWindow>& Window, EWasmWebBrowserMode Mode) override
		{
			if (TSharedPtr<FWasmBrowserWindow> Win = FindWindow(Window))
			{
				Win->SetMode(Mode);
			}
		}

		virtual EWasmWebBrowserMode GetBrowserMode(const TSharedPtr<IWebBrowserWindow>& Window) const override
		{
			if (TSharedPtr<FWasmBrowserWindow> Win = FindWindow(Window))
			{
				return Win->GetMode();
			}
			return EWasmWebBrowserMode::Auto;
		}

		virtual void SetOverlayGeometry(const TSharedPtr<IWebBrowserWindow>& Window, bool bVisible, float X, float Y, float Width, float Height, float DPIScale) override
		{
			if (TSharedPtr<FWasmBrowserWindow> Win = FindWindow(Window))
			{
				Win->SetOverlayGeometry(bVisible, X, Y, Width, Height, DPIScale);
			}
		}

		virtual UTexture* CreateBrowserTexture(UObject* Outer) override
		{
			UObject* TargetOuter = Outer ? Outer : static_cast<UObject*>(GetTransientPackage());
			UWasmWebBrowserTexture2D* NewTex = NewObject<UWasmWebBrowserTexture2D>(TargetOuter, NAME_None, RF_Transient);
			if (NewTex)
			{
				NewTex->InitSurface(1024, 768);
			}
			return NewTex;
		}

		virtual void BindBrowserTexture(const TSharedPtr<IWebBrowserWindow>& Window, UTexture* Texture) override
		{
			if (TSharedPtr<FWasmBrowserWindow> Win = FindWindow(Window))
			{
				Win->BindDirectTexture(Cast<UWasmWebBrowserTexture2D>(Texture));
			}
		}

		virtual UTexture* GetOrCreateBrowserTexture(const TSharedPtr<IWebBrowserWindow>& Window, UObject* Outer) override
		{
			if (TSharedPtr<FWasmBrowserWindow> Win = FindWindow(Window))
			{
				if (UWasmWebBrowserTexture2D* Existing = Win->GetDirectTexture())
				{
					return Existing;
				}
				UWasmWebBrowserTexture2D* Created = Cast<UWasmWebBrowserTexture2D>(CreateBrowserTexture(Outer));
				if (Created)
				{
					const FIntPoint Size = Win->GetViewportSize();
					if (Size.X > 0 && Size.Y > 0)
					{
						Created->InitSurface(Size.X, Size.Y);
					}
					Win->BindDirectTexture(Created);
				}
				return Created;
			}
			return nullptr;
		}

		TSharedPtr<FWasmBrowserWindow> FindWindow(const TSharedPtr<IWebBrowserWindow>& Window) const
		{
			if (!Window.IsValid()) return nullptr;
			for (int32 Index = TrackedWindows.Num() - 1; Index >= 0; --Index)
			{
				TSharedPtr<FWasmBrowserWindow> Pinned = TrackedWindows[Index].Pin();
				if (!Pinned.IsValid())
				{
					TrackedWindows.RemoveAtSwap(Index);
				}
				else if (Pinned.Get() == Window.Get())
				{
					return Pinned;
				}
			}
			return nullptr;
		}

		mutable TArray<TWeakPtr<FWasmBrowserWindow>> TrackedWindows;
	};
}

IMPLEMENT_MODULE(FWasmWebBrowserModule, WasmWebBrowser)
