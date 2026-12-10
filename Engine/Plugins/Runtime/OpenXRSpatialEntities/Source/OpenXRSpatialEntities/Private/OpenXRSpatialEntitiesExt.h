// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

// =============================================================================
// Vendored declarations for the OpenXR XR_EXT_spatial_entity extension family.
//
// The engine currently ships <openxr/openxr.h> at version 1.1.46
// (Engine/Source/ThirdParty/OpenXR/include/openxr/openxr.h). The spatial-entity
// EXT family was registered in OpenXR 1.1.50+. To avoid touching the
// third-party submodule, this header forward-declares only the handle types,
// enum tokens, structs, and PFN_* function-pointer typedefs that this plugin
// actually calls. All function entry points are resolved at runtime via
// xrGetInstanceProcAddr; nothing here links against the loader.
//
// When the engine bumps its bundled openxr.h to a version that includes the
// EXT family natively, this file's contents can be deleted entirely (the
// preprocessor guards below will skip the local declarations).
//
// Precedent for this pattern:
//   Engine/Plugins/Runtime/OpenXR/Source/OpenXRHMD/Internal/Epic_openxr.h
//
// Each block links to the canonical Khronos man page so the local declarations
// can be cross-checked against upstream during maintenance.
// =============================================================================

#include <openxr/openxr.h>

// -----------------------------------------------------------------------------
// XR_EXT_spatial_entity (base)
//   https://registry.khronos.org/OpenXR/specs/1.1/man/html/XR_EXT_spatial_entity.html
// -----------------------------------------------------------------------------
#ifndef XR_EXT_spatial_entity

#define XR_EXT_spatial_entity 1
#define XR_EXT_SPATIAL_ENTITY_EXTENSION_NAME "XR_EXT_spatial_entity"

XR_DEFINE_HANDLE(XrSpatialContextEXT)
XR_DEFINE_HANDLE(XrSpatialSnapshotEXT)
XR_DEFINE_ATOM(XrSpatialEntityIdEXT)

// XrUuidEXT was promoted to XrUuid in core, but pre-1.1.50 headers don't have
// it. Define a local alias only if absent.
#ifndef XR_UUID_SIZE
#define XR_UUID_SIZE 16
typedef struct XrUuidEXT
{
	uint8_t data[XR_UUID_SIZE];
} XrUuidEXT;
#endif

// XrSpatialCapabilityEXT is declared by XR_EXT_spatial_entity but has no
// values of its own; values are contributed by extending extensions
// (e.g. XR_EXT_spatial_anchor contributes XR_SPATIAL_CAPABILITY_ANCHOR_EXT).
// We declare only the values we currently consume; runtime values we don't
// recognise will still be returned by xrEnumerateSpatialCapabilitiesEXT and
// can be logged for diagnostics.
//
// Numerical values come from the OpenXR registry convention
// (1000000000 + (extnumber - 1) * 1000 + offset), e.g.
// XR_EXT_spatial_anchor extnumber = 763, offset 0 -> 1000762000.
typedef enum XrSpatialCapabilityEXT
{
	XR_SPATIAL_CAPABILITY_ANCHOR_EXT      = 1000762000,
	XR_SPATIAL_CAPABILITY_MAX_ENUM_EXT    = 0x7FFFFFFF
} XrSpatialCapabilityEXT;

typedef XrResult (XRAPI_PTR *PFN_xrEnumerateSpatialCapabilitiesEXT)(
	XrInstance              instance,
	XrSystemId              systemId,
	uint32_t                capabilityCapacityInput,
	uint32_t*               capabilityCountOutput,
	XrSpatialCapabilityEXT* capabilities);

// XrSpatialComponentTypeEXT - the kinds of per-entity component data the
// runtime can return. Base values come from XR_EXT_spatial_entity itself;
// XR_EXT_spatial_anchor adds XR_SPATIAL_COMPONENT_TYPE_ANCHOR_EXT (= 1000762000).
typedef enum XrSpatialComponentTypeEXT
{
	XR_SPATIAL_COMPONENT_TYPE_BOUNDED_2D_EXT  = 1,
	XR_SPATIAL_COMPONENT_TYPE_BOUNDED_3D_EXT  = 2,
	XR_SPATIAL_COMPONENT_TYPE_PARENT_EXT      = 3,
	XR_SPATIAL_COMPONENT_TYPE_MESH_3D_EXT     = 4,
	XR_SPATIAL_COMPONENT_TYPE_ANCHOR_EXT      = 1000762000,
	XR_SPATIAL_COMPONENT_TYPE_PERSISTENCE_EXT = 1000763000,
	XR_SPATIAL_COMPONENT_TYPE_MAX_ENUM_EXT    = 0x7FFFFFFF
} XrSpatialComponentTypeEXT;

