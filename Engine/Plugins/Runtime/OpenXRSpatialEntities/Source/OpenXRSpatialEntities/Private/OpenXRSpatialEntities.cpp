// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "OpenXRSpatialEntities.h"
#include "OpenXRCore.h"
#include "OpenXRSpatialAnchor.h"
#include "OpenXRSpatialEntitiesTypes.h"
#include "IXRTrackingSystem.h"
#include "Engine/Engine.h"
#include "UObject/Package.h"
#include "UObject/WeakObjectPtr.h"

DEFINE_LOG_CATEGORY_STATIC(LogOpenXRSpatialEntities, Log, All);

namespace
{
	// XR_DEFINE_HANDLE handles round-trip through uint64 on every supported
	// platform; these asserts make a future ABI break loud.
	static_assert(sizeof(XrSpatialEntityEXT) == sizeof(uint64), "XrSpatialEntityEXT must round-trip through uint64.");
	static_assert(sizeof(XrFutureEXT) == sizeof(uint64), "XrFutureEXT must round-trip through uint64.");

	FORCEINLINE uint64 EntityHandleToAtom(XrSpatialEntityEXT Handle)
	{
		return reinterpret_cast<uint64>(Handle);
	}

	FORCEINLINE XrSpatialEntityEXT AtomToEntityHandle(uint64 Atom)
	{
		return reinterpret_cast<XrSpatialEntityEXT>(Atom);
	}

	FORCEINLINE uint64 FutureToAtom(XrFutureEXT Future)
	{
		return reinterpret_cast<uint64>(Future);
	}

	/**
	 * Resolve an EXT function pointer. Nulls OutPfn and returns false on failure.
	 *
	 * The reinterpret_cast triggers MSVC C4191; the cast is the canonical
	 * Khronos loader idiom and safe by construction. Suppress per-call
	 * rather than disable across the file.
	 */
	template <typename TPfn>
	bool ResolveOpenXRPFN(XrInstance Instance, const char* Name, TPfn& OutPfn)
	{
		OutPfn = nullptr;
		PFN_xrVoidFunction Raw = nullptr;
		const XrResult Result = xrGetInstanceProcAddr(Instance, Name, &Raw);
		if (XR_FAILED(Result) || Raw == nullptr)
		{
			UE_LOG(LogOpenXRSpatialEntities, Warning,
				TEXT("xrGetInstanceProcAddr(\"%hs\") failed (XrResult=%d); spatial-entity feature requiring this entry point will be disabled."),
				Name, static_cast<int32>(Result));
			return false;
		}
#if defined(_MSC_VER)
#pragma warning(push)
#pragma warning(disable: 4191)
#endif
		OutPfn = reinterpret_cast<TPfn>(Raw);
#if defined(_MSC_VER)
#pragma warning(pop)
#endif
		return true;
	}
}

// Storage for every PFN declared by ENUM_XR_SPATIAL_ENTITIES_ENTRYPOINTS.
#define DEFINE_XR_SPATIAL_ENTITIES_ENTRYPOINT(Type, Func) Type OpenXRSpatialEntitiesDynamicAPI::Func = nullptr;
ENUM_XR_SPATIAL_ENTITIES_ENTRYPOINTS(DEFINE_XR_SPATIAL_ENTITIES_ENTRYPOINT)
#undef DEFINE_XR_SPATIAL_ENTITIES_ENTRYPOINT

FOpenXRSpatialEntities::FOpenXRSpatialEntities()
{
	// Register the modular feature so OpenXRHMD discovers this plugin during
	// instance creation - same pattern as FOpenXREyeTracker.
	RegisterOpenXRExtensionModularFeature();
}

FOpenXRSpatialEntities::~FOpenXRSpatialEntities()
{
	UnregisterOpenXRExtensionModularFeature();

	// FuturePump destructor calls CancelAll() so in-flight closures resolve
	// BP delegates with Failed instead of hanging on engine shutdown.
}

bool FOpenXRSpatialEntities::GetRequiredExtensions(TArray<const ANSICHAR*>& OutExtensions)
{
	// If any entry is missing the runtime will skip this plugin entirely.
	OutExtensions.Add(XR_EXT_FUTURE_EXTENSION_NAME);
	OutExtensions.Add(XR_EXT_SPATIAL_ENTITY_EXTENSION_NAME);
	OutExtensions.Add(XR_EXT_SPATIAL_ANCHOR_EXTENSION_NAME);
	OutExtensions.Add(XR_EXT_SPATIAL_PERSISTENCE_EXTENSION_NAME);
	OutExtensions.Add(XR_EXT_SPATIAL_PERSISTENCE_OPERATIONS_EXTENSION_NAME);
	return true;
}

void FOpenXRSpatialEntities::PostCreateInstance(XrInstance InInstance)
{
	Instance = InInstance;
	bIsAvailable = ResolveExtFunctions(InInstance);

	if (bIsAvailable)
	{
		FuturePump.Initialize(InInstance, xrPollFutureEXT, xrCancelFutureEXT);

		UE_LOG(LogOpenXRSpatialEntities, Log,
			TEXT("PostCreateInstance: resolved required spatial-entity entry points; awaiting capability gate."));
	}
	else
	{
		UE_LOG(LogOpenXRSpatialEntities, Warning,
			TEXT("PostCreateInstance: failed to resolve one or more required entry points; plugin will no-op for this instance."));
	}
}

void FOpenXRSpatialEntities::PostGetSystem(XrInstance InInstance, XrSystemId InSystem)
{
	SystemId = InSystem;
	if (!bIsAvailable)
	{
		return;
	}
	EnumerateAndGateCapabilities(InInstance, InSystem);
}

void FOpenXRSpatialEntities::PostCreateSession(XrSession InSession)
{
	Session = InSession;
	if (bIsAvailable && bIsSupported)
	{
		// Persistence-first: the spatial context can chain the persistence
		// config only after the persistence context is alive. If persistence
		// fails the spatial context still creates without the chain.
		BeginCreatePersistenceContext();
	}
}

void FOpenXRSpatialEntities::OnDestroySession(XrSession InSession)
{
	// Clear Session BEFORE CancelAll: the BeginCreatePersistenceContext
	// cancellation closure branches on `Session != XR_NULL_HANDLE` to decide
	// whether to chain a fresh BeginCreateSpatialContext on cancel; leaving
	// Session valid here would schedule that against a session we are about
	// to destroy.
	Session = XR_NULL_HANDLE;
	FuturePump.CancelAll();

	// xrDestroySpatialContextEXT does NOT cascade-destroy entities, so
	// destroy each tracked entity explicitly. NativeOrphan runs unconditionally
	// even if the destroy PFN is unavailable so IsValidAnchor() reports false
	// for callers still holding strong refs after the runtime handle dies.
	const TArray<TWeakObjectPtr<UOpenXRSpatialAnchor>> Snapshot = TrackedAnchors;
	for (const TWeakObjectPtr<UOpenXRSpatialAnchor>& WeakAnchor : Snapshot)
	{
		UOpenXRSpatialAnchor* Anchor = WeakAnchor.Get();
		if (Anchor == nullptr)
		{
			continue;
		}
		if (xrDestroySpatialEntityEXT != nullptr)
		{
			const uint64 HandleAsAtom = Anchor->NativeGetEntityHandleAsAtom();
			if (HandleAsAtom != 0)
			{
				const XrSpatialEntityEXT EntityHandle = AtomToEntityHandle(HandleAsAtom);
				const XrResult Result = xrDestroySpatialEntityEXT(EntityHandle);
				if (XR_FAILED(Result))
				{
					UE_LOG(LogOpenXRSpatialEntities, Verbose,
						TEXT("xrDestroySpatialEntityEXT in OnDestroySession returned XrResult=%d for handle %llu; continuing."),
						static_cast<int32>(Result), HandleAsAtom);
				}
			}
		}
		Anchor->NativeOrphan();
	}
	TrackedAnchors.Reset();

	// Destroy in creation order (persistence, then spatial) for readability.
	if (PersistenceContext != XR_NULL_HANDLE && xrDestroySpatialPersistenceContextEXT != nullptr)
	{
		xrDestroySpatialPersistenceContextEXT(PersistenceContext);
	}
	PersistenceContext = XR_NULL_HANDLE;
	bPersistenceContextRequested = false;

	if (SpatialContext != XR_NULL_HANDLE && xrDestroySpatialContextEXT != nullptr)
	{
		xrDestroySpatialContextEXT(SpatialContext);
	}
	SpatialContext = XR_NULL_HANDLE;
	bSpatialContextDeferredOnPermission = false;

	LastTrackingSpace = XR_NULL_HANDLE;
	LastDisplayTime = 0;

	// SystemId / Instance / bIsSupported survive: capability advertisement
	// is per-system and persists across sessions.
}

void FOpenXRSpatialEntities::UpdateDeviceLocations(XrSession InSession, XrTime DisplayTime, XrSpace TrackingSpace)
{
	// Cached for CreateAnchor() to use later in the same frame; the runtime
	// only guarantees validity until the next xrWaitFrame.
	LastTrackingSpace = TrackingSpace;
	LastDisplayTime = DisplayTime;

	// Drives every pending XR_EXT_future; readies fire their closures here.
	FuturePump.Pump();

	if (SpatialContext != XR_NULL_HANDLE && TrackedAnchors.Num() > 0)
	{
		UpdateAnchorPoses(DisplayTime, TrackingSpace);
	}
}

