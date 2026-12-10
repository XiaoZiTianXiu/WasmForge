// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

import { MountType, registerHordePlugin } from "hordePlugins";
import { PerformanceTrendsView } from "./PerformanceTrendView";

registerHordePlugin({
    id: "performancetrends",
    routes: [
        { path: "performancetrends", element: <PerformanceTrendsView/> },
    ],
    mounts: [
        {
            type: MountType.TopNav,
            context: "Tools",
            text: "Analytics - Performance Trends",
            route: "/performancetrends"
        }
    ]
});