typedef enum XrSpatialEntityTrackingStateEXT
{
	XR_SPATIAL_ENTITY_TRACKING_STATE_STOPPED_EXT  = 1,
	XR_SPATIAL_ENTITY_TRACKING_STATE_PAUSED_EXT   = 2,
	XR_SPATIAL_ENTITY_TRACKING_STATE_TRACKING_EXT = 3,
	XR_SPATIAL_ENTITY_TRACKING_STATE_MAX_ENUM_EXT = 0x7FFFFFFF
} XrSpatialEntityTrackingStateEXT;

XR_DEFINE_HANDLE(XrSpatialEntityEXT)

// XrStructureType extension values for XR_EXT_spatial_entity (extnumber=741).
#define XR_TYPE_SPATIAL_CAPABILITY_COMPONENT_TYPES_EXT                ((XrStructureType) 1000740000)
#define XR_TYPE_SPATIAL_CONTEXT_CREATE_INFO_EXT                       ((XrStructureType) 1000740001)
#define XR_TYPE_CREATE_SPATIAL_CONTEXT_COMPLETION_EXT                 ((XrStructureType) 1000740002)
#define XR_TYPE_SPATIAL_DISCOVERY_SNAPSHOT_CREATE_INFO_EXT            ((XrStructureType) 1000740003)
#define XR_TYPE_SPATIAL_COMPONENT_DATA_QUERY_CONDITION_EXT            ((XrStructureType) 1000740006)
#define XR_TYPE_SPATIAL_COMPONENT_DATA_QUERY_RESULT_EXT               ((XrStructureType) 1000740007)
#define XR_TYPE_SPATIAL_UPDATE_SNAPSHOT_CREATE_INFO_EXT               ((XrStructureType) 1000740014)
#define XR_TYPE_EVENT_DATA_SPATIAL_DISCOVERY_RECOMMENDED_EXT          ((XrStructureType) 1000740015)

// XrSpatialCapabilityConfigurationBaseHeaderEXT is the head of a
// polymorphic family of structs used to enable specific capabilities on a
// new spatial context. Each capability extension provides a concrete type
// (e.g. XrSpatialCapabilityConfigurationAnchorEXT for anchors) that shares
// this prefix layout.
typedef struct XrSpatialCapabilityConfigurationBaseHeaderEXT
{
	XrStructureType                  type;
	const void*                      next;
	XrSpatialCapabilityEXT           capability;
	uint32_t                         enabledComponentCount;
	const XrSpatialComponentTypeEXT* enabledComponents;
} XrSpatialCapabilityConfigurationBaseHeaderEXT;

typedef struct XrSpatialContextCreateInfoEXT
{
	XrStructureType                                              type;
	const void*                                                  next;
	uint32_t                                                     capabilityConfigCount;
	const XrSpatialCapabilityConfigurationBaseHeaderEXT* const*  capabilityConfigs;
} XrSpatialContextCreateInfoEXT;

typedef struct XrCreateSpatialContextCompletionEXT
{
	XrStructureType    type;
	void*              next;
	XrResult           futureResult;
	XrSpatialContextEXT spatialContext;
} XrCreateSpatialContextCompletionEXT;

typedef struct XrSpatialComponentDataQueryConditionEXT
{
	XrStructureType                  type;
	const void*                      next;
	uint32_t                         componentTypeCount;
	const XrSpatialComponentTypeEXT* componentTypes;
} XrSpatialComponentDataQueryConditionEXT;

typedef struct XrSpatialComponentDataQueryResultEXT
{
	XrStructureType                  type;
	void*                            next;
	uint32_t                         entityIdCapacityInput;
	uint32_t                         entityIdCountOutput;
	XrSpatialEntityIdEXT*            entityIds;
	uint32_t                         entityStateCapacityInput;
	uint32_t                         entityStateCountOutput;
	XrSpatialEntityTrackingStateEXT* entityStates;
} XrSpatialComponentDataQueryResultEXT;

