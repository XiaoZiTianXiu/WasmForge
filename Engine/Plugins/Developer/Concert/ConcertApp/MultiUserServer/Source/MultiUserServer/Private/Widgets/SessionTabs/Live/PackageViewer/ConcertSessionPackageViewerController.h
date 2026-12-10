// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/SharedPointer.h"

template <typename OptionalType> struct TOptional;

class IConcertSyncServer;
class IConcertServerSession;
class SConcertSessionPackageViewer;

struct FConcertClientInfo;
struct FConcertSessionActivity;
struct FConcertSyncActivity;
struct FConcertSyncPackageEventMetaData;
struct FColumnVisibilitySnapshot;

/** Manages SConcertSessionPackageViewer for a server. */
class FConcertSessionPackageViewerController : public TSharedFromThis<FConcertSessionPackageViewerController>
{
public:

	FConcertSessionPackageViewerController(TSharedRef<IConcertServerSession> InspectedSession, TSharedRef<IConcertSyncServer> SyncServer);
	~FConcertSessionPackageViewerController();
	
	void ReloadActivities() const;
	TSharedRef<SConcertSessionPackageViewer> GetPackageViewer() const { return PackageViewer; }

private:
	
	TSharedRef<IConcertServerSession> InspectedSession;
	TSharedRef<IConcertSyncServer> SyncServer;
	
	/** The widget being managed */
	TSharedRef<SConcertSessionPackageViewer> PackageViewer;
	
	TSharedRef<SConcertSessionPackageViewer> MakePackageViewer() const;
	
	TOptional<FConcertClientInfo> GetClientInfo(FGuid ClientId) const;
	bool GetPackageEvent(const FConcertSessionActivity& Activity, FConcertSyncPackageEventMetaData& OutPackageEvent) const;
	TOptional<int64> GetSizeOfPackageEvent(const FConcertSessionActivity& Activity) const;
	void OnSessionProduced(const FConcertSyncActivity& ProducedActivity) const;
	
	void OnSessionContentColumnVisibilitySettingsUpdated(const FColumnVisibilitySnapshot& NewValue);
};
