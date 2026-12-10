// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
import { useParams } from "react-router-dom";
import { useMemo } from "react";
import { Stack } from "@fluentui/react";
import { AuditLine, AuditLogPanel, ItemAuditLogConfig } from "horde/components/AuditLog";
import { TopNav } from "horde/components/TopNav";
import { getHordeStyling } from "horde/styles/Styles";
import { getTestIssueLogHistory } from "./api";

class TestIssueAuditLogLine extends AuditLine {

}

export const TestIssueLogView: React.FC = () => {

   const { issueId } = useParams<{ issueId: string }>();

   const { hordeClasses } = getHordeStyling();

   const itemAudit: ItemAuditLogConfig | undefined = useMemo(() => !issueId ? undefined : {
      id: issueId!,
      lineFactory: (entry, search) => new TestIssueAuditLogLine(entry, search),
      getHistory: (issueId, minTime, maxTime) => getTestIssueLogHistory(issueId, minTime?.toISOString(), maxTime?.toISOString(), 0, 8192 * 2),
      breadCrumbs: [
         {text: `Test Health`},
         {text: `Test Issue Log - ${issueId}`}
      ]
   }, [issueId]);

   return <Stack className={hordeClasses.horde}>
            <TopNav />
            <Stack>
               {!!itemAudit && <AuditLogPanel itemAudit={itemAudit} />}
            </Stack>
         </Stack>

}