typedef struct XrSpatialUpdateSnapshotCreateInfoEXT
{
	XrStructureType                  type;
	const void*                      next;
	uint32_t                         entityCount;
	const XrSpatialEntityEXT*        entities;
	uint32_t                         componentTypeCount;
	const XrSpatialComponentTypeEXT* componentTypes;
	XrSpace                          baseSpace;
	XrTime                           time;
} XrSpatialUpdateSnapshotCreateInfoEXT;

typedef struct XrEventDataSpatialDiscoveryRecommendedEXT
{
	XrStructureType     type;
	const void*         next;
	XrSpatialContextEXT spatialContext;
} XrEventDataSpatialDiscoveryRecommendedEXT;

// Discovery-snapshot input. Chain a persistence UUID filter (or nothing for
// "all known entities") via .next.
typedef struct XrSpatialDiscoverySnapshotCreateInfoEXT
{
	XrStructureType                  type;
	const void*                      next;
	uint32_t                         componentTypeCount;
	const XrSpatialComponentTypeEXT* componentTypes;
} XrSpatialDiscoverySnapshotCreateInfoEXT;

// Passed to xrCreateSpatialDiscoverySnapshotCompleteEXT alongside the typed
// completion struct - carries the frame coordinates the snapshot should be
// stamped against.
#define XR_TYPE_CREATE_SPATIAL_DISCOVERY_SNAPSHOT_COMPLETION_INFO_EXT ((XrStructureType) 1000740004)
#define XR_TYPE_CREATE_SPATIAL_DISCOVERY_SNAPSHOT_COMPLETION_EXT      ((XrStructureType) 1000740005)

typedef struct XrCreateSpatialDiscoverySnapshotCompletionInfoEXT
{
	XrStructureType type;
	const void*     next;
	XrSpace         baseSpace;
	XrTime          time;
	XrFutureEXT     future;
} XrCreateSpatialDiscoverySnapshotCompletionInfoEXT;

typedef struct XrCreateSpatialDiscoverySnapshotCompletionEXT
{
	XrStructureType      type;
	void*                next;
	XrResult             futureResult;
	XrSpatialSnapshotEXT snapshot;
} XrCreateSpatialDiscoverySnapshotCompletionEXT;

#define XR_TYPE_SPATIAL_ENTITY_FROM_ID_CREATE_INFO_EXT ((XrStructureType) 1000740013)

typedef struct XrSpatialEntityFromIdCreateInfoEXT
{
	XrStructureType      type;
	const void*          next;
	XrSpatialEntityIdEXT entityId;
} XrSpatialEntityFromIdCreateInfoEXT;

typedef XrResult (XRAPI_PTR *PFN_xrCreateSpatialDiscoverySnapshotAsyncEXT)(
	XrSpatialContextEXT                              spatialContext,
	const XrSpatialDiscoverySnapshotCreateInfoEXT*   createInfo,
	XrFutureEXT*                                     future);

typedef XrResult (XRAPI_PTR *PFN_xrCreateSpatialDiscoverySnapshotCompleteEXT)(
	XrSpatialContextEXT                                       spatialContext,
	const XrCreateSpatialDiscoverySnapshotCompletionInfoEXT*  createSnapshotCompletionInfo,
	XrCreateSpatialDiscoverySnapshotCompletionEXT*            completion);

typedef XrResult (XRAPI_PTR *PFN_xrCreateSpatialEntityFromIdEXT)(
	XrSpatialContextEXT                              spatialContext,
	const XrSpatialEntityFromIdCreateInfoEXT*        createInfo,
	XrSpatialEntityEXT*                              spatialEntity);

typedef XrResult (XRAPI_PTR *PFN_xrCreateSpatialContextAsyncEXT)(
	XrSession                                  session,
	const XrSpatialContextCreateInfoEXT*       createInfo,
	XrFutureEXT*                               future);

typedef XrResult (XRAPI_PTR *PFN_xrCreateSpatialContextCompleteEXT)(
	XrSession                                  session,
	XrFutureEXT                                future,
	XrCreateSpatialContextCompletionEXT*       completion);

