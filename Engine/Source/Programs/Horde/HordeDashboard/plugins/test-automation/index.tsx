// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

import { registerHordePlugin, MountType } from "..";
import { TestAuditLogView } from "./testAuditLog";
import { TestIssueLogView } from "./testIssueLog";
import { TestAutomationView } from "./testAutomationView";

registerHordePlugin({
   id: "build",
   routes: [
      { path: "test-automation", element: <TestAutomationView /> },
      { path: "test-automation/log/:testId", element: <TestAuditLogView /> },
      { path: "test-automation/issue/:issueId", element: <TestIssueLogView /> }
   ],
   mount: {
      type: MountType.TopNav,
      context: "Tools",
      text: "Test Automation Hub",
      route: `/test-automation`
   }
})