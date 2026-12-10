// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

import { registerHordePlugin, MountType } from "..";
import { TelemetryView } from "./telemetryView";

registerHordePlugin({
   id: "analytics",
   routes: [{ path: "analytics", element: <TelemetryView /> }],
   mount: {
      type: MountType.TopNav,
      context: "Tools",
      text: "Analytics",
      route: `/analytics`
   }
})