// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

import { IStyle, ITheme, IStyleFunctionOrObject } from '@fluentui/react';

export interface IMarkdownTableProps {
  className?: string;

  /** Theme provided by higher-order component. */
  theme?: ITheme;

  /** Call to provide customized styling that will layer on top of the variant rules. */
  styles?: IStyleFunctionOrObject<IMarkdownTableStyleProps, IMarkdownTableStyles>;
}

export interface IMarkdownTableCellProps extends IMarkdownTableProps {
  /**
   * Render the table cell as a th or td.
   * @default 'td'
   */
  as?: 'th' | 'td';
}

export type IMarkdownTableStyleProps = Required<Pick<IMarkdownTableProps, 'theme'>> &
  Pick<IMarkdownTableProps, 'className'>;

export interface IMarkdownTableStyles {
  root: IStyle;
  table: IStyle;
  thead: IStyle;
  tbody: IStyle;
  tr: IStyle;
  td: IStyle;
  th: IStyle;
}
