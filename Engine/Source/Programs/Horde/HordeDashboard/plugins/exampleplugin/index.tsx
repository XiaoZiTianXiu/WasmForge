// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

import { registerHordePlugin, MountType } from "..";
import { ExamplePluginView } from "./examplePluginView";

registerHordePlugin({
   id: "exampleplugin",
   routes: [{ path: "exampleplugin", element: <ExamplePluginView /> }],
   mount: {
      type: MountType.TopNav,
      context: "Tools",
      text: "ExamplePlugin",
      route: `/exampleplugin`
   }
})