typedef XrResult (XRAPI_PTR *PFN_xrDestroySpatialContextEXT)(
	XrSpatialContextEXT                        spatialContext);

typedef XrResult (XRAPI_PTR *PFN_xrCreateSpatialUpdateSnapshotEXT)(
	XrSpatialContextEXT                        spatialContext,
	const XrSpatialUpdateSnapshotCreateInfoEXT* createInfo,
	XrSpatialSnapshotEXT*                      snapshot);

typedef XrResult (XRAPI_PTR *PFN_xrQuerySpatialComponentDataEXT)(
	XrSpatialSnapshotEXT                       snapshot,
	const XrSpatialComponentDataQueryConditionEXT* queryCondition,
	XrSpatialComponentDataQueryResultEXT*       queryResult);

typedef XrResult (XRAPI_PTR *PFN_xrDestroySpatialSnapshotEXT)(
	XrSpatialSnapshotEXT                       snapshot);

typedef XrResult (XRAPI_PTR *PFN_xrDestroySpatialEntityEXT)(
	XrSpatialEntityEXT                         spatialEntity);

#endif // XR_EXT_spatial_entity

// -----------------------------------------------------------------------------
// XR_EXT_spatial_anchor
//   https://registry.khronos.org/OpenXR/specs/1.1/man/html/XR_EXT_spatial_anchor.html
// -----------------------------------------------------------------------------
#ifndef XR_EXT_spatial_anchor
#define XR_EXT_spatial_anchor 1
#define XR_EXT_SPATIAL_ANCHOR_EXTENSION_NAME "XR_EXT_spatial_anchor"

// XrStructureType extension values for XR_EXT_spatial_anchor (extnumber=763).
#define XR_TYPE_SPATIAL_CAPABILITY_CONFIGURATION_ANCHOR_EXT ((XrStructureType) 1000762000)
#define XR_TYPE_SPATIAL_COMPONENT_ANCHOR_LIST_EXT           ((XrStructureType) 1000762001)
#define XR_TYPE_SPATIAL_ANCHOR_CREATE_INFO_EXT              ((XrStructureType) 1000762002)

// Concrete capability-configuration struct for the anchor capability. The
// layout matches XrSpatialCapabilityConfigurationBaseHeaderEXT exactly so it
// can be cast through a (const XrSpatialCapabilityConfigurationBaseHeaderEXT*).
typedef struct XrSpatialCapabilityConfigurationAnchorEXT
{
	XrStructureType                  type;
	const void*                      next;
	XrSpatialCapabilityEXT           capability;
	uint32_t                         enabledComponentCount;
	const XrSpatialComponentTypeEXT* enabledComponents;
} XrSpatialCapabilityConfigurationAnchorEXT;

// Returned via the next chain on an XrSpatialComponentDataQueryResultEXT
// when querying XR_SPATIAL_COMPONENT_TYPE_ANCHOR_EXT data. The locations
// array has one entry per entityId returned in the parent result.
typedef struct XrSpatialComponentAnchorListEXT
{
	XrStructureType type;
	void*           next;
	uint32_t        locationCount;
	XrPosef*        locations;
} XrSpatialComponentAnchorListEXT;

typedef struct XrSpatialAnchorCreateInfoEXT
{
	XrStructureType type;
	const void*     next;
	XrSpace         baseSpace;
	XrTime          time;
	XrPosef         pose;
} XrSpatialAnchorCreateInfoEXT;

typedef XrResult (XRAPI_PTR *PFN_xrCreateSpatialAnchorEXT)(
	XrSpatialContextEXT                  spatialContext,
	const XrSpatialAnchorCreateInfoEXT*  createInfo,
	XrSpatialEntityIdEXT*                anchorEntityId,
	XrSpatialEntityEXT*                  anchorEntity);

#endif // XR_EXT_spatial_anchor

// -----------------------------------------------------------------------------
// XR_EXT_spatial_persistence
//   https://registry.khronos.org/OpenXR/specs/1.1/man/html/XR_EXT_spatial_persistence.html
// -----------------------------------------------------------------------------
#ifndef XR_EXT_spatial_persistence
#define XR_EXT_spatial_persistence 1
#define XR_EXT_SPATIAL_PERSISTENCE_EXTENSION_NAME "XR_EXT_spatial_persistence"

XR_DEFINE_HANDLE(XrSpatialPersistenceContextEXT)

// XrStructureType extension values for XR_EXT_spatial_persistence (extnumber=764).
#define XR_TYPE_SPATIAL_PERSISTENCE_CONTEXT_CREATE_INFO_EXT       ((XrStructureType) 1000763000)
#define XR_TYPE_CREATE_SPATIAL_PERSISTENCE_CONTEXT_COMPLETION_EXT ((XrStructureType) 1000763001)
#define XR_TYPE_SPATIAL_CONTEXT_PERSISTENCE_CONFIG_EXT            ((XrStructureType) 1000763002)
#define XR_TYPE_SPATIAL_DISCOVERY_PERSISTENCE_UUID_FILTER_EXT     ((XrStructureType) 1000763003)
#define XR_TYPE_SPATIAL_COMPONENT_PERSISTENCE_LIST_EXT            ((XrStructureType) 1000763004)

typedef enum XrSpatialPersistenceScopeEXT
{
	XR_SPATIAL_PERSISTENCE_SCOPE_SYSTEM_MANAGED_EXT = 1,
	XR_SPATIAL_PERSISTENCE_SCOPE_LOCAL_ANCHORS_EXT  = 1000781000,
	XR_SPATIAL_PERSISTENCE_SCOPE_MAX_ENUM_EXT       = 0x7FFFFFFF
} XrSpatialPersistenceScopeEXT;

typedef enum XrSpatialPersistenceContextResultEXT
{
	XR_SPATIAL_PERSISTENCE_CONTEXT_RESULT_SUCCESS_EXT                   = 0,
	XR_SPATIAL_PERSISTENCE_CONTEXT_RESULT_ENTITY_NOT_TRACKING_EXT       = -1000781001,
	XR_SPATIAL_PERSISTENCE_CONTEXT_RESULT_PERSIST_UUID_NOT_FOUND_EXT    = -1000781002,
	XR_SPATIAL_PERSISTENCE_CONTEXT_RESULT_MAX_ENUM_EXT                  = 0x7FFFFFFF
} XrSpatialPersistenceContextResultEXT;

typedef enum XrSpatialPersistenceStateEXT
{
	XR_SPATIAL_PERSISTENCE_STATE_LOADED_EXT    = 1,
	XR_SPATIAL_PERSISTENCE_STATE_NOT_FOUND_EXT = 2,
	XR_SPATIAL_PERSISTENCE_STATE_MAX_ENUM_EXT  = 0x7FFFFFFF
} XrSpatialPersistenceStateEXT;

typedef struct XrSpatialPersistenceContextCreateInfoEXT
{
	XrStructureType                type;
	const void*                    next;
	XrSpatialPersistenceScopeEXT   scope;
} XrSpatialPersistenceContextCreateInfoEXT;

typedef struct XrCreateSpatialPersistenceContextCompletionEXT
{
	XrStructureType                       type;
	void*                                 next;
	XrResult                              futureResult;
	XrSpatialPersistenceContextResultEXT  createResult;
	XrSpatialPersistenceContextEXT        persistenceContext;
} XrCreateSpatialPersistenceContextCompletionEXT;

// Chain via XrSpatialContextCreateInfoEXT.next when creating a spatial
// context that should also be aware of one or more persistence contexts.
// Required for discovery snapshots to surface persisted entities by
// UUID (e.g. for the LoadPersistedAnchor flow).
typedef struct XrSpatialContextPersistenceConfigEXT
{
	XrStructureType                              type;
	const void*                                  next;
	uint32_t                                     persistenceContextCount;
	const XrSpatialPersistenceContextEXT*        persistenceContexts;
} XrSpatialContextPersistenceConfigEXT;

// Chain via XrSpatialDiscoverySnapshotCreateInfoEXT.next to filter the
// snapshot to a specific set of persisted UUIDs.
typedef struct XrSpatialDiscoveryPersistenceUuidFilterEXT
{
	XrStructureType   type;
	const void*       next;
	uint32_t          persistedUuidCount;
	const XrUuidEXT*  persistedUuids;
} XrSpatialDiscoveryPersistenceUuidFilterEXT;