void FOpenXRSpatialEntities::OnEvent(XrSession InSession, const XrEventDataBaseHeader* InHeader)
{
	if (InHeader == nullptr)
	{
		return;
	}

	if (InHeader->type == XR_TYPE_EVENT_DATA_SPATIAL_DISCOVERY_RECOMMENDED_EXT)
	{
		// Hint that the persisted-entity set changed; verbose-only since
		// the BP layer doesn't yet poll on this signal.
		const XrEventDataSpatialDiscoveryRecommendedEXT* Event =
			reinterpret_cast<const XrEventDataSpatialDiscoveryRecommendedEXT*>(InHeader);
		UE_LOG(LogOpenXRSpatialEntities, Verbose,
			TEXT("Runtime recommends re-discovery for spatial context %p."),
			Event->spatialContext);
	}
}

bool FOpenXRSpatialEntities::ResolveExtFunctions(XrInstance InInstance)
{
	// Non-early-returning resolve: we want every missing entry point logged
	// once, not just the first one. ResolveOpenXRPFN nulls the slot and logs
	// on failure, so a final &&-fold tells us whether ALL required PFNs were
	// found.
	bool bAllResolved = true;
	#define RESOLVE_XR_SPATIAL_ENTITIES_ENTRYPOINT(Type, Func) \
		bAllResolved &= ResolveOpenXRPFN(InInstance, #Func, OpenXRSpatialEntitiesDynamicAPI::Func);
	ENUM_XR_SPATIAL_ENTITIES_ENTRYPOINTS(RESOLVE_XR_SPATIAL_ENTITIES_ENTRYPOINT)
	#undef RESOLVE_XR_SPATIAL_ENTITIES_ENTRYPOINT
	return bAllResolved;
}

void FOpenXRSpatialEntities::EnumerateAndGateCapabilities(XrInstance InInstance, XrSystemId InSystem)
{
	check(xrEnumerateSpatialCapabilitiesEXT != nullptr);

	uint32 Count = 0;
	XrResult Result = xrEnumerateSpatialCapabilitiesEXT(InInstance, InSystem, 0, &Count, nullptr);
	if (XR_FAILED(Result))
	{
		UE_LOG(LogOpenXRSpatialEntities, Warning,
			TEXT("xrEnumerateSpatialCapabilitiesEXT(count) failed (XrResult=%d); plugin will no-op."),
			static_cast<int32>(Result));
		bIsSupported = false;
		return;
	}

	if (Count == 0)
	{
		UE_LOG(LogOpenXRSpatialEntities, Log,
			TEXT("Runtime advertised the spatial-entity extension strings but reported zero capabilities; plugin will no-op."));
		bIsSupported = false;
		return;
	}

	TArray<XrSpatialCapabilityEXT> Capabilities;
	Capabilities.SetNumZeroed(static_cast<int32>(Count));
	Result = xrEnumerateSpatialCapabilitiesEXT(InInstance, InSystem, Count, &Count, Capabilities.GetData());
	if (XR_FAILED(Result))
	{
		UE_LOG(LogOpenXRSpatialEntities, Warning,
			TEXT("xrEnumerateSpatialCapabilitiesEXT(populate) failed (XrResult=%d); plugin will no-op."),
			static_cast<int32>(Result));
		bIsSupported = false;
		return;
	}

	bool bAnchorCapabilityAdvertised = false;
	for (const XrSpatialCapabilityEXT Capability : Capabilities)
	{
		const TCHAR* HumanName = TEXT("(unknown)");
		switch (Capability)
		{
			case XR_SPATIAL_CAPABILITY_ANCHOR_EXT:
				HumanName = TEXT("XR_SPATIAL_CAPABILITY_ANCHOR_EXT");
				bAnchorCapabilityAdvertised = true;
				break;
			default:
				// Plane / marker / future capabilities live here. We log the
				// raw value so unsupported runtimes are easy to diagnose.
				break;
		}
		UE_LOG(LogOpenXRSpatialEntities, Log,
			TEXT("Runtime advertises spatial capability %d (%s)."),
			static_cast<int32>(Capability), HumanName);
	}

	const bool bWasSupported = bIsSupported;
	bIsSupported = bAnchorCapabilityAdvertised;
	if (bIsSupported)
	{
		UE_LOG(LogOpenXRSpatialEntities, Log,
			TEXT("Spatial-entity capability gate passed: anchor capability is available."));

		// Bootstrap the persistence context if the gate just flipped
		// true after PostCreateSession had already declined to do so
		// (capability advertisement was gated on out-of-band state -
		// e.g. a runtime-grant permission or lazy service init).
		if (!bWasSupported
			&& bIsAvailable
			&& Session != XR_NULL_HANDLE
			&& !bPersistenceContextRequested)
		{
			UE_LOG(LogOpenXRSpatialEntities, Log,
				TEXT("Deferred bootstrap: capability gate flipped after session was created; starting persistence-context create now."));
			BeginCreatePersistenceContext();
		}
	}
	else
	{
		UE_LOG(LogOpenXRSpatialEntities, Warning,
			TEXT("Spatial-entity capability gate failed: runtime did not advertise XR_SPATIAL_CAPABILITY_ANCHOR_EXT; plugin will no-op."));
	}
}

namespace
{
	/** Per-frame tracking-system snapshot. TryGetTrackingFrame returns false when no XRSystem is present. */
	struct FXRTrackingFrame
	{
		float      WorldToMetersScale  = 100.0f;
		FTransform TrackingToWorld     = FTransform::Identity;
	};

	bool TryGetTrackingFrame(FXRTrackingFrame& OutFrame)
	{
		if (GEngine == nullptr || !GEngine->XRSystem.IsValid())
		{
			return false;
		}
		IXRTrackingSystem* XRSystem = GEngine->XRSystem.Get();
		OutFrame.WorldToMetersScale = XRSystem->GetWorldToMetersScale();
		OutFrame.TrackingToWorld = XRSystem->GetTrackingToWorldTransform();
		return true;
	}

	// Both types are 16-byte opaque blobs; memcpy preserves the runtime's
	// byte order without any host-side reinterpretation.
	FOpenXRSpatialUuid UuidFromXrUuid(const XrUuidEXT& InUuid)
	{
		static_assert(sizeof(FGuid) == sizeof(XrUuidEXT), "FGuid and XrUuidEXT must be 16 bytes for memcpy round-trip.");
		FOpenXRSpatialUuid Out;
		FMemory::Memcpy(&Out.Guid, &InUuid, sizeof(FGuid));
		return Out;
	}

	XrUuidEXT XrUuidFromUuid(const FOpenXRSpatialUuid& InUuid)
	{
		static_assert(sizeof(FGuid) == sizeof(XrUuidEXT), "FGuid and XrUuidEXT must be 16 bytes for memcpy round-trip.");
		XrUuidEXT Out{};
		FMemory::Memcpy(&Out, &InUuid.Guid, sizeof(XrUuidEXT));
		return Out;
	}

	/** Generic XrResult -> BP enum for paths without a typed persistence result. */
	EOpenXRSpatialPersistResult MapXrResultToPersistResult(XrResult Result)
	{
		if (XR_SUCCEEDED(Result))
		{
			return EOpenXRSpatialPersistResult::Success;
		}
		switch (Result)
		{
			case XR_ERROR_PERMISSION_INSUFFICIENT:
				return EOpenXRSpatialPersistResult::PermissionInsufficient;
			case XR_ERROR_RUNTIME_FAILURE:
				return EOpenXRSpatialPersistResult::RuntimeFailure;
			case XR_ERROR_LIMIT_REACHED:
				return EOpenXRSpatialPersistResult::LimitReached;
			case XR_ERROR_SESSION_LOST:
				return EOpenXRSpatialPersistResult::SessionLost;
			case XR_ERROR_OUT_OF_MEMORY:
				return EOpenXRSpatialPersistResult::OutOfMemory;
			default:
				return EOpenXRSpatialPersistResult::Failed;
		}
	}

	/**
	 * Two-layer mapping: a future-level failure (FutureResult) wins; on
	 * future success the typed PersistResult carries the persistence outcome.
	 */
	EOpenXRSpatialPersistResult MapPersistenceResult(XrResult FutureResult, XrSpatialPersistenceContextResultEXT PersistResult)
	{
		if (XR_FAILED(FutureResult))
		{
			return MapXrResultToPersistResult(FutureResult);
		}
		switch (PersistResult)
		{
			case XR_SPATIAL_PERSISTENCE_CONTEXT_RESULT_SUCCESS_EXT:
				return EOpenXRSpatialPersistResult::Success;
			case XR_SPATIAL_PERSISTENCE_CONTEXT_RESULT_ENTITY_NOT_TRACKING_EXT:
				return EOpenXRSpatialPersistResult::EntityNotTracking;
			case XR_SPATIAL_PERSISTENCE_CONTEXT_RESULT_PERSIST_UUID_NOT_FOUND_EXT:
				return EOpenXRSpatialPersistResult::UuidNotFound;
			default:
				return EOpenXRSpatialPersistResult::Failed;
		}
	}
}

void FOpenXRSpatialEntities::BeginCreateSpatialContext()
{
	check(Session != XR_NULL_HANDLE);
	check(xrCreateSpatialContextAsyncEXT != nullptr);
	check(xrCreateSpatialContextCompleteEXT != nullptr);

	// PERSISTENCE_EXT must be enabled here so LoadPersistedAnchor /
	// EnumeratePersistedAnchors can query the component on entities surfaced
	// through this context. Without it, xrCreateSpatialDiscoverySnapshotAsyncEXT
	// returns XR_ERROR_SPATIAL_COMPONENT_NOT_ENABLED_EXT.
	const XrSpatialComponentTypeEXT AnchorComponents[] = {
		XR_SPATIAL_COMPONENT_TYPE_ANCHOR_EXT,
		XR_SPATIAL_COMPONENT_TYPE_PERSISTENCE_EXT,
	};
	XrSpatialCapabilityConfigurationAnchorEXT AnchorConfig{};
	AnchorConfig.type                  = XR_TYPE_SPATIAL_CAPABILITY_CONFIGURATION_ANCHOR_EXT;
	AnchorConfig.next                  = nullptr;
	AnchorConfig.capability            = XR_SPATIAL_CAPABILITY_ANCHOR_EXT;
	AnchorConfig.enabledComponentCount = UE_ARRAY_COUNT(AnchorComponents);
	AnchorConfig.enabledComponents     = AnchorComponents;

	const XrSpatialCapabilityConfigurationBaseHeaderEXT* ConfigPtrs[] = {
		reinterpret_cast<const XrSpatialCapabilityConfigurationBaseHeaderEXT*>(&AnchorConfig),
	};

	// Chain the persistence context if one exists - required for
	// LoadPersistedAnchor. Without it, new anchors still work.
	const bool bPersistenceChained = (PersistenceContext != XR_NULL_HANDLE);
	XrSpatialContextPersistenceConfigEXT PersistenceConfig{};
	if (bPersistenceChained)
	{
		PersistenceConfig.type                    = XR_TYPE_SPATIAL_CONTEXT_PERSISTENCE_CONFIG_EXT;
		PersistenceConfig.next                    = nullptr;
		PersistenceConfig.persistenceContextCount = 1;
		PersistenceConfig.persistenceContexts     = &PersistenceContext;
	}

	XrSpatialContextCreateInfoEXT CreateInfo{};
	CreateInfo.type                  = XR_TYPE_SPATIAL_CONTEXT_CREATE_INFO_EXT;
	CreateInfo.next                  = bPersistenceChained ? &PersistenceConfig : nullptr;
	CreateInfo.capabilityConfigCount = UE_ARRAY_COUNT(ConfigPtrs);
	CreateInfo.capabilityConfigs     = ConfigPtrs;
	UE_LOG(LogOpenXRSpatialEntities, Log,
		TEXT("BeginCreateSpatialContext: requesting capabilityConfigCount=%u, persistenceChained=%s, persistenceContextCount=%u"),
		CreateInfo.capabilityConfigCount,
		bPersistenceChained ? TEXT("yes") : TEXT("no"),
		bPersistenceChained ? PersistenceConfig.persistenceContextCount : 0u);
	UE_LOG(LogOpenXRSpatialEntities, Log,
		TEXT("BeginCreateSpatialContext:   config[0] capability=XR_SPATIAL_CAPABILITY_ANCHOR_EXT (%d), enabledComponentCount=%u, components={XR_SPATIAL_COMPONENT_TYPE_ANCHOR_EXT (%d), XR_SPATIAL_COMPONENT_TYPE_PERSISTENCE_EXT (%d)}"),
		static_cast<int32>(AnchorConfig.capability),
		AnchorConfig.enabledComponentCount,
		static_cast<int32>(XR_SPATIAL_COMPONENT_TYPE_ANCHOR_EXT),
		static_cast<int32>(XR_SPATIAL_COMPONENT_TYPE_PERSISTENCE_EXT));

	XrFutureEXT Future = XR_NULL_FUTURE_EXT;
	const XrResult Result = xrCreateSpatialContextAsyncEXT(Session, &CreateInfo, &Future);
	if (XR_FAILED(Result) || Future == XR_NULL_FUTURE_EXT)
	{
		UE_LOG(LogOpenXRSpatialEntities, Warning,
			TEXT("xrCreateSpatialContextAsyncEXT failed (XrResult=%d) with capabilityConfigCount=%u, persistenceChained=%s; spatial-entity plugin will be inactive for this session."),
			static_cast<int32>(Result),
			CreateInfo.capabilityConfigCount,
			bPersistenceChained ? TEXT("yes") : TEXT("no"));
		return;
	}

	UE_LOG(LogOpenXRSpatialEntities, Log,
		TEXT("xrCreateSpatialContextAsyncEXT submitted (future=%llu); awaiting completion."),
		FutureToAtom(Future));

	// Capture by value so OnDestroySession racing the future cannot make the
	// closure observe a partly-torn-down state.
	const XrSession CapturedSession = Session;
	PFN_xrCreateSpatialContextCompleteEXT CapturedComplete = xrCreateSpatialContextCompleteEXT;

	FuturePump.Submit(Future, [this, CapturedSession, CapturedComplete](XrFutureEXT InFuture, bool bWasCancelled)
	{
		check(IsInGameThread());
		if (bWasCancelled)
		{
			UE_LOG(LogOpenXRSpatialEntities, Log,
				TEXT("xrCreateSpatialContextCompleteEXT cancelled (future=%llu); session likely tore down before completion."),
				FutureToAtom(InFuture));
			return;
		}

		XrCreateSpatialContextCompletionEXT Completion{};
		Completion.type = XR_TYPE_CREATE_SPATIAL_CONTEXT_COMPLETION_EXT;

		const XrResult CompleteResult = CapturedComplete(CapturedSession, InFuture, &Completion);
		// Latch and wait for NotifyPermissionsGranted() rather than self-disable.
		if (Completion.futureResult == XR_ERROR_PERMISSION_INSUFFICIENT)
		{
			UE_LOG(LogOpenXRSpatialEntities, Warning,
				TEXT("xrCreateSpatialContextCompleteEXT returned XR_ERROR_PERMISSION_INSUFFICIENT; deferring retry until NotifyPermissionsGranted() is called."));
			bSpatialContextDeferredOnPermission = true;
			return;
		}
		if (XR_FAILED(CompleteResult) || XR_FAILED(Completion.futureResult))
		{
			UE_LOG(LogOpenXRSpatialEntities, Warning,
				TEXT("xrCreateSpatialContextCompleteEXT failed (CompleteResult=%d, futureResult=%d); plugin will no-op."),
				static_cast<int32>(CompleteResult), static_cast<int32>(Completion.futureResult));
			return;
		}

		SpatialContext = Completion.spatialContext;
		UE_LOG(LogOpenXRSpatialEntities, Log,
			TEXT("xrCreateSpatialContextCompleteEXT succeeded; spatial context is ready (handle=%p)."),
			SpatialContext);
	}, /*TimeoutSeconds=*/30.0, FString(TEXT("xrCreateSpatialContextAsyncEXT (anchor capability, persistence chained)")));
}

void FOpenXRSpatialEntities::BeginCreatePersistenceContext()
{
	check(Session != XR_NULL_HANDLE);
	check(xrCreateSpatialPersistenceContextAsyncEXT != nullptr);
	check(xrCreateSpatialPersistenceContextCompleteEXT != nullptr);

	// Latch up-front so the deferred-bootstrap path cannot double-fire
	// while this future is still in flight.
	bPersistenceContextRequested = true;

	XrSpatialPersistenceContextCreateInfoEXT CreateInfo{};
	CreateInfo.type  = XR_TYPE_SPATIAL_PERSISTENCE_CONTEXT_CREATE_INFO_EXT;
	CreateInfo.next  = nullptr;
	CreateInfo.scope = XR_SPATIAL_PERSISTENCE_SCOPE_LOCAL_ANCHORS_EXT;

	XrFutureEXT Future = XR_NULL_FUTURE_EXT;
	const XrResult Result = xrCreateSpatialPersistenceContextAsyncEXT(Session, &CreateInfo, &Future);
	if (XR_FAILED(Result) || Future == XR_NULL_FUTURE_EXT)
	{
		UE_LOG(LogOpenXRSpatialEntities, Warning,
			TEXT("xrCreateSpatialPersistenceContextAsyncEXT failed synchronously (XrResult=%d); proceeding without persistence."),
			static_cast<int32>(Result));
		// In-session anchors still need a spatial context.
		BeginCreateSpatialContext();
		return;
	}

	UE_LOG(LogOpenXRSpatialEntities, Log,
		TEXT("xrCreateSpatialPersistenceContextAsyncEXT submitted (future=%llu); awaiting completion."),
		FutureToAtom(Future));

	const XrSession CapturedSession = Session;
	PFN_xrCreateSpatialPersistenceContextCompleteEXT CapturedComplete = xrCreateSpatialPersistenceContextCompleteEXT;

	FuturePump.Submit(Future, [this, CapturedSession, CapturedComplete](XrFutureEXT InFuture, bool bWasCancelled)
	{
		check(IsInGameThread());
		if (bWasCancelled)
		{
			UE_LOG(LogOpenXRSpatialEntities, Log,
				TEXT("xrCreateSpatialPersistenceContextCompleteEXT cancelled (future=%llu); checking whether to retry spatial context creation."),
				FutureToAtom(InFuture));

			// If the session is still alive (some non-teardown CancelAll),
			// try the spatial context without persistence so anchors still work.
			if (Session != XR_NULL_HANDLE)
			{
				BeginCreateSpatialContext();
			}
			return;
		}

		XrCreateSpatialPersistenceContextCompletionEXT Completion{};
		Completion.type = XR_TYPE_CREATE_SPATIAL_PERSISTENCE_CONTEXT_COMPLETION_EXT;

		const XrResult CompleteResult = CapturedComplete(CapturedSession, InFuture, &Completion);
		if (XR_FAILED(CompleteResult) || XR_FAILED(Completion.futureResult)
			|| Completion.createResult != XR_SPATIAL_PERSISTENCE_CONTEXT_RESULT_SUCCESS_EXT)
		{
			UE_LOG(LogOpenXRSpatialEntities, Warning,
				TEXT("xrCreateSpatialPersistenceContextCompleteEXT failed (CompleteResult=%d, futureResult=%d, createResult=%d); proceeding without persistence."),
				static_cast<int32>(CompleteResult),
				static_cast<int32>(Completion.futureResult),
				static_cast<int32>(Completion.createResult));
			// Spatial context will be created with PersistenceContext = null.
		}
		else
		{
			PersistenceContext = Completion.persistenceContext;
			UE_LOG(LogOpenXRSpatialEntities, Log,
				TEXT("xrCreateSpatialPersistenceContextCompleteEXT succeeded; persistence context is ready (handle=%p)."),
				PersistenceContext);
		}

		BeginCreateSpatialContext();
	}, /*TimeoutSeconds=*/30.0, FString(TEXT("xrCreateSpatialPersistenceContextAsyncEXT (scope=LOCAL_ANCHORS)")));
}

void FOpenXRSpatialEntities::PersistAnchor(UOpenXRSpatialAnchor* Anchor, FPersistAnchorCallback OnComplete)
{
	const FOpenXRSpatialUuid EmptyUuid{};

	if (Anchor == nullptr || !Anchor->IsValidAnchor())
	{
		UE_LOG(LogOpenXRSpatialEntities, Warning,
			TEXT("PersistAnchor early-out: Anchor is %s; reporting Failed without calling the runtime."),
			(Anchor == nullptr) ? TEXT("nullptr") : TEXT("orphaned (IsValidAnchor=false)"));
		OnComplete(EOpenXRSpatialPersistResult::Failed, EmptyUuid);
		return;
	}
	if (PersistenceContext == XR_NULL_HANDLE || SpatialContext == XR_NULL_HANDLE
		|| xrPersistSpatialEntityAsyncEXT == nullptr || xrPersistSpatialEntityCompleteEXT == nullptr)
	{
		UE_LOG(LogOpenXRSpatialEntities, Warning,
			TEXT("PersistAnchor early-out: preconditions not ready (PersistenceContext=%s, SpatialContext=%s, xrPersistSpatialEntityAsyncEXT=%s, xrPersistSpatialEntityCompleteEXT=%s); reporting Failed without calling the runtime."),
			(PersistenceContext == XR_NULL_HANDLE) ? TEXT("NULL") : TEXT("ok"),
			(SpatialContext == XR_NULL_HANDLE) ? TEXT("NULL") : TEXT("ok"),
			(xrPersistSpatialEntityAsyncEXT == nullptr) ? TEXT("NULL") : TEXT("ok"),
			(xrPersistSpatialEntityCompleteEXT == nullptr) ? TEXT("NULL") : TEXT("ok"));
		OnComplete(EOpenXRSpatialPersistResult::Failed, EmptyUuid);
		return;
	}

	XrSpatialEntityPersistInfoEXT PersistInfo{};
	PersistInfo.type            = XR_TYPE_SPATIAL_ENTITY_PERSIST_INFO_EXT;
	PersistInfo.next            = nullptr;
	PersistInfo.spatialContext  = SpatialContext;
	PersistInfo.spatialEntityId = static_cast<XrSpatialEntityIdEXT>(Anchor->NativeGetEntityId());

	XrFutureEXT Future = XR_NULL_FUTURE_EXT;
	const XrResult Result = xrPersistSpatialEntityAsyncEXT(PersistenceContext, &PersistInfo, &Future);
	if (XR_FAILED(Result) || Future == XR_NULL_FUTURE_EXT)
	{
		UE_LOG(LogOpenXRSpatialEntities, Warning,
			TEXT("xrPersistSpatialEntityAsyncEXT failed (XrResult=%d); reporting Failed to caller."),
			static_cast<int32>(Result));
		OnComplete(EOpenXRSpatialPersistResult::Failed, EmptyUuid);
		return;
	}

	UE_LOG(LogOpenXRSpatialEntities, Log,
		TEXT("xrPersistSpatialEntityAsyncEXT submitted (future=%llu, spatialEntityId=%llu); awaiting completion."),
		FutureToAtom(Future),
		static_cast<uint64>(PersistInfo.spatialEntityId));

	const XrSpatialPersistenceContextEXT CapturedContext = PersistenceContext;
	PFN_xrPersistSpatialEntityCompleteEXT CapturedComplete = xrPersistSpatialEntityCompleteEXT;

	// Weak: the anchor can be destroyed before the future completes; the
	// closure still resolves the caller's promise but skips the cache write.
	TWeakObjectPtr<UOpenXRSpatialAnchor> WeakAnchor = Anchor;

	FuturePump.Submit(Future,
		[CapturedContext, CapturedComplete, WeakAnchor, OnComplete = MoveTemp(OnComplete)](XrFutureEXT InFuture, bool bWasCancelled) mutable
		{
			check(IsInGameThread());
			if (bWasCancelled)
			{
				OnComplete(EOpenXRSpatialPersistResult::Failed, FOpenXRSpatialUuid{});
				return;
			}

			XrPersistSpatialEntityCompletionEXT Completion{};
			Completion.type = XR_TYPE_PERSIST_SPATIAL_ENTITY_COMPLETION_EXT;

			const XrResult CompleteResult = CapturedComplete(CapturedContext, InFuture, &Completion);
			const EOpenXRSpatialPersistResult Mapped = MapPersistenceResult(
				XR_FAILED(CompleteResult) ? CompleteResult : Completion.futureResult,
				Completion.persistResult);

			if (Mapped != EOpenXRSpatialPersistResult::Success)
			{
				UE_LOG(LogOpenXRSpatialEntities, Warning,
					TEXT("PersistAnchor failed: completeResult=%d, futureResult=%d, persistResult=%d -> %s"),
					static_cast<int32>(CompleteResult),
					static_cast<int32>(Completion.futureResult),
					static_cast<int32>(Completion.persistResult),
					*UEnum::GetValueAsString(Mapped));
			}

			if (Mapped == EOpenXRSpatialPersistResult::Success)
			{
				const FOpenXRSpatialUuid NewUuid = UuidFromXrUuid(Completion.persistUuid);
				UE_LOG(LogOpenXRSpatialEntities, Log,
					TEXT("PersistAnchor succeeded: runtime committed uuid=%s"),
					*NewUuid.Guid.ToString(EGuidFormats::DigitsWithHyphens));
				if (UOpenXRSpatialAnchor* PinnedAnchor = WeakAnchor.Get())
				{
					PinnedAnchor->NativeSetPersistedUuid(NewUuid);
				}
				OnComplete(Mapped, NewUuid);
			}
			else
			{
				OnComplete(Mapped, FOpenXRSpatialUuid{});
			}
		},
		// Watchdog: Android XR's persistence service can accept the submission,
		// fail internally, and never mark the future Ready. Without this
		// timeout the OnComplete delegate hangs forever.
		/*TimeoutSeconds=*/15.0,
		FString::Printf(TEXT("xrPersistSpatialEntityAsyncEXT (spatialEntityId=%llu)"),
			static_cast<uint64>(PersistInfo.spatialEntityId)));
}

void FOpenXRSpatialEntities::UnpersistAnchor(const FOpenXRSpatialUuid& Uuid, FUnpersistAnchorCallback OnComplete)
{
	if (PersistenceContext == XR_NULL_HANDLE
		|| xrUnpersistSpatialEntityAsyncEXT == nullptr
		|| xrUnpersistSpatialEntityCompleteEXT == nullptr)
	{
		OnComplete(EOpenXRSpatialPersistResult::Failed);
		return;
	}
	if (!Uuid.IsValid())
	{
		OnComplete(EOpenXRSpatialPersistResult::UuidNotFound);
		return;
	}

	XrSpatialEntityUnpersistInfoEXT UnpersistInfo{};
	UnpersistInfo.type        = XR_TYPE_SPATIAL_ENTITY_UNPERSIST_INFO_EXT;
	UnpersistInfo.next        = nullptr;
	UnpersistInfo.persistUuid = XrUuidFromUuid(Uuid);

	XrFutureEXT Future = XR_NULL_FUTURE_EXT;
	const XrResult Result = xrUnpersistSpatialEntityAsyncEXT(PersistenceContext, &UnpersistInfo, &Future);
	if (XR_FAILED(Result) || Future == XR_NULL_FUTURE_EXT)
	{
		UE_LOG(LogOpenXRSpatialEntities, Warning,
			TEXT("xrUnpersistSpatialEntityAsyncEXT failed (XrResult=%d); reporting Failed."),
			static_cast<int32>(Result));
		OnComplete(EOpenXRSpatialPersistResult::Failed);
		return;
	}

	const XrSpatialPersistenceContextEXT CapturedContext = PersistenceContext;
	PFN_xrUnpersistSpatialEntityCompleteEXT CapturedComplete = xrUnpersistSpatialEntityCompleteEXT;
	const FOpenXRSpatialUuid TargetUuid = Uuid;

	FuturePump.Submit(Future,
		[this, CapturedContext, CapturedComplete, TargetUuid, OnComplete = MoveTemp(OnComplete)](XrFutureEXT InFuture, bool bWasCancelled) mutable
		{
			check(IsInGameThread());
			if (bWasCancelled)
			{
				OnComplete(EOpenXRSpatialPersistResult::Failed);
				return;
			}

			XrUnpersistSpatialEntityCompletionEXT Completion{};
			Completion.type = XR_TYPE_UNPERSIST_SPATIAL_ENTITY_COMPLETION_EXT;

			const XrResult CompleteResult = CapturedComplete(CapturedContext, InFuture, &Completion);
			const EOpenXRSpatialPersistResult Mapped = MapPersistenceResult(
				XR_FAILED(CompleteResult) ? CompleteResult : Completion.futureResult,
				Completion.unpersistResult);

			if (Mapped != EOpenXRSpatialPersistResult::Success)
			{
				UE_LOG(LogOpenXRSpatialEntities, Warning,
					TEXT("UnpersistAnchor failed: completeResult=%d, futureResult=%d, unpersistResult=%d -> %s"),
					static_cast<int32>(CompleteResult),
					static_cast<int32>(Completion.futureResult),
					static_cast<int32>(Completion.unpersistResult),
					*UEnum::GetValueAsString(Mapped));
			}

			if (Mapped == EOpenXRSpatialPersistResult::Success)
			{
				// The same UUID may be bound to multiple anchors if the
				// caller loaded it more than once; clear all matches.
				for (const TWeakObjectPtr<UOpenXRSpatialAnchor>& WeakAnchor : TrackedAnchors)
				{
					if (UOpenXRSpatialAnchor* PinnedAnchor = WeakAnchor.Get())
					{
						if (PinnedAnchor->GetPersistedUuid() == TargetUuid)
						{
							PinnedAnchor->NativeClearPersistedUuid();
						}
					}
				}
			}

			OnComplete(Mapped);
		},
		/*TimeoutSeconds=*/15.0,
		FString::Printf(TEXT("xrUnpersistSpatialEntityAsyncEXT (uuid=%s)"),
			*TargetUuid.Guid.ToString(EGuidFormats::DigitsWithHyphens)));
}

UOpenXRSpatialAnchor* FOpenXRSpatialEntities::CreateAnchor(UObject* Outer, const FTransform& InWorldTransform)
{
	if (!IsContextReady())
	{
		UE_LOG(LogOpenXRSpatialEntities, Warning,
			TEXT("CreateAnchor called before spatial context was ready; returning nullptr."));
		return nullptr;
	}
	if (LastTrackingSpace == XR_NULL_HANDLE || LastDisplayTime == 0)
	{
		UE_LOG(LogOpenXRSpatialEntities, Warning,
			TEXT("CreateAnchor called before any UpdateDeviceLocations frame produced a tracking space + display time; returning nullptr."));
		return nullptr;
	}
	check(xrCreateSpatialAnchorEXT != nullptr);

	FXRTrackingFrame TrackingFrame;
	if (!TryGetTrackingFrame(TrackingFrame))
	{
		UE_LOG(LogOpenXRSpatialEntities, Warning,
			TEXT("CreateAnchor failed: no XR tracking system is currently active."));
		return nullptr;
	}

	// Convert UE world to OpenXR tracking space.
	const FTransform TrackingTransform = InWorldTransform * TrackingFrame.TrackingToWorld.Inverse();
	const XrPosef TrackingPose = ToXrPose(TrackingTransform, TrackingFrame.WorldToMetersScale);

	XrSpatialAnchorCreateInfoEXT CreateInfo{};
	CreateInfo.type      = XR_TYPE_SPATIAL_ANCHOR_CREATE_INFO_EXT;
	CreateInfo.next      = nullptr;
	CreateInfo.baseSpace = LastTrackingSpace;
	CreateInfo.time      = LastDisplayTime;
	CreateInfo.pose      = TrackingPose;

	XrSpatialEntityIdEXT EntityId = 0;
	XrSpatialEntityEXT EntityHandle = XR_NULL_HANDLE;
	const XrResult Result = xrCreateSpatialAnchorEXT(SpatialContext, &CreateInfo, &EntityId, &EntityHandle);
	if (XR_FAILED(Result) || EntityHandle == XR_NULL_HANDLE)
	{
		UE_LOG(LogOpenXRSpatialEntities, Warning,
			TEXT("xrCreateSpatialAnchorEXT failed (XrResult=%d); returning nullptr."),
			static_cast<int32>(Result));
		return nullptr;
	}

	UOpenXRSpatialAnchor* Anchor = NewObject<UOpenXRSpatialAnchor>(Outer != nullptr ? Outer : GetTransientPackage());
	Anchor->NativeInitialize(EntityHandleToAtom(EntityHandle), static_cast<uint64>(EntityId));
	// Seed the pose so callers see a sane transform before the first
	// UpdateAnchorPoses snapshot lands.
	Anchor->NativeUpdatePose(TrackingTransform, EOpenXRSpatialAnchorTrackingState::Tracking);

	TrackedAnchors.Add(Anchor);

	UE_LOG(LogOpenXRSpatialEntities, Verbose,
		TEXT("Created spatial anchor (entityId=%llu, handle=%p)."),
		static_cast<uint64>(EntityId), EntityHandle);
	return Anchor;
}

void FOpenXRSpatialEntities::DestroyAnchor(UOpenXRSpatialAnchor* Anchor)
{
	if (Anchor == nullptr)
	{
		return;
	}

	const uint64 HandleAsAtom = Anchor->NativeGetEntityHandleAsAtom();
	if (HandleAsAtom != 0 && xrDestroySpatialEntityEXT != nullptr)
	{
		const XrSpatialEntityEXT EntityHandle = AtomToEntityHandle(HandleAsAtom);
		const XrResult Result = xrDestroySpatialEntityEXT(EntityHandle);
		if (XR_FAILED(Result))
		{
			UE_LOG(LogOpenXRSpatialEntities, Warning,
				TEXT("xrDestroySpatialEntityEXT failed (XrResult=%d); orphaning UObject anyway."),
				static_cast<int32>(Result));
		}
	}

	Anchor->NativeOrphan();

	// Remove the matching weak ref and prune stale ones along the way.
	TrackedAnchors.RemoveAll([Anchor](const TWeakObjectPtr<UOpenXRSpatialAnchor>& Weak)
	{
		return !Weak.IsValid() || Weak.Get() == Anchor;
	});
}

namespace
{
	/** RAII guard for an XrSpatialSnapshotEXT handle. */
	struct FSnapshotGuard
	{
		PFN_xrDestroySpatialSnapshotEXT Destroy = nullptr;
		XrSpatialSnapshotEXT            Snapshot = XR_NULL_HANDLE;

		~FSnapshotGuard()
		{
			if (Destroy != nullptr && Snapshot != XR_NULL_HANDLE)
			{
				Destroy(Snapshot);
			}
		}
	};
}

void FOpenXRSpatialEntities::LoadPersistedAnchor(UObject* Outer, const FOpenXRSpatialUuid& Uuid, FLoadAnchorCallback OnComplete)
{
	if (!Uuid.IsValid())
	{
		OnComplete(EOpenXRSpatialPersistResult::UuidNotFound, nullptr);
		return;
	}
	if (SpatialContext == XR_NULL_HANDLE
		|| xrCreateSpatialDiscoverySnapshotAsyncEXT == nullptr
		|| xrCreateSpatialDiscoverySnapshotCompleteEXT == nullptr
		|| xrCreateSpatialEntityFromIdEXT == nullptr
		|| xrQuerySpatialComponentDataEXT == nullptr
		|| xrDestroySpatialSnapshotEXT == nullptr)
	{
		OnComplete(EOpenXRSpatialPersistResult::Failed, nullptr);
		return;
	}
	// Snapshot completion needs per-frame tracking-space + display-time. Retry next frame.
	if (LastTrackingSpace == XR_NULL_HANDLE || LastDisplayTime == 0)
	{
		OnComplete(EOpenXRSpatialPersistResult::Failed, nullptr);
		return;
	}

	const XrSpatialComponentTypeEXT ComponentTypes[] = {
		XR_SPATIAL_COMPONENT_TYPE_PERSISTENCE_EXT,
		XR_SPATIAL_COMPONENT_TYPE_ANCHOR_EXT,
	};

	const XrUuidEXT UuidArray[] = { XrUuidFromUuid(Uuid) };

	XrSpatialDiscoveryPersistenceUuidFilterEXT UuidFilter{};
	UuidFilter.type               = XR_TYPE_SPATIAL_DISCOVERY_PERSISTENCE_UUID_FILTER_EXT;
	UuidFilter.next               = nullptr;
	UuidFilter.persistedUuidCount = 1;
	UuidFilter.persistedUuids     = UuidArray;

	XrSpatialDiscoverySnapshotCreateInfoEXT CreateInfo{};
	CreateInfo.type               = XR_TYPE_SPATIAL_DISCOVERY_SNAPSHOT_CREATE_INFO_EXT;
	CreateInfo.next               = &UuidFilter;
	CreateInfo.componentTypeCount = UE_ARRAY_COUNT(ComponentTypes);
	CreateInfo.componentTypes     = ComponentTypes;

	XrFutureEXT Future = XR_NULL_FUTURE_EXT;
	const XrResult Result = xrCreateSpatialDiscoverySnapshotAsyncEXT(SpatialContext, &CreateInfo, &Future);
	if (XR_FAILED(Result) || Future == XR_NULL_FUTURE_EXT)
	{
		UE_LOG(LogOpenXRSpatialEntities, Warning,
			TEXT("xrCreateSpatialDiscoverySnapshotAsyncEXT failed (XrResult=%d) for LoadPersistedAnchor; reporting Failed."),
			static_cast<int32>(Result));
		OnComplete(EOpenXRSpatialPersistResult::Failed, nullptr);
		return;
	}

	// WeakOuter: an editor reload / PIE end can GC Outer before the
	// snapshot resolves. Falls back to GetTransientPackage() if stale.
	const XrSpatialContextEXT CapturedContext = SpatialContext;
	PFN_xrCreateSpatialDiscoverySnapshotCompleteEXT CapturedComplete = xrCreateSpatialDiscoverySnapshotCompleteEXT;
	PFN_xrCreateSpatialEntityFromIdEXT CapturedFromId = xrCreateSpatialEntityFromIdEXT;
	PFN_xrQuerySpatialComponentDataEXT CapturedQuery = xrQuerySpatialComponentDataEXT;
	PFN_xrDestroySpatialSnapshotEXT CapturedDestroy = xrDestroySpatialSnapshotEXT;
	const FOpenXRSpatialUuid TargetUuid = Uuid;
	TWeakObjectPtr<UObject> WeakOuter = Outer;

	FuturePump.Submit(Future,
		[this, WeakOuter, TargetUuid, CapturedContext, CapturedComplete, CapturedFromId, CapturedQuery, CapturedDestroy,
			OnComplete = MoveTemp(OnComplete)](XrFutureEXT InFuture, bool bWasCancelled) mutable
		{
			check(IsInGameThread());
			if (bWasCancelled)
			{
				OnComplete(EOpenXRSpatialPersistResult::Failed, nullptr);
				return;
			}

			XrCreateSpatialDiscoverySnapshotCompletionInfoEXT CompletionInfo{};
			CompletionInfo.type      = XR_TYPE_CREATE_SPATIAL_DISCOVERY_SNAPSHOT_COMPLETION_INFO_EXT;
			CompletionInfo.next      = nullptr;
			CompletionInfo.baseSpace = LastTrackingSpace;
			CompletionInfo.time      = LastDisplayTime;
			CompletionInfo.future    = InFuture;

			XrCreateSpatialDiscoverySnapshotCompletionEXT Completion{};
			Completion.type = XR_TYPE_CREATE_SPATIAL_DISCOVERY_SNAPSHOT_COMPLETION_EXT;

			const XrResult CompleteResult = CapturedComplete(CapturedContext, &CompletionInfo, &Completion);
			if (XR_FAILED(CompleteResult) || XR_FAILED(Completion.futureResult) || Completion.snapshot == XR_NULL_HANDLE)
			{
				const XrResult EffectiveResult = XR_FAILED(CompleteResult) ? CompleteResult : Completion.futureResult;
				const EOpenXRSpatialPersistResult Mapped = MapXrResultToPersistResult(EffectiveResult);
				UE_LOG(LogOpenXRSpatialEntities, Warning,
					TEXT("LoadPersistedAnchor: xrCreateSpatialDiscoverySnapshotCompleteEXT failed (completeResult=%d, futureResult=%d) -> %s"),
					static_cast<int32>(CompleteResult), static_cast<int32>(Completion.futureResult),
					*UEnum::GetValueAsString(Mapped));
				OnComplete(Mapped, nullptr);
				return;
			}

			FSnapshotGuard SnapshotGuard{ CapturedDestroy, Completion.snapshot };

			// Two-call: learn the count first, then populate.
			XrSpatialComponentDataQueryConditionEXT QueryCondition{};
			const XrSpatialComponentTypeEXT QueryComponents[] = { XR_SPATIAL_COMPONENT_TYPE_PERSISTENCE_EXT };
			QueryCondition.type               = XR_TYPE_SPATIAL_COMPONENT_DATA_QUERY_CONDITION_EXT;
			QueryCondition.next               = nullptr;
			QueryCondition.componentTypeCount = UE_ARRAY_COUNT(QueryComponents);
			QueryCondition.componentTypes     = QueryComponents;

			XrSpatialComponentDataQueryResultEXT CountResult{};
			CountResult.type = XR_TYPE_SPATIAL_COMPONENT_DATA_QUERY_RESULT_EXT;

			XrResult LocalResult = CapturedQuery(SnapshotGuard.Snapshot, &QueryCondition, &CountResult);
			if (XR_FAILED(LocalResult))
			{
				const EOpenXRSpatialPersistResult Mapped = MapXrResultToPersistResult(LocalResult);
				UE_LOG(LogOpenXRSpatialEntities, Warning,
					TEXT("LoadPersistedAnchor: xrQuerySpatialComponentDataEXT (count) failed (%d) -> %s"),
					static_cast<int32>(LocalResult), *UEnum::GetValueAsString(Mapped));
				OnComplete(Mapped, nullptr);
				return;
			}
			if (CountResult.entityIdCountOutput == 0)
			{
				UE_LOG(LogOpenXRSpatialEntities, Warning,
					TEXT("LoadPersistedAnchor: runtime returned 0 entities for uuid=%s; the runtime does not advertise this UUID in the persistence store."),
					*TargetUuid.Guid.ToString(EGuidFormats::DigitsWithHyphens));
				OnComplete(EOpenXRSpatialPersistResult::UuidNotFound, nullptr);
				return;
			}

			const int32 Count = static_cast<int32>(CountResult.entityIdCountOutput);
			TArray<XrSpatialEntityIdEXT> EntityIds;
			TArray<XrSpatialEntityTrackingStateEXT> EntityStates;
			TArray<XrSpatialPersistenceDataEXT> PersistenceData;
			EntityIds.SetNumZeroed(Count);
			EntityStates.SetNumZeroed(Count);
			PersistenceData.SetNumZeroed(Count);

			XrSpatialComponentPersistenceListEXT PersistenceList{};
			PersistenceList.type             = XR_TYPE_SPATIAL_COMPONENT_PERSISTENCE_LIST_EXT;
			PersistenceList.next             = nullptr;
			PersistenceList.persistDataCount = Count;
			PersistenceList.persistData      = PersistenceData.GetData();

			XrSpatialComponentDataQueryResultEXT QueryResult{};
			QueryResult.type                     = XR_TYPE_SPATIAL_COMPONENT_DATA_QUERY_RESULT_EXT;
			QueryResult.next                     = &PersistenceList;
			QueryResult.entityIdCapacityInput    = Count;
			QueryResult.entityIds                = EntityIds.GetData();
			QueryResult.entityStateCapacityInput = Count;
			QueryResult.entityStates             = EntityStates.GetData();

			LocalResult = CapturedQuery(SnapshotGuard.Snapshot, &QueryCondition, &QueryResult);
			if (XR_FAILED(LocalResult))
			{
				const EOpenXRSpatialPersistResult Mapped = MapXrResultToPersistResult(LocalResult);
				UE_LOG(LogOpenXRSpatialEntities, Warning,
					TEXT("LoadPersistedAnchor: xrQuerySpatialComponentDataEXT (populate) failed (%d) -> %s"),
					static_cast<int32>(LocalResult), *UEnum::GetValueAsString(Mapped));
				OnComplete(Mapped, nullptr);
				return;
			}

			// Find the entry whose UUID matches what the caller asked for.
			// The runtime should only return entities matching our filter,
			// but iterate defensively. Clamp to the runtime-reported count
			// rather than the requested capacity so we never read past the
			// zero-initialised tail.
			const int32 ResultCount = FMath::Min<int32>(static_cast<int32>(QueryResult.entityIdCountOutput), Count);
			int32 MatchIndex = INDEX_NONE;
			for (int32 i = 0; i < ResultCount; ++i)
			{
				if (UuidFromXrUuid(PersistenceData[i].persistUuid) == TargetUuid
					&& PersistenceData[i].persistState == XR_SPATIAL_PERSISTENCE_STATE_LOADED_EXT)
				{
					MatchIndex = i;
					break;
				}
			}
			if (MatchIndex == INDEX_NONE)
			{
				// Dump returns so a UUID byte-order mismatch or a non-LOADED
				// state is visible in the log instead of swallowed.
				FString ReturnedSummary;
				for (int32 i = 0; i < ResultCount; ++i)
				{
					const FOpenXRSpatialUuid ReturnedUuid = UuidFromXrUuid(PersistenceData[i].persistUuid);
					ReturnedSummary += FString::Printf(TEXT("%s[uuid=%s state=%d entityId=%llu]"),
						i == 0 ? TEXT("") : TEXT(", "),
						*ReturnedUuid.Guid.ToString(EGuidFormats::DigitsWithHyphens),
						static_cast<int32>(PersistenceData[i].persistState),
						static_cast<uint64>(EntityIds[i]));
				}
				UE_LOG(LogOpenXRSpatialEntities, Warning,
					TEXT("LoadPersistedAnchor: requested uuid=%s, runtime returned %d entries but none matched + LOADED. Returned: %s"),
					*TargetUuid.Guid.ToString(EGuidFormats::DigitsWithHyphens),
					ResultCount,
					*ReturnedSummary);
				OnComplete(EOpenXRSpatialPersistResult::UuidNotFound, nullptr);
				return;
			}

			XrSpatialEntityFromIdCreateInfoEXT FromIdInfo{};
			FromIdInfo.type     = XR_TYPE_SPATIAL_ENTITY_FROM_ID_CREATE_INFO_EXT;
			FromIdInfo.next     = nullptr;
			FromIdInfo.entityId = EntityIds[MatchIndex];

			XrSpatialEntityEXT EntityHandle = XR_NULL_HANDLE;
			LocalResult = CapturedFromId(CapturedContext, &FromIdInfo, &EntityHandle);
			if (XR_FAILED(LocalResult) || EntityHandle == XR_NULL_HANDLE)
			{
				const EOpenXRSpatialPersistResult Mapped = MapXrResultToPersistResult(LocalResult);
				UE_LOG(LogOpenXRSpatialEntities, Warning,
					TEXT("LoadPersistedAnchor: xrCreateSpatialEntityFromIdEXT failed (%d) -> %s"),
					static_cast<int32>(LocalResult), *UEnum::GetValueAsString(Mapped));
				OnComplete(Mapped, nullptr);
				return;
			}

			UObject* PinnedOuter = WeakOuter.Get();
			UOpenXRSpatialAnchor* Anchor = NewObject<UOpenXRSpatialAnchor>(PinnedOuter != nullptr ? PinnedOuter : GetTransientPackage());
			Anchor->NativeInitialize(EntityHandleToAtom(EntityHandle), static_cast<uint64>(EntityIds[MatchIndex]));
			// The matched UUID identifies the anchor in the persistence store,
			// so cache it for GetPersistedUuid / UnpersistAnchor.
			Anchor->NativeSetPersistedUuid(TargetUuid);
			TrackedAnchors.Add(Anchor);
			OnComplete(EOpenXRSpatialPersistResult::Success, Anchor);
		},
		/*TimeoutSeconds=*/15.0,
		FString::Printf(TEXT("xrCreateSpatialDiscoverySnapshotAsyncEXT (LoadPersistedAnchor, uuid=%s)"),
			*TargetUuid.Guid.ToString(EGuidFormats::DigitsWithHyphens)));
}

void FOpenXRSpatialEntities::EnumeratePersistedAnchors(FEnumerateAnchorsCallback OnComplete)
{
	if (SpatialContext == XR_NULL_HANDLE
		|| xrCreateSpatialDiscoverySnapshotAsyncEXT == nullptr
		|| xrCreateSpatialDiscoverySnapshotCompleteEXT == nullptr
		|| xrQuerySpatialComponentDataEXT == nullptr
		|| xrDestroySpatialSnapshotEXT == nullptr)
	{
		OnComplete(EOpenXRSpatialPersistResult::Failed, TArray<FOpenXRSpatialUuid>{});
		return;
	}
	if (LastTrackingSpace == XR_NULL_HANDLE || LastDisplayTime == 0)
	{
		OnComplete(EOpenXRSpatialPersistResult::Failed, TArray<FOpenXRSpatialUuid>{});
		return;
	}

	const XrSpatialComponentTypeEXT ComponentTypes[] = { XR_SPATIAL_COMPONENT_TYPE_PERSISTENCE_EXT };

	XrSpatialDiscoverySnapshotCreateInfoEXT CreateInfo{};
	CreateInfo.type               = XR_TYPE_SPATIAL_DISCOVERY_SNAPSHOT_CREATE_INFO_EXT;
	CreateInfo.next               = nullptr;
	CreateInfo.componentTypeCount = UE_ARRAY_COUNT(ComponentTypes);
	CreateInfo.componentTypes     = ComponentTypes;

	XrFutureEXT Future = XR_NULL_FUTURE_EXT;
	const XrResult Result = xrCreateSpatialDiscoverySnapshotAsyncEXT(SpatialContext, &CreateInfo, &Future);
	if (XR_FAILED(Result) || Future == XR_NULL_FUTURE_EXT)
	{
		OnComplete(EOpenXRSpatialPersistResult::Failed, TArray<FOpenXRSpatialUuid>{});
		return;
	}

	const XrSpatialContextEXT CapturedContext = SpatialContext;
	PFN_xrCreateSpatialDiscoverySnapshotCompleteEXT CapturedComplete = xrCreateSpatialDiscoverySnapshotCompleteEXT;
	PFN_xrQuerySpatialComponentDataEXT CapturedQuery = xrQuerySpatialComponentDataEXT;
	PFN_xrDestroySpatialSnapshotEXT CapturedDestroy = xrDestroySpatialSnapshotEXT;

	FuturePump.Submit(Future,
		[this, CapturedContext, CapturedComplete, CapturedQuery, CapturedDestroy,
			OnComplete = MoveTemp(OnComplete)](XrFutureEXT InFuture, bool bWasCancelled) mutable
		{
			check(IsInGameThread());
			TArray<FOpenXRSpatialUuid> Empty;
			if (bWasCancelled)
			{
				OnComplete(EOpenXRSpatialPersistResult::Failed, Empty);
				return;
			}

			XrCreateSpatialDiscoverySnapshotCompletionInfoEXT CompletionInfo{};
			CompletionInfo.type      = XR_TYPE_CREATE_SPATIAL_DISCOVERY_SNAPSHOT_COMPLETION_INFO_EXT;
			CompletionInfo.next      = nullptr;
			CompletionInfo.baseSpace = LastTrackingSpace;
			CompletionInfo.time      = LastDisplayTime;
			CompletionInfo.future    = InFuture;

			XrCreateSpatialDiscoverySnapshotCompletionEXT Completion{};
			Completion.type = XR_TYPE_CREATE_SPATIAL_DISCOVERY_SNAPSHOT_COMPLETION_EXT;

			XrResult LocalResult = CapturedComplete(CapturedContext, &CompletionInfo, &Completion);
			if (XR_FAILED(LocalResult) || XR_FAILED(Completion.futureResult) || Completion.snapshot == XR_NULL_HANDLE)
			{
				const XrResult EffectiveResult = XR_FAILED(LocalResult) ? LocalResult : Completion.futureResult;
				const EOpenXRSpatialPersistResult Mapped = MapXrResultToPersistResult(EffectiveResult);
				UE_LOG(LogOpenXRSpatialEntities, Warning,
					TEXT("EnumeratePersistedAnchors: xrCreateSpatialDiscoverySnapshotCompleteEXT failed (completeResult=%d, futureResult=%d) -> %s"),
					static_cast<int32>(LocalResult), static_cast<int32>(Completion.futureResult),
					*UEnum::GetValueAsString(Mapped));
				OnComplete(Mapped, Empty);
				return;
			}

			FSnapshotGuard SnapshotGuard{ CapturedDestroy, Completion.snapshot };

			// First query for size.
			const XrSpatialComponentTypeEXT QueryComponents[] = { XR_SPATIAL_COMPONENT_TYPE_PERSISTENCE_EXT };
			XrSpatialComponentDataQueryConditionEXT QueryCondition{};
			QueryCondition.type               = XR_TYPE_SPATIAL_COMPONENT_DATA_QUERY_CONDITION_EXT;
			QueryCondition.next               = nullptr;
			QueryCondition.componentTypeCount = UE_ARRAY_COUNT(QueryComponents);
			QueryCondition.componentTypes     = QueryComponents;

			XrSpatialComponentDataQueryResultEXT CountResult{};
			CountResult.type = XR_TYPE_SPATIAL_COMPONENT_DATA_QUERY_RESULT_EXT;

			LocalResult = CapturedQuery(SnapshotGuard.Snapshot, &QueryCondition, &CountResult);
			if (XR_FAILED(LocalResult))
			{
				const EOpenXRSpatialPersistResult Mapped = MapXrResultToPersistResult(LocalResult);
				UE_LOG(LogOpenXRSpatialEntities, Warning,
					TEXT("EnumeratePersistedAnchors: xrQuerySpatialComponentDataEXT (count) failed (%d) -> %s"),
					static_cast<int32>(LocalResult), *UEnum::GetValueAsString(Mapped));
				OnComplete(Mapped, Empty);
				return;
			}

			const int32 Count = static_cast<int32>(CountResult.entityIdCountOutput);
			if (Count == 0)
			{
				OnComplete(EOpenXRSpatialPersistResult::Success, Empty);
				return;
			}

			TArray<XrSpatialEntityIdEXT> EntityIds;
			TArray<XrSpatialEntityTrackingStateEXT> EntityStates;
			TArray<XrSpatialPersistenceDataEXT> PersistenceData;
			EntityIds.SetNumZeroed(Count);
			EntityStates.SetNumZeroed(Count);
			PersistenceData.SetNumZeroed(Count);

			XrSpatialComponentPersistenceListEXT PersistenceList{};
			PersistenceList.type             = XR_TYPE_SPATIAL_COMPONENT_PERSISTENCE_LIST_EXT;
			PersistenceList.next             = nullptr;
			PersistenceList.persistDataCount = Count;
			PersistenceList.persistData      = PersistenceData.GetData();

			XrSpatialComponentDataQueryResultEXT QueryResult{};
			QueryResult.type                     = XR_TYPE_SPATIAL_COMPONENT_DATA_QUERY_RESULT_EXT;
			QueryResult.next                     = &PersistenceList;
			QueryResult.entityIdCapacityInput    = Count;
			QueryResult.entityIds                = EntityIds.GetData();
			QueryResult.entityStateCapacityInput = Count;
			QueryResult.entityStates             = EntityStates.GetData();

			LocalResult = CapturedQuery(SnapshotGuard.Snapshot, &QueryCondition, &QueryResult);
			if (XR_FAILED(LocalResult))
			{
				const EOpenXRSpatialPersistResult Mapped = MapXrResultToPersistResult(LocalResult);
				UE_LOG(LogOpenXRSpatialEntities, Warning,
					TEXT("EnumeratePersistedAnchors: xrQuerySpatialComponentDataEXT (populate) failed (%d) -> %s"),
					static_cast<int32>(LocalResult), *UEnum::GetValueAsString(Mapped));
				OnComplete(Mapped, Empty);
				return;
			}

			const int32 ResultCount = FMath::Min<int32>(static_cast<int32>(QueryResult.entityIdCountOutput), Count);
			TArray<FOpenXRSpatialUuid> Uuids;
			Uuids.Reserve(ResultCount);
			for (int32 i = 0; i < ResultCount; ++i)
			{
				if (PersistenceData[i].persistState == XR_SPATIAL_PERSISTENCE_STATE_LOADED_EXT)
				{
					Uuids.Add(UuidFromXrUuid(PersistenceData[i].persistUuid));
				}
			}

			OnComplete(EOpenXRSpatialPersistResult::Success, Uuids);
		},
		/*TimeoutSeconds=*/15.0,
		FString(TEXT("xrCreateSpatialDiscoverySnapshotAsyncEXT (EnumeratePersistedAnchors, no UUID filter)")));
}

void FOpenXRSpatialEntities::NotifyPermissionsGranted()
{
	check(IsInGameThread());
	// Persistence-context state is intentionally NOT in the guard: spatial
	// context creation works with or without persistence, and the deferral
	// can fire in either configuration.
	if (!bSpatialContextDeferredOnPermission || SpatialContext != XR_NULL_HANDLE)
	{
		return;
	}
	bSpatialContextDeferredOnPermission = false;
	UE_LOG(LogOpenXRSpatialEntities, Log,
		TEXT("Retrying BeginCreateSpatialContext after NotifyPermissionsGranted()."));
	BeginCreateSpatialContext();
}

void FOpenXRSpatialEntities::UpdateAnchorPoses(XrTime DisplayTime, XrSpace TrackingSpace)
{
	check(SpatialContext != XR_NULL_HANDLE);
	check(xrCreateSpatialUpdateSnapshotEXT != nullptr);
	check(xrQuerySpatialComponentDataEXT != nullptr);
	check(xrDestroySpatialSnapshotEXT != nullptr);

	FXRTrackingFrame TrackingFrame;
	if (!TryGetTrackingFrame(TrackingFrame))
	{
		return;
	}

	// Build the entity list for this frame, dropping stale weak references.
	TArray<XrSpatialEntityEXT> Entities;
	TArray<UOpenXRSpatialAnchor*> AnchorsByIndex;
	Entities.Reserve(TrackedAnchors.Num());
	AnchorsByIndex.Reserve(TrackedAnchors.Num());

	for (int32 Index = TrackedAnchors.Num() - 1; Index >= 0; --Index)
	{
		UOpenXRSpatialAnchor* Anchor = TrackedAnchors[Index].Get();
		if (Anchor == nullptr)
		{
			TrackedAnchors.RemoveAtSwap(Index, EAllowShrinking::No);
			continue;
		}
		const uint64 HandleAsAtom = Anchor->NativeGetEntityHandleAsAtom();
		if (HandleAsAtom == 0)
		{
			TrackedAnchors.RemoveAtSwap(Index, EAllowShrinking::No);
			continue;
		}
		Entities.Add(AtomToEntityHandle(HandleAsAtom));
		AnchorsByIndex.Add(Anchor);
	}

	if (Entities.Num() == 0)
	{
		return;
	}

	const XrSpatialComponentTypeEXT AnchorComponents[] = { XR_SPATIAL_COMPONENT_TYPE_ANCHOR_EXT };
	XrSpatialUpdateSnapshotCreateInfoEXT SnapshotInfo{};
	SnapshotInfo.type               = XR_TYPE_SPATIAL_UPDATE_SNAPSHOT_CREATE_INFO_EXT;
	SnapshotInfo.next               = nullptr;
	SnapshotInfo.entityCount        = Entities.Num();
	SnapshotInfo.entities           = Entities.GetData();
	SnapshotInfo.componentTypeCount = UE_ARRAY_COUNT(AnchorComponents);
	SnapshotInfo.componentTypes     = AnchorComponents;
	SnapshotInfo.baseSpace          = TrackingSpace;
	SnapshotInfo.time               = DisplayTime;

	XrSpatialSnapshotEXT Snapshot = XR_NULL_HANDLE;
	XrResult Result = xrCreateSpatialUpdateSnapshotEXT(SpatialContext, &SnapshotInfo, &Snapshot);
	if (XR_FAILED(Result) || Snapshot == XR_NULL_HANDLE)
	{
		UE_LOG(LogOpenXRSpatialEntities, Verbose,
			TEXT("xrCreateSpatialUpdateSnapshotEXT failed (XrResult=%d); skipping anchor pose update this frame."),
			static_cast<int32>(Result));
		return;
	}

	FSnapshotGuard SnapshotGuard{ xrDestroySpatialSnapshotEXT, Snapshot };

	XrSpatialComponentDataQueryConditionEXT QueryCondition{};
	QueryCondition.type               = XR_TYPE_SPATIAL_COMPONENT_DATA_QUERY_CONDITION_EXT;
	QueryCondition.next               = nullptr;
	QueryCondition.componentTypeCount = UE_ARRAY_COUNT(AnchorComponents);
	QueryCondition.componentTypes     = AnchorComponents;

	// Two-call enumerate required: some runtimes return zero entries if the
	// caller pre-allocates without first asking for the count.
	XrSpatialComponentDataQueryResultEXT CountResult{};
	CountResult.type = XR_TYPE_SPATIAL_COMPONENT_DATA_QUERY_RESULT_EXT;

	Result = xrQuerySpatialComponentDataEXT(SnapshotGuard.Snapshot, &QueryCondition, &CountResult);
	if (XR_FAILED(Result))
	{
		UE_LOG(LogOpenXRSpatialEntities, Verbose,
			TEXT("xrQuerySpatialComponentDataEXT (count) failed (XrResult=%d); skipping pose update this frame."),
			static_cast<int32>(Result));
		return;
	}

	if (CountResult.entityIdCountOutput == 0)
	{
		return;
	}

	const int32 Count = static_cast<int32>(CountResult.entityIdCountOutput);
	TArray<XrSpatialEntityIdEXT> EntityIds;
	TArray<XrSpatialEntityTrackingStateEXT> EntityStates;
	TArray<XrPosef> Locations;
	EntityIds.SetNumZeroed(Count);
	EntityStates.SetNumZeroed(Count);
	Locations.SetNumZeroed(Count);

	XrSpatialComponentAnchorListEXT AnchorList{};
	AnchorList.type          = XR_TYPE_SPATIAL_COMPONENT_ANCHOR_LIST_EXT;
	AnchorList.next          = nullptr;
	AnchorList.locationCount = Locations.Num();
	AnchorList.locations     = Locations.GetData();

	XrSpatialComponentDataQueryResultEXT QueryResult{};
	QueryResult.type                     = XR_TYPE_SPATIAL_COMPONENT_DATA_QUERY_RESULT_EXT;
	QueryResult.next                     = &AnchorList;
	QueryResult.entityIdCapacityInput    = EntityIds.Num();
	QueryResult.entityIds                = EntityIds.GetData();
	QueryResult.entityStateCapacityInput = EntityStates.Num();
	QueryResult.entityStates             = EntityStates.GetData();

	Result = xrQuerySpatialComponentDataEXT(SnapshotGuard.Snapshot, &QueryCondition, &QueryResult);
	if (XR_SUCCEEDED(Result))
	{
		// Clamp by the buffer capacities we allocated. The OpenXR two-call
		// enumerate convention says countOutput <= capacityInput on SUCCESS,
		// but a non-compliant runtime that writes back a higher count would
		// otherwise drive OOB reads on EntityIds / EntityStates / Locations
		// below (all three are sized to Count).
		const int32 ResultCount = FMath::Min3<int32>(
			static_cast<int32>(QueryResult.entityIdCountOutput),
			EntityIds.Num(),
			AnchorsByIndex.Num());

		// One-shot diagnostic per anchor: stored ID/handle vs what the
		// runtime returned, to surface ID-mismatch bugs early.
		for (UOpenXRSpatialAnchor* Candidate : AnchorsByIndex)
		{
			if (Candidate == nullptr || Candidate->bHasLoggedFirstSnapshot)
			{
				continue;
			}
			Candidate->bHasLoggedFirstSnapshot = true;
			FString ReturnedIds;
			for (uint32 i = 0; i < QueryResult.entityIdCountOutput && i < static_cast<uint32>(EntityIds.Num()); ++i)
			{
				ReturnedIds += FString::Printf(TEXT("%s%llu"),
					ReturnedIds.IsEmpty() ? TEXT("") : TEXT(","),
					static_cast<uint64>(EntityIds[i]));
			}
			UE_LOG(LogOpenXRSpatialEntities, Log,
				TEXT("UpdateAnchorPoses: first snapshot for %s storedId=%llu storedHandle=%llu tracked=%d queryEntityIdCountOutput=%u returnedIds=[%s]"),
				*Candidate->GetName(),
				Candidate->NativeGetEntityId(),
				Candidate->NativeGetEntityHandleAsAtom(),
				AnchorsByIndex.Num(),
				QueryResult.entityIdCountOutput,
				*ReturnedIds);
		}

		for (int32 Index = 0; Index < ResultCount; ++Index)
		{
			// Runtime is not required to preserve input order, so linear-lookup.
			const XrSpatialEntityIdEXT IdReturned = EntityIds[Index];
			UOpenXRSpatialAnchor* MatchedAnchor = nullptr;
			for (UOpenXRSpatialAnchor* Candidate : AnchorsByIndex)
			{
				if (Candidate != nullptr && Candidate->NativeGetEntityId() == IdReturned)
				{
					MatchedAnchor = Candidate;
					break;
				}
			}
			if (MatchedAnchor == nullptr)
			{
				continue;
			}

			// Store tracking-space; GetCurrentWorldTransform composes the
			// live TrackingToWorld on each read.
			const FTransform TrackingTransform = ToFTransform(Locations[Index], TrackingFrame.WorldToMetersScale);

			EOpenXRSpatialAnchorTrackingState State = EOpenXRSpatialAnchorTrackingState::Unknown;
			switch (EntityStates[Index])
			{
				case XR_SPATIAL_ENTITY_TRACKING_STATE_TRACKING_EXT: State = EOpenXRSpatialAnchorTrackingState::Tracking; break;
				case XR_SPATIAL_ENTITY_TRACKING_STATE_PAUSED_EXT:   State = EOpenXRSpatialAnchorTrackingState::Paused;   break;
				case XR_SPATIAL_ENTITY_TRACKING_STATE_STOPPED_EXT:  State = EOpenXRSpatialAnchorTrackingState::Stopped;  break;
				default: break;
			}

			MatchedAnchor->NativeUpdatePose(TrackingTransform, State);
		}
	}
	else
	{
		UE_LOG(LogOpenXRSpatialEntities, Verbose,
			TEXT("xrQuerySpatialComponentDataEXT failed (XrResult=%d); skipping pose update this frame."),
			static_cast<int32>(Result));
	}
}