// Returned via the next chain on XrSpatialComponentDataQueryResultEXT
// when querying the PERSISTENCE component type. Each persistData entry
// pairs with the matching entityId in the parent result.
typedef struct XrSpatialPersistenceDataEXT
{
	XrUuidEXT                       persistUuid;
	XrSpatialPersistenceStateEXT    persistState;
} XrSpatialPersistenceDataEXT;

typedef struct XrSpatialComponentPersistenceListEXT
{
	XrStructureType              type;
	void*                        next;
	uint32_t                     persistDataCount;
	XrSpatialPersistenceDataEXT* persistData;
} XrSpatialComponentPersistenceListEXT;

typedef XrResult (XRAPI_PTR *PFN_xrCreateSpatialPersistenceContextAsyncEXT)(
	XrSession                                          session,
	const XrSpatialPersistenceContextCreateInfoEXT*    createInfo,
	XrFutureEXT*                                       future);

typedef XrResult (XRAPI_PTR *PFN_xrCreateSpatialPersistenceContextCompleteEXT)(
	XrSession                                           session,
	XrFutureEXT                                         future,
	XrCreateSpatialPersistenceContextCompletionEXT*     completion);

typedef XrResult (XRAPI_PTR *PFN_xrDestroySpatialPersistenceContextEXT)(
	XrSpatialPersistenceContextEXT                      persistenceContext);

#endif // XR_EXT_spatial_persistence

// -----------------------------------------------------------------------------
// XR_EXT_spatial_persistence_operations
//   https://registry.khronos.org/OpenXR/specs/1.1/man/html/XR_EXT_spatial_persistence_operations.html
// -----------------------------------------------------------------------------
#ifndef XR_EXT_spatial_persistence_operations
#define XR_EXT_spatial_persistence_operations 1
#define XR_EXT_SPATIAL_PERSISTENCE_OPERATIONS_EXTENSION_NAME "XR_EXT_spatial_persistence_operations"

// XrStructureType extension values for XR_EXT_spatial_persistence_operations
// (extnumber=782).
#define XR_TYPE_SPATIAL_ENTITY_PERSIST_INFO_EXT          ((XrStructureType) 1000781000)
#define XR_TYPE_PERSIST_SPATIAL_ENTITY_COMPLETION_EXT    ((XrStructureType) 1000781001)
#define XR_TYPE_SPATIAL_ENTITY_UNPERSIST_INFO_EXT        ((XrStructureType) 1000781002)
#define XR_TYPE_UNPERSIST_SPATIAL_ENTITY_COMPLETION_EXT  ((XrStructureType) 1000781003)

typedef struct XrSpatialEntityPersistInfoEXT
{
	XrStructureType       type;
	const void*           next;
	XrSpatialContextEXT   spatialContext;
	XrSpatialEntityIdEXT  spatialEntityId;
} XrSpatialEntityPersistInfoEXT;

typedef struct XrPersistSpatialEntityCompletionEXT
{
	XrStructureType                       type;
	void*                                 next;
	XrResult                              futureResult;
	XrSpatialPersistenceContextResultEXT  persistResult;
	XrUuidEXT                             persistUuid;
} XrPersistSpatialEntityCompletionEXT;

typedef struct XrSpatialEntityUnpersistInfoEXT
{
	XrStructureType       type;
	const void*           next;
	XrUuidEXT             persistUuid;
} XrSpatialEntityUnpersistInfoEXT;

typedef struct XrUnpersistSpatialEntityCompletionEXT
{
	XrStructureType                       type;
	void*                                 next;
	XrResult                              futureResult;
	XrSpatialPersistenceContextResultEXT  unpersistResult;
} XrUnpersistSpatialEntityCompletionEXT;

typedef XrResult (XRAPI_PTR *PFN_xrPersistSpatialEntityAsyncEXT)(
	XrSpatialPersistenceContextEXT          persistenceContext,
	const XrSpatialEntityPersistInfoEXT*    persistInfo,
	XrFutureEXT*                            future);

typedef XrResult (XRAPI_PTR *PFN_xrPersistSpatialEntityCompleteEXT)(
	XrSpatialPersistenceContextEXT          persistenceContext,
	XrFutureEXT                             future,
	XrPersistSpatialEntityCompletionEXT*    completion);

typedef XrResult (XRAPI_PTR *PFN_xrUnpersistSpatialEntityAsyncEXT)(
	XrSpatialPersistenceContextEXT          persistenceContext,
	const XrSpatialEntityUnpersistInfoEXT*  unpersistInfo,
	XrFutureEXT*                            future);

typedef XrResult (XRAPI_PTR *PFN_xrUnpersistSpatialEntityCompleteEXT)(
	XrSpatialPersistenceContextEXT          persistenceContext,
	XrFutureEXT                             future,
	XrUnpersistSpatialEntityCompletionEXT*  completion);

#endif // XR_EXT_spatial_persistence_operations

// -----------------------------------------------------------------------------
// XR_EXT_future (prerequisite for all of the above)
//   https://registry.khronos.org/OpenXR/specs/1.1/man/html/XR_EXT_future.html
//
// Extension number 470 -> base value 1000469000.
// All async EXT spatial-entity operations return XrFutureEXT atoms; the app
// polls them once per frame and calls the corresponding *CompleteEXT entry
// point when the state transitions to XR_FUTURE_STATE_READY_EXT.
// -----------------------------------------------------------------------------
#ifndef XR_EXT_future
#define XR_EXT_future 1
#define XR_EXT_FUTURE_EXTENSION_NAME "XR_EXT_future"

XR_DEFINE_ATOM(XrFutureEXT)

#define XR_NULL_FUTURE_EXT 0

// Negative XrResult values (extension error codes) follow the registry
// convention: -(1000000000 + (extnumber-1) * 1000 + offset).
#define XR_ERROR_FUTURE_PENDING_EXT ((XrResult) -1000469001)
#define XR_ERROR_FUTURE_INVALID_EXT ((XrResult) -1000469002)

#define XR_TYPE_FUTURE_CANCEL_INFO_EXT  ((XrStructureType) 1000469000)
#define XR_TYPE_FUTURE_POLL_INFO_EXT    ((XrStructureType) 1000469001)
#define XR_TYPE_FUTURE_COMPLETION_EXT   ((XrStructureType) 1000469002)
#define XR_TYPE_FUTURE_POLL_RESULT_EXT  ((XrStructureType) 1000469003)

typedef enum XrFutureStateEXT
{
	XR_FUTURE_STATE_PENDING_EXT      = 1,
	XR_FUTURE_STATE_READY_EXT        = 2,
	XR_FUTURE_STATE_MAX_ENUM_EXT     = 0x7FFFFFFF
} XrFutureStateEXT;

typedef struct XrFutureCancelInfoEXT
{
	XrStructureType type;
	const void*     next;
	XrFutureEXT     future;
} XrFutureCancelInfoEXT;

typedef struct XrFuturePollInfoEXT
{
	XrStructureType type;
	const void*     next;
	XrFutureEXT     future;
} XrFuturePollInfoEXT;

typedef struct XrFuturePollResultEXT
{
	XrStructureType  type;
	void*            next;
	XrFutureStateEXT state;
} XrFuturePollResultEXT;

// Header common to every typed completion struct used by *CompleteEXT entry
// points. Concrete completion structs (e.g. XrCreateSpatialContextCompletionEXT)
// share this prefix layout so the pump can write the structure type and read
// the futureResult uniformly. We declare the concrete completion structs in
// their respective extension blocks below as we add support for each.
typedef struct XrFutureCompletionBaseHeaderEXT
{
	XrStructureType type;
	void*           next;
	XrResult        futureResult;
} XrFutureCompletionBaseHeaderEXT;

typedef struct XrFutureCompletionEXT
{
	XrStructureType type;
	void*           next;
	XrResult        futureResult;
} XrFutureCompletionEXT;

typedef XrResult (XRAPI_PTR *PFN_xrPollFutureEXT)(
	XrInstance                   instance,
	const XrFuturePollInfoEXT*   pollInfo,
	XrFuturePollResultEXT*       pollResult);

typedef XrResult (XRAPI_PTR *PFN_xrCancelFutureEXT)(
	XrInstance                   instance,
	const XrFutureCancelInfoEXT* cancelInfo);

#endif // XR_EXT_future

// =============================================================================
// Entry-point list. Mirrors the engine-side ENUM_XR_ENTRYPOINTS pattern in
// Engine/Plugins/Runtime/OpenXR/Source/OpenXRHMD/Public/OpenXRCore.h so the
// plugin and engine resolve OpenXR PFNs the same way. Consumers expand the
// list with a callback macro (DECLARE_/DEFINE_/RESOLVE_) defined in the
// appropriate translation unit.
// =============================================================================
#define ENUM_XR_SPATIAL_ENTITIES_ENTRYPOINTS(EnumMacro) \
	/* XR_EXT_future */ \
	EnumMacro(PFN_xrPollFutureEXT,                            xrPollFutureEXT) \
	EnumMacro(PFN_xrCancelFutureEXT,                          xrCancelFutureEXT) \
	/* XR_EXT_spatial_entity */ \
	EnumMacro(PFN_xrEnumerateSpatialCapabilitiesEXT,          xrEnumerateSpatialCapabilitiesEXT) \
	EnumMacro(PFN_xrCreateSpatialContextAsyncEXT,             xrCreateSpatialContextAsyncEXT) \
	EnumMacro(PFN_xrCreateSpatialContextCompleteEXT,          xrCreateSpatialContextCompleteEXT) \
	EnumMacro(PFN_xrDestroySpatialContextEXT,                 xrDestroySpatialContextEXT) \
	EnumMacro(PFN_xrCreateSpatialUpdateSnapshotEXT,           xrCreateSpatialUpdateSnapshotEXT) \
	EnumMacro(PFN_xrQuerySpatialComponentDataEXT,             xrQuerySpatialComponentDataEXT) \
	EnumMacro(PFN_xrDestroySpatialSnapshotEXT,                xrDestroySpatialSnapshotEXT) \
	EnumMacro(PFN_xrDestroySpatialEntityEXT,                  xrDestroySpatialEntityEXT) \
	EnumMacro(PFN_xrCreateSpatialDiscoverySnapshotAsyncEXT,   xrCreateSpatialDiscoverySnapshotAsyncEXT) \
	EnumMacro(PFN_xrCreateSpatialDiscoverySnapshotCompleteEXT,xrCreateSpatialDiscoverySnapshotCompleteEXT) \
	EnumMacro(PFN_xrCreateSpatialEntityFromIdEXT,             xrCreateSpatialEntityFromIdEXT) \
	/* XR_EXT_spatial_anchor */ \
	EnumMacro(PFN_xrCreateSpatialAnchorEXT,                   xrCreateSpatialAnchorEXT) \
	/* XR_EXT_spatial_persistence */ \
	EnumMacro(PFN_xrCreateSpatialPersistenceContextAsyncEXT,  xrCreateSpatialPersistenceContextAsyncEXT) \
	EnumMacro(PFN_xrCreateSpatialPersistenceContextCompleteEXT,xrCreateSpatialPersistenceContextCompleteEXT) \
	EnumMacro(PFN_xrDestroySpatialPersistenceContextEXT,      xrDestroySpatialPersistenceContextEXT) \
	/* XR_EXT_spatial_persistence_operations */ \
	EnumMacro(PFN_xrPersistSpatialEntityAsyncEXT,             xrPersistSpatialEntityAsyncEXT) \
	EnumMacro(PFN_xrPersistSpatialEntityCompleteEXT,          xrPersistSpatialEntityCompleteEXT) \
	EnumMacro(PFN_xrUnpersistSpatialEntityAsyncEXT,           xrUnpersistSpatialEntityAsyncEXT) \
	EnumMacro(PFN_xrUnpersistSpatialEntityCompleteEXT,        xrUnpersistSpatialEntityCompleteEXT)

namespace OpenXRSpatialEntitiesDynamicAPI
{
	#define DECLARE_XR_SPATIAL_ENTITIES_ENTRYPOINT(Type, Func) extern Type Func;
	ENUM_XR_SPATIAL_ENTITIES_ENTRYPOINTS(DECLARE_XR_SPATIAL_ENTITIES_ENTRYPOINT)
	#undef DECLARE_XR_SPATIAL_ENTITIES_ENTRYPOINT
}
using namespace OpenXRSpatialEntitiesDynamicAPI;
