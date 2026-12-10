// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SurveyTestMenu.h"

#include "Framework/Application/SlateApplication.h"
#include "Framework/Commands/UIAction.h"
#include "HAL/IConsoleManager.h"
#include "Styling/AppStyle.h"
#include "SurveyModel.h"
#include "SurveyResponseParser.h"
#include "Textures/SlateIcon.h"
#include "ToolMenus.h"
#include "SurveyManager.h"
#include "Widgets/SSurveyQueryDebugWindow.h"
#include "Widgets/SWindow.h"

#define LOCTEXT_NAMESPACE "SurveyTestMenu"

namespace UE::Survey::SurveyTestMenuHelpers::Private
{
	// Dev: trigger an on-demand ORGANIC /target fetch
#if !UE_BUILD_SHIPPING
	FAutoConsoleCommand CmdSurveyFetchNow(
		TEXT("Survey.FetchNow"),
		TEXT("Trigger an organic /target fetch now."),
		FConsoleCommandDelegate::CreateLambda([]() { FSurveyManager::Get()->FetchSurvey(); }));
#endif // !UE_BUILD_SHIPPING
}

namespace SurveyTestMenu
{
#if !UE_BUILD_SHIPPING
	// Each sample is a complete POST /target response envelope (contentItems / contentFields /
	// placements) so launching one runs the real parse path - FSurveyResponseParser::ParseTargetResponse
	// -> FSurveyManager::PresentSurvey - exactly as a live Polaris fetch would. They let a dev
	// hand-walk each supported configuration offline. Distinct trackingIds keep interaction events apart.

	// --- Sample 1: NPS 0-10 contiguous -------------------------------------------------------------
	// All 11 values authored explicitly, endpoint labels, comment + contact opt-in, no follow-ups.
	// Verifies the standard scale renders 11 buttons, the emoji/color curve, and the endpoint arrow scale.
	static const TCHAR* SampleNPS_0to10()
	{
		static const FString Sample = UTF8_TO_TCHAR(R"json(
{
  "contentItems": [
    {
      "contentHash": "sample-nps-0to10",
      "contentSchemaName": "Survey",
      "contentFields": {
        "id": "ue-nps-0to10",
        "name": "NPS 0-10 Contiguous",
        "introTitle": "Help us improve Unreal Engine",
        "introBody": "Your feedback takes less than a minute.",
        "questions": [
          {
            "_type": "NPSScoreQuestion",
            "id": "q1-nps",
            "title": "How likely are you to recommend Unreal Engine to a colleague?",
            "required": true,
            "allowComment": true,
            "commentPrompt": "What's the primary reason for your score?",
            "allowContactOptIn": true,
            "contactOptInLabel": "Epic may contact me about my feedback",
            "options": [
              { "value": 0,  "label": "Not at all likely", "category": "detractor" },
              { "value": 1,  "category": "detractor" },
              { "value": 2,  "category": "detractor" },
              { "value": 3,  "category": "detractor" },
              { "value": 4,  "category": "detractor" },
              { "value": 5,  "category": "detractor" },
              { "value": 6,  "category": "detractor" },
              { "value": 7,  "category": "passive" },
              { "value": 8,  "category": "passive" },
              { "value": 9,  "category": "promoter" },
              { "value": 10, "label": "Extremely likely", "category": "promoter" }
            ]
          }
        ],
        "thankYouTitle": "Thank you for your feedback!",
        "thankYouBody": "Your input helps us build a better Unreal Engine."
      },
      "placements": [ { "trackingId": "11111111-0000-0000-0000-000000000010", "tag": "Product.UEFN" } ]
    }
  ],
  "tcId": "sample-0to10"
}
)json");
		return *Sample;
	}

	// --- Sample 2: NPS 1-5 short scale -------------------------------------------------------------
	// A 5-point scale (values 1..5) with endpoint labels. Verifies short scales survive intact (not
	// forced to 0-10) and the emoji/color curve maps endpoints + middle across a 5-point range.
	static const TCHAR* SampleNPS_1to5()
	{
		static const FString Sample = UTF8_TO_TCHAR(R"json(
{
  "contentItems": [
    {
      "contentHash": "sample-nps-1to5",
      "contentSchemaName": "Survey",
      "contentFields": {
        "id": "ue-nps-1to5",
        "name": "NPS 1-5 Short Scale",
        "introTitle": "Rate your experience",
        "introBody": "A quick 1-5 rating.",
        "questions": [
          {
            "_type": "NPSScoreQuestion",
            "id": "q1-rating",
            "title": "How would you rate your experience this session?",
            "required": true,
            "allowComment": true,
            "commentPrompt": "Anything you'd like to add?",
            "options": [
              { "value": 1, "label": "Very poor",     "category": "detractor" },
              { "value": 2, "category": "detractor" },
              { "value": 3, "category": "passive" },
              { "value": 4, "category": "promoter" },
              { "value": 5, "label": "Excellent",     "category": "promoter" }
            ]
          }
        ],
        "thankYouTitle": "Thanks!",
        "thankYouBody": "We appreciate your input."
      },
      "placements": [ { "trackingId": "11111111-0000-0000-0000-000000000005", "tag": "Product.UEFN" } ]
    }
  ],
  "tcId": "sample-1to5"
}
)json");
		return *Sample;
	}

	// --- Sample 3: Gapped NPS (gap-fill) -----------------------------------------------------------
	// The specsheet's NPS example, kept GAPPED on purpose: only the values that change are authored
	// (0 and 6 are detractor endpoints sharing one follow-up; 7-8 passive; 9-10 promoter sharing
	// another). The parser's gap-fill (NormalizeNPSScoreOptions) synthesizes 1-5 from the wrapping
	// anchors, so the rendered scale is a contiguous 0-10. Exercises parser + gap-fill + the walk.
	static const TCHAR* SampleNPS_Gapped()
	{
		static const FString Sample = UTF8_TO_TCHAR(R"json(
{
  "contentItems": [
    {
      "contentHash": "sample-hash",
      "contentSchemaName": "Survey",
      "contentFields": {
        "id": "ue-nps-q1-2026",
        "name": "UE NPS Q1 2026",
        "introTitle": "Help us improve Unreal Engine",
        "introBody": "Your feedback takes less than a minute.",
        "questions": [
          {
            "_type": "NPSScoreQuestion",
            "id": "q1-nps",
            "title": "How likely are you to recommend Unreal Engine to a colleague?",
            "required": true,
            "allowComment": true,
            "commentPrompt": "What's the primary reason for your score?",
            "allowContactOptIn": true,
            "contactOptInLabel": "Epic may contact me about my feedback",
            "options": [
              { "value": 0,  "label": "Not at all likely", "category": "detractor", "followUpQuestions": [ { "_type": "MultiSelectQuestion", "id": "q2-detractor-areas", "title": "Which areas need the most improvement?", "required": false, "minSelections": 1, "maxSelections": 3, "allowFreeText": true, "freeTextLabel": "Tell us more", "options": [ { "id": "docs", "label": "Documentation" }, { "id": "perf", "label": "Editor performance" }, { "id": "blueprints", "label": "Blueprints tooling" }, { "id": "stability", "label": "Stability / crashes" }, { "id": "other", "label": "Other" } ] } ] },
              { "value": 6,  "category": "detractor", "followUpQuestions": [ { "_type": "MultiSelectQuestion", "id": "q2-detractor-areas", "title": "Which areas need the most improvement?", "required": false, "minSelections": 1, "maxSelections": 3, "allowFreeText": true, "freeTextLabel": "Tell us more", "options": [ { "id": "docs", "label": "Documentation" }, { "id": "perf", "label": "Editor performance" }, { "id": "blueprints", "label": "Blueprints tooling" }, { "id": "stability", "label": "Stability / crashes" }, { "id": "other", "label": "Other" } ] } ] },
              { "value": 7,  "category": "passive" },
              { "value": 8,  "category": "passive" },
              { "value": 9,  "category": "promoter",  "followUpQuestions": [ { "_type": "MultiSelectQuestion", "id": "q2-promoter-loves", "title": "What do you love most about Unreal Engine?", "required": false, "minSelections": 1, "maxSelections": 3, "options": [ { "id": "rendering", "label": "Rendering quality" }, { "id": "blueprints", "label": "Blueprints tooling" }, { "id": "marketplace", "label": "Marketplace / FAB" }, { "id": "community", "label": "Community & learning" }, { "id": "other", "label": "Other" } ] } ] },
              { "value": 10, "label": "Extremely likely",  "category": "promoter",  "followUpQuestions": [ { "_type": "MultiSelectQuestion", "id": "q2-promoter-loves", "title": "What do you love most about Unreal Engine?", "required": false, "minSelections": 1, "maxSelections": 3, "options": [ { "id": "rendering", "label": "Rendering quality" }, { "id": "blueprints", "label": "Blueprints tooling" }, { "id": "marketplace", "label": "Marketplace / FAB" }, { "id": "community", "label": "Community & learning" }, { "id": "other", "label": "Other" } ] } ] }
            ]
          }
        ],
        "thankYouTitle": "Thank you for your feedback!",
        "thankYouBody": "Your input helps us build a better Unreal Engine."
      },
      "placements": [ { "trackingId": "550e8400-e29b-41d4-a716-446655440000", "tag": "Product.UEFN" } ]
    }
  ],
  "tcId": "7b6e4c2a-1f3d-4a8b-9e0c-2d5f7a8b3c1e"
}
)json");
		return *Sample;
	}

	// --- Sample 4: Multiple root questions ---------------------------------------------------------
	// Three sequential root questions that are NOT follow-ups: NPS -> standalone MultiSelect -> a
	// short NPS. None branch. Verifies the walk advances root-to-root and "N of M" counts the roots
	// (M = 3 here, since no root has follow-ups so each contributes a worst-case length of 1).
	static const TCHAR* SampleMultipleRoots()
	{
		static const FString Sample = UTF8_TO_TCHAR(R"json(
{
  "contentItems": [
    {
      "contentHash": "sample-multi-root",
      "contentSchemaName": "Survey",
      "contentFields": {
        "id": "ue-multi-root",
        "name": "Multiple Root Questions",
        "introTitle": "A few quick questions",
        "introBody": "Three short questions in a row.",
        "questions": [
          {
            "_type": "NPSScoreQuestion",
            "id": "root1-nps",
            "title": "How likely are you to recommend Unreal Engine?",
            "required": true,
            "options": [
              { "value": 0,  "label": "Not at all likely", "category": "detractor" },
              { "value": 5,  "category": "passive" },
              { "value": 10, "label": "Extremely likely",   "category": "promoter" }
            ]
          },
          {
            "_type": "MultiSelectQuestion",
            "id": "root2-areas",
            "title": "Which parts of the editor do you use most?",
            "required": false,
            "minSelections": 0,
            "maxSelections": 0,
            "options": [
              { "id": "viewport",   "label": "Viewport" },
              { "id": "blueprints", "label": "Blueprints" },
              { "id": "sequencer",  "label": "Sequencer" },
              { "id": "materials",  "label": "Materials" }
            ]
          },
          {
            "_type": "NPSScoreQuestion",
            "id": "root3-satisfaction",
            "title": "How satisfied are you with this session overall?",
            "required": true,
            "options": [
              { "value": 1, "label": "Not satisfied", "category": "detractor" },
              { "value": 3, "category": "passive" },
              { "value": 5, "label": "Very satisfied", "category": "promoter" }
            ]
          }
        ],
        "thankYouTitle": "All done - thank you!",
        "thankYouBody": "Three questions, three answers. Appreciated."
      },
      "placements": [ { "trackingId": "22222222-0000-0000-0000-000000000003", "tag": "Product.UEFN" } ]
    }
  ],
  "tcId": "sample-multi-root"
}
)json");
		return *Sample;
	}

	// --- Sample 5: Deep / sequential follow-ups ----------------------------------------------------
	// One NPS root. Its detractor option carries TWO follow-ups in sequence (advance the tier), and
	// the first of those follow-ups itself has an option with a follow-up (depth recursion). Verifies
	// the depth-first walk, the back-control chip context from a score, and tier numbering on nested
	// levels. Worst-case length: root(1) + detractor chain(fu1-areas multiselect + [+1 for its nested
	// fu1a-perf-where] + fu2-priority multiselect) - hand-walk to confirm "N of M" behaves down the deepest branch.
	static const TCHAR* SampleDeepFollowUps()
	{
		static const FString Sample = UTF8_TO_TCHAR(R"json(
{
  "contentItems": [
    {
      "contentHash": "sample-deep-fu",
      "contentSchemaName": "Survey",
      "contentFields": {
        "id": "ue-deep-fu",
        "name": "Deep / Sequential Follow-ups",
        "introTitle": "Tell us more",
        "introBody": "Your answers may lead to follow-up questions.",
        "questions": [
          {
            "_type": "NPSScoreQuestion",
            "id": "root-nps",
            "title": "How likely are you to recommend Unreal Engine?",
            "required": true,
            "options": [
              {
                "value": 0,
                "label": "Not at all likely",
                "category": "detractor",
                "followUpQuestions": [
                  {
                    "_type": "MultiSelectQuestion",
                    "id": "fu1-areas",
                    "title": "Which areas need the most improvement?",
                    "required": true,
                    "minSelections": 1,
                    "maxSelections": 2,
                    "options": [
                      {
                        "id": "perf",
                        "label": "Editor performance",
                        "followUpQuestions": [
                          {
                            "_type": "MultiSelectQuestion",
                            "id": "fu1a-perf-where",
                            "title": "Where do you notice performance problems most?",
                            "required": false,
                            "minSelections": 0,
                            "maxSelections": 3,
                            "options": [
                              { "id": "startup",  "label": "Editor startup" },
                              { "id": "pie",      "label": "Play-in-editor" },
                              { "id": "compile",  "label": "Shader / blueprint compile" }
                            ]
                          }
                        ]
                      },
                      { "id": "stability", "label": "Stability / crashes" },
                      { "id": "docs",      "label": "Documentation" }
                    ]
                  },
                  {
                    "_type": "MultiSelectQuestion",
                    "id": "fu2-priority",
                    "title": "Which of these should we prioritize next?",
                    "required": false,
                    "minSelections": 0,
                    "maxSelections": 1,
                    "options": [
                      { "id": "quality", "label": "Quality / polish" },
                      { "id": "features","label": "New features" },
                      { "id": "speed",   "label": "Speed / performance" }
                    ]
                  }
                ]
              },
              { "value": 5,  "category": "passive" },
              {
                "value": 10,
                "label": "Extremely likely",
                "category": "promoter",
                "followUpQuestions": [
                  {
                    "_type": "MultiSelectQuestion",
                    "id": "fu-promoter",
                    "title": "What do you love most?",
                    "required": false,
                    "minSelections": 1,
                    "maxSelections": 2,
                    "options": [
                      { "id": "rendering", "label": "Rendering quality" },
                      { "id": "community", "label": "Community" }
                    ]
                  }
                ]
              }
            ]
          }
        ],
        "thankYouTitle": "Thank you!",
        "thankYouBody": "Your detailed feedback is invaluable."
      },
      "placements": [ { "trackingId": "33333333-0000-0000-0000-000000000000", "tag": "Product.UEFN" } ]
    }
  ],
  "tcId": "sample-deep-fu"
}
)json");
		return *Sample;
	}

	// --- Sample 6: Multi-select & skip -------------------------------------------------------------
	// Standalone MultiSelect roots (no NPS): one with min/max limits + free text, one not required
	// (exercises the Skip control), and one unconstrained. Verifies selection gating, the free-text
	// field, and that Skip advances past a non-required question.
	static const TCHAR* SampleMultiSelectAndSkip()
	{
		static const FString Sample = UTF8_TO_TCHAR(R"json(
{
  "contentItems": [
    {
      "contentHash": "sample-multiselect-skip",
      "contentSchemaName": "Survey",
      "contentFields": {
        "id": "ue-multiselect-skip",
        "name": "Multi-select & Skip",
        "introTitle": "A few preference questions",
        "introBody": "Some are optional - feel free to skip.",
        "questions": [
          {
            "_type": "MultiSelectQuestion",
            "id": "ms-limited",
            "title": "Pick 1 to 2 features you use most (free text allowed):",
            "required": true,
            "minSelections": 1,
            "maxSelections": 2,
            "allowFreeText": true,
            "freeTextLabel": "Something else?",
            "options": [
              { "id": "blueprints", "label": "Blueprints" },
              { "id": "cpp",        "label": "C++" },
              { "id": "verse",      "label": "Verse" },
              { "id": "materials",  "label": "Materials" },
              { "id": "niagara",    "label": "Niagara" }
            ]
          },
          {
            "_type": "MultiSelectQuestion",
            "id": "ms-optional",
            "title": "Optional: which platforms do you target? (you may skip)",
            "required": false,
            "minSelections": 0,
            "maxSelections": 0,
            "options": [
              { "id": "pc",      "label": "PC" },
              { "id": "console", "label": "Console" },
              { "id": "mobile",  "label": "Mobile" }
            ]
          },
          {
            "_type": "MultiSelectQuestion",
            "id": "ms-unconstrained",
            "title": "Select all the topics you'd like more docs on:",
            "required": false,
            "minSelections": 0,
            "maxSelections": 0,
            "allowFreeText": true,
            "freeTextLabel": "Another topic?",
            "options": [
              { "id": "rendering", "label": "Rendering" },
              { "id": "physics",   "label": "Physics" },
              { "id": "audio",     "label": "Audio" },
              { "id": "net",       "label": "Networking" }
            ]
          }
        ],
        "thankYouTitle": "Thanks for your input!",
        "thankYouBody": "This helps us prioritize."
      },
      "placements": [ { "trackingId": "44444444-0000-0000-0000-000000000000", "tag": "Product.UEFN" } ]
    }
  ],
  "tcId": "sample-multiselect-skip"
}
)json");
		return *Sample;
	}

	// --- Sample 7: Minimal NPS (optional fields absent) --------------------------------------------
	// Strips every optional field at once: no introTitle/introBody (opens straight on the question),
	// no allowComment, no allowContactOptIn, no thankYouTitle/thankYouBody, no per-option labels.
	// Verifies the bare-survey path - the no-intro branch in SNPSSurvey::Construct, an NPS widget with
	// neither comment nor opt-in, and the empty thank-you screen.
	static const TCHAR* SampleMinimalNPS()
	{
		static const FString Sample = UTF8_TO_TCHAR(R"json(
{
  "contentItems": [
    {
      "contentHash": "sample-minimal-nps",
      "contentSchemaName": "Survey",
      "contentFields": {
        "id": "ue-minimal-nps",
        "name": "Minimal NPS",
        "questions": [
          {
            "_type": "NPSScoreQuestion",
            "id": "q1-nps",
            "title": "How likely are you to recommend Unreal Engine?",
            "required": true,
            "options": [
              { "value": 0,  "category": "detractor" },
              { "value": 5,  "category": "passive" },
              { "value": 10, "category": "promoter" }
            ]
          }
        ]
      },
      "placements": [ { "trackingId": "55555555-0000-0000-0000-000000000000", "tag": "Product.UEFN" } ]
    }
  ],
  "tcId": "sample-minimal-nps"
}
)json");
		return *Sample;
	}

	// --- Sample 8: NPS without intro (isolated) ----------------------------------------------------
	// Comment, contact opt-in, and thank-you are all present; only the intro is omitted. Verifies the
	// survey opens straight on the first question (no "Begin" screen) while everything else is intact.
	static const TCHAR* SampleNPS_NoIntro()
	{
		static const FString Sample = UTF8_TO_TCHAR(R"json(
{
  "contentItems": [
    {
      "contentHash": "sample-no-intro",
      "contentSchemaName": "Survey",
      "contentFields": {
        "id": "ue-no-intro",
        "name": "NPS No Intro",
        "questions": [
          {
            "_type": "NPSScoreQuestion",
            "id": "q1-nps",
            "title": "How likely are you to recommend Unreal Engine?",
            "required": true,
            "allowComment": true,
            "commentPrompt": "What's the primary reason for your score?",
            "allowContactOptIn": true,
            "contactOptInLabel": "Epic may contact me about my feedback",
            "options": [
              { "value": 0,  "label": "Not at all likely", "category": "detractor" },
              { "value": 5,  "category": "passive" },
              { "value": 10, "label": "Extremely likely",   "category": "promoter" }
            ]
          }
        ],
        "thankYouTitle": "Thank you for your feedback!",
        "thankYouBody": "Your input helps us build a better Unreal Engine."
      },
      "placements": [ { "trackingId": "66666666-0000-0000-0000-000000000000", "tag": "Product.UEFN" } ]
    }
  ],
  "tcId": "sample-no-intro"
}
)json");
		return *Sample;
	}

	// --- Sample 9: NPS without comment (isolated) --------------------------------------------------
	// Intro and thank-you present; allowComment omitted but contact opt-in kept on - verifies the NPS
	// widget lays out correctly with an opt-in checkbox but no comment field above it.
	static const TCHAR* SampleNPS_NoComment()
	{
		static const FString Sample = UTF8_TO_TCHAR(R"json(
{
  "contentItems": [
    {
      "contentHash": "sample-no-comment",
      "contentSchemaName": "Survey",
      "contentFields": {
        "id": "ue-no-comment",
        "name": "NPS No Comment",
        "introTitle": "Quick question",
        "introBody": "Just one tap - no typing required.",
        "questions": [
          {
            "_type": "NPSScoreQuestion",
            "id": "q1-nps",
            "title": "How likely are you to recommend Unreal Engine?",
            "required": true,
            "allowContactOptIn": true,
            "contactOptInLabel": "Epic may contact me about my feedback",
            "options": [
              { "value": 0,  "label": "Not at all likely", "category": "detractor" },
              { "value": 5,  "category": "passive" },
              { "value": 10, "label": "Extremely likely",   "category": "promoter" }
            ]
          }
        ],
        "thankYouTitle": "Thanks!",
        "thankYouBody": "We appreciate your input."
      },
      "placements": [ { "trackingId": "77777777-0000-0000-0000-000000000000", "tag": "Product.UEFN" } ]
    }
  ],
  "tcId": "sample-no-comment"
}
)json");
		return *Sample;
	}

	// --- Sample 10: MultiSelect - min only ---------------------------------------------------------
	// minSelections set, no maxSelections, no free text. Verifies Next stays disabled until at least
	// `min` options are selected, with no upper bound.
	static const TCHAR* SampleMultiSelect_MinOnly()
	{
		static const FString Sample = UTF8_TO_TCHAR(R"json(
{
  "contentItems": [
    {
      "contentHash": "sample-ms-min",
      "contentSchemaName": "Survey",
      "contentFields": {
        "id": "ue-ms-min",
        "name": "MultiSelect Min Only",
        "questions": [
          {
            "_type": "MultiSelectQuestion",
            "id": "ms-min",
            "title": "Pick at least 2 areas you'd like us to focus on:",
            "required": true,
            "minSelections": 2,
            "options": [
              { "id": "perf",       "label": "Performance" },
              { "id": "stability",  "label": "Stability" },
              { "id": "docs",       "label": "Documentation" },
              { "id": "tooling",    "label": "Tooling" },
              { "id": "samples",    "label": "Samples" }
            ]
          }
        ]
      },
      "placements": [ { "trackingId": "88888888-0000-0000-0000-000000000002", "tag": "Product.UEFN" } ]
    }
  ],
  "tcId": "sample-ms-min"
}
)json");
		return *Sample;
	}

	// --- Sample 11: MultiSelect - max only ---------------------------------------------------------
	// maxSelections set, no minSelections, not required. Verifies you can't exceed `max` and that zero
	// selections is allowed (the question can be skipped).
	static const TCHAR* SampleMultiSelect_MaxOnly()
	{
		static const FString Sample = UTF8_TO_TCHAR(R"json(
{
  "contentItems": [
    {
      "contentHash": "sample-ms-max",
      "contentSchemaName": "Survey",
      "contentFields": {
        "id": "ue-ms-max",
        "name": "MultiSelect Max Only",
        "questions": [
          {
            "_type": "MultiSelectQuestion",
            "id": "ms-max",
            "title": "Pick up to 2 favorite features (optional):",
            "required": false,
            "maxSelections": 2,
            "options": [
              { "id": "blueprints", "label": "Blueprints" },
              { "id": "verse",      "label": "Verse" },
              { "id": "niagara",    "label": "Niagara" },
              { "id": "materials",  "label": "Materials" }
            ]
          }
        ]
      },
      "placements": [ { "trackingId": "88888888-0000-0000-0000-000000000003", "tag": "Product.UEFN" } ]
    }
  ],
  "tcId": "sample-ms-max"
}
)json");
		return *Sample;
	}

	// --- Sample 12: MultiSelect - free text only ---------------------------------------------------
	// allowFreeText + freeTextLabel, no min/max. Verifies the free-text field renders with no selection
	// limits gating Next.
	static const TCHAR* SampleMultiSelect_FreeTextOnly()
	{
		static const FString Sample = UTF8_TO_TCHAR(R"json(
{
  "contentItems": [
    {
      "contentHash": "sample-ms-freetext",
      "contentSchemaName": "Survey",
      "contentFields": {
        "id": "ue-ms-freetext",
        "name": "MultiSelect Free Text Only",
        "questions": [
          {
            "_type": "MultiSelectQuestion",
            "id": "ms-freetext",
            "title": "Which tools do you use? (add your own below)",
            "required": false,
            "allowFreeText": true,
            "freeTextLabel": "Something else?",
            "options": [
              { "id": "vscode",  "label": "VS Code" },
              { "id": "rider",   "label": "Rider" },
              { "id": "vs",      "label": "Visual Studio" }
            ]
          }
        ]
      },
      "placements": [ { "trackingId": "88888888-0000-0000-0000-000000000004", "tag": "Product.UEFN" } ]
    }
  ],
  "tcId": "sample-ms-freetext"
}
)json");
		return *Sample;
	}

	// --- Sample 12b: SingleSelect - radio + Next ---------------------------------------------------
	// _type SingleSelectQuestion: mutually-exclusive pills (picking one clears the others), required so
	// Next gates until exactly one is chosen. Reuses the multi-select widget in single-select mode.
	static const TCHAR* SampleSingleSelect()
	{
		static const FString Sample = UTF8_TO_TCHAR(R"json(
{
  "contentItems": [
    {
      "contentHash": "sample-single-select",
      "contentSchemaName": "Survey",
      "contentFields": {
        "id": "ue-single-select",
        "name": "Single Select",
        "questions": [
          {
            "_type": "SingleSelectQuestion",
            "id": "ss-primary-tool",
            "title": "Which do you use most?",
            "required": true,
            "options": [
              { "id": "uefn",   "label": "UEFN" },
              { "id": "ue5",    "label": "Unreal Engine 5" },
              { "id": "verse",  "label": "Verse" },
              { "id": "other",  "label": "Something else" }
            ]
          }
        ]
      },
      "placements": [ { "trackingId": "88888888-0000-0000-0000-000000000006", "tag": "Product.UEFN" } ]
    }
  ],
  "tcId": "sample-single-select"
}
)json");
		return *Sample;
	}

	// --- Sample 13: MultiSelect - none (plain + skip) ----------------------------------------------
	// No min/max/free text, not required. The plainest multi-select; exercises the Skip control as a
	// clean isolated baseline.
	static const TCHAR* SampleMultiSelect_None()
	{
		static const FString Sample = UTF8_TO_TCHAR(R"json(
{
  "contentItems": [
    {
      "contentHash": "sample-ms-none",
      "contentSchemaName": "Survey",
      "contentFields": {
        "id": "ue-ms-none",
        "name": "MultiSelect None",
        "questions": [
          {
            "_type": "MultiSelectQuestion",
            "id": "ms-none",
            "title": "Which platforms do you ship to? (optional)",
            "required": false,
            "options": [
              { "id": "pc",      "label": "PC" },
              { "id": "console", "label": "Console" },
              { "id": "mobile",  "label": "Mobile" }
            ]
          }
        ]
      },
      "placements": [ { "trackingId": "88888888-0000-0000-0000-000000000005", "tag": "Product.UEFN" } ]
    }
  ],
  "tcId": "sample-ms-none"
}
)json");
		return *Sample;
	}

	// --- Sample 14: NPS category styling -----------------------------------------------------------
	// A contiguous 0-10 scale with an explicit category on every option EXCEPT value 5, which omits it.
	// Verifies the flat 3-bucket color/emoji (detractor red/sad, passive yellow/neutral, promoter
	// green/happy) and that the un-categorized option falls back to the position gradient in the same
	// survey. The back chip after clicking should mirror the chosen option's category look.
	static const TCHAR* SampleNPSCategoryStyling()
	{
		static const FString Sample = UTF8_TO_TCHAR(R"json(
{
  "contentItems": [
    {
      "contentHash": "sample-nps-category",
      "contentSchemaName": "Survey",
      "contentFields": {
        "id": "ue-nps-category",
        "name": "NPS Category Styling",
        "introTitle": "Category-driven styling",
        "introBody": "Detractors red, passives yellow, promoters green - value 5 omits its category to show the gradient fallback.",
        "questions": [
          {
            "_type": "NPSScoreQuestion",
            "id": "q1-nps-cat",
            "title": "How likely are you to recommend Unreal Engine?",
            "required": true,
            "options": [
              { "value": 0,  "label": "Not at all likely", "category": "detractor" },
              { "value": 1,  "category": "detractor" },
              { "value": 2,  "category": "detractor" },
              { "value": 3,  "category": "detractor" },
              { "value": 4,  "category": "detractor" },
              { "value": 5 },
              { "value": 6,  "category": "detractor" },
              { "value": 7,  "category": "passive" },
              { "value": 8,  "category": "passive" },
              { "value": 9,  "category": "promoter" },
              { "value": 10, "label": "Extremely likely", "category": "promoter" }
            ]
          }
        ],
        "thankYouTitle": "Thanks!",
        "thankYouBody": "Styling check complete."
      },
      "placements": [ { "trackingId": "99999999-0000-0000-0000-000000000000", "tag": "Product.UEFN" } ]
    }
  ],
  "tcId": "sample-nps-category"
}
)json");
		return *Sample;
	}

	// --- Sample 15: Score follow-up THEN a second root question ------------------------------------
	// NPS root1 where the detractor score (value 0) has a follow-up multiselect; then a SECOND root
	// question. Walk: score 0 -> FU1 -> (FU1 exhausted, pops) -> root2 -> hit Back. Returning to FU1
	// crosses the popped follow-up frame, so it exercises that the back chip restores the SCORE emoji
	// (and, now, that the multiselect re-highlights its prior selections). Pick value 0 to see it.
	static const TCHAR* SampleScoreFollowUpThenRoot()
	{
		static const FString Sample = UTF8_TO_TCHAR(R"json(
{
  "contentItems": [
    {
      "contentHash": "sample-score-fu-then-root",
      "contentSchemaName": "Survey",
      "contentFields": {
        "id": "ue-score-fu-then-root",
        "name": "Score Follow-up then Second Root",
        "introTitle": "Back-nav across a follow-up",
        "introBody": "Pick the lowest score to get a follow-up; answer it, then a second main question appears. Hit Back there - you should return to the follow-up with the score's emoji chip on the back control.",
        "questions": [
          {
            "_type": "NPSScoreQuestion",
            "id": "root1-nps",
            "title": "How likely are you to recommend Unreal Engine?",
            "required": true,
            "options": [
              {
                "value": 0,
                "label": "Not at all likely",
                "category": "detractor",
                "followUpQuestions": [
                  {
                    "_type": "MultiSelectQuestion",
                    "id": "fu1-areas",
                    "title": "Which areas need the most improvement?",
                    "required": false,
                    "minSelections": 1,
                    "maxSelections": 2,
                    "options": [
                      { "id": "perf",      "label": "Editor performance" },
                      { "id": "stability", "label": "Stability / crashes" },
                      { "id": "docs",      "label": "Documentation" }
                    ]
                  }
                ]
              },
              { "value": 5,  "category": "passive" },
              { "value": 10, "label": "Extremely likely", "category": "promoter" }
            ]
          },
          {
            "_type": "MultiSelectQuestion",
            "id": "root2-platforms",
            "title": "Second main question: which platforms do you target?",
            "required": false,
            "options": [
              { "id": "pc",      "label": "PC" },
              { "id": "console", "label": "Console" },
              { "id": "mobile",  "label": "Mobile" }
            ]
          }
        ],
        "thankYouTitle": "Thanks!",
        "thankYouBody": "Back-nav test complete."
      },
      "placements": [ { "trackingId": "aaaa0000-0000-0000-0000-000000000001", "tag": "Product.UEFN", "locations": [ "toast" ] } ]
    }
  ],
  "tcId": "sample-score-fu-then-root"
}
)json");
		return *Sample;
	}

	/** A launchable sample configuration. JsonProvider returns a full /target response envelope. */
	struct FSurveySample
	{
		const TCHAR* MenuName;          // unique tool-menu entry name (no spaces)
		FText Label;                    // submenu label
		FText Tooltip;                  // what this config exercises
		const TCHAR* (*JsonProvider)(); // returns the /target response JSON
	};

	static const TArray<FSurveySample>& GetSurveySamples()
	{
		static const TArray<FSurveySample> Samples = {
			{ TEXT("NPS_0to10"), LOCTEXT("Sample_0to10", "NPS 0-10 (contiguous)"),
				LOCTEXT("Sample_0to10_Tip", "Standard 11-point NPS scale, comment + contact opt-in, no follow-ups."),
				&SampleNPS_0to10 },
			{ TEXT("NPS_1to5"), LOCTEXT("Sample_1to5", "NPS 1-5 (short scale)"),
				LOCTEXT("Sample_1to5_Tip", "A 5-point rating scale - verifies short scales aren't forced to 0-10."),
				&SampleNPS_1to5 },
			{ TEXT("NPS_Gapped"), LOCTEXT("Sample_Gapped", "Gapped NPS (gap-fill)"),
				LOCTEXT("Sample_Gapped_Tip", "Spec example with gaps (0,6,7,8,9,10); the parser fills 1-5 to make the scale contiguous."),
				&SampleNPS_Gapped },
			{ TEXT("MultipleRoots"), LOCTEXT("Sample_MultiRoot", "Multiple root questions"),
				LOCTEXT("Sample_MultiRoot_Tip", "Three sequential root questions (not follow-ups); verifies root-to-root advance and N of M."),
				&SampleMultipleRoots },
			{ TEXT("DeepFollowUps"), LOCTEXT("Sample_DeepFU", "Deep / sequential follow-ups"),
				LOCTEXT("Sample_DeepFU_Tip", "Sequential follow-ups plus a nested follow-up; verifies depth-first recursion and tier numbering."),
				&SampleDeepFollowUps },
			{ TEXT("MultiSelectSkip"), LOCTEXT("Sample_MultiSkip", "Multi-select & skip"),
				LOCTEXT("Sample_MultiSkip_Tip", "Multi-select with min/max + free text, plus a non-required question to exercise Skip."),
				&SampleMultiSelectAndSkip },
			{ TEXT("MinimalNPS"), LOCTEXT("Sample_Minimal", "Minimal NPS (no optional fields)"),
				LOCTEXT("Sample_Minimal_Tip", "Strips intro, comment, contact opt-in, thank-you, and labels - the bare-survey path."),
				&SampleMinimalNPS },
			{ TEXT("NPS_NoIntro"), LOCTEXT("Sample_NoIntro", "NPS without intro"),
				LOCTEXT("Sample_NoIntro_Tip", "Intro omitted (opens straight on the question); comment, opt-in, thank-you all present."),
				&SampleNPS_NoIntro },
			{ TEXT("NPS_NoComment"), LOCTEXT("Sample_NoComment", "NPS without comment"),
				LOCTEXT("Sample_NoComment_Tip", "Comment field omitted but contact opt-in kept - verifies opt-in lays out without a comment box."),
				&SampleNPS_NoComment },
			{ TEXT("MS_MinOnly"), LOCTEXT("Sample_MSMin", "Multi-select: min only"),
				LOCTEXT("Sample_MSMin_Tip", "minSelections set, no max/free text - Next gates until the minimum is selected."),
				&SampleMultiSelect_MinOnly },
			{ TEXT("MS_MaxOnly"), LOCTEXT("Sample_MSMax", "Multi-select: max only"),
				LOCTEXT("Sample_MSMax_Tip", "maxSelections set, not required - can't exceed max, zero allowed."),
				&SampleMultiSelect_MaxOnly },
			{ TEXT("MS_FreeTextOnly"), LOCTEXT("Sample_MSFree", "Multi-select: free text only"),
				LOCTEXT("Sample_MSFree_Tip", "allowFreeText with no selection limits - free-text field, no gating."),
				&SampleMultiSelect_FreeTextOnly },
			{ TEXT("SingleSelect"), LOCTEXT("Sample_SingleSelect", "Single-select (radio + Next)"),
				LOCTEXT("Sample_SingleSelect_Tip", "SingleSelectQuestion: mutually-exclusive pills (a new pick clears the prior), required so Next gates on one choice."),
				&SampleSingleSelect },
			{ TEXT("MS_None"), LOCTEXT("Sample_MSNone", "Multi-select: none (plain + skip)"),
				LOCTEXT("Sample_MSNone_Tip", "No limits or free text, not required - plainest multi-select, exercises Skip."),
				&SampleMultiSelect_None },
			{ TEXT("NPS_Category"), LOCTEXT("Sample_Category", "NPS category styling"),
				LOCTEXT("Sample_Category_Tip", "Explicit categories drive flat red/yellow/green color+emoji; value 5 omits category to show the gradient fallback."),
				&SampleNPSCategoryStyling },
			{ TEXT("ScoreFU_ThenRoot"), LOCTEXT("Sample_ScoreFUThenRoot", "Score follow-up then 2nd root (back-nav)"),
				LOCTEXT("Sample_ScoreFUThenRoot_Tip", "Pick the lowest score -> follow-up -> a second root question -> Back: verifies the back chip restores the score emoji across the popped follow-up frame."),
				&SampleScoreFollowUpThenRoot },
		};
		return Samples;
	}

	static void ShowSampleSurvey(const FSurveySample& Sample, ESurveySurface Surface)
	{
		TSharedRef<FSurvey> Survey = MakeShared<FSurvey>();
		if (FSurveyResponseParser::ParseTargetResponse(Sample.JsonProvider(), *Survey))
		{
			FSurveyManager::Get()->PresentSurvey(Survey, Surface);
		}
	}

	// Builds the per-sample submenu: a Toast and a Window entry, each launching that sample.
	static void BuildSampleSurfaceMenu(UToolMenu* Menu, FSurveySample Sample)
	{
		FToolMenuSection& Section = Menu->FindOrAddSection(TEXT("Surfaces"));
		Section.AddMenuEntry(
			TEXT("Toast"),
			LOCTEXT("SurfaceToast", "Toast"),
			LOCTEXT("SurfaceToastTip", "Show this sample as a notification toast."),
			FSlateIcon(FAppStyle::GetAppStyleSetName(), "Icons.Plus"),
			FUIAction(FExecuteAction::CreateLambda([Sample]{ ShowSampleSurvey(Sample, ESurveySurface::Toast); })));
		Section.AddMenuEntry(
			TEXT("Window"),
			LOCTEXT("SurfaceWindow", "Window"),
			LOCTEXT("SurfaceWindowTip", "Show this sample in a standalone window."),
			FSlateIcon(FAppStyle::GetAppStyleSetName(), "Icons.Plus"),
			FUIAction(FExecuteAction::CreateLambda([Sample]{ ShowSampleSurvey(Sample, ESurveySurface::Window); })));
	}

	// Opens the dev query/inspect tool in its own standalone window.
	static void OpenQueryDebugWindow()
	{
		const TSharedRef<SWindow> Window = SNew(SWindow)
			.Title(LOCTEXT("QueryDebugTitle", "Survey - Query Targeting (dev)"))
			.ClientSize(FVector2D(620.0f, 560.0f))
			.SupportsMaximize(false)
			.SupportsMinimize(false);
		Window->SetContent(SNew(SSurveyQueryDebugWindow));
		FSlateApplication::Get().AddWindow(Window);
	}

	// Dev gate for the Survey test menu (samples + the Query Targeting tool). In non-shipping editors it
	// defaults off (0) so the menu is hidden; set `Survey.ShowDevMenu 1` to reveal it. The whole menu is
	// compiled out of shipping (see the #if at the top of this namespace). Gates only this menu, not the survey.
	static int32 GShowSurveyDevMenu = 0;

	// Does the actual menu extension. Run via UToolMenus' startup callback so it fires once ToolMenus
	// is ready and is re-applied whenever menus are rebuilt - calling ExtendMenu directly at an
	// arbitrary module phase can miss the build and the entries never appear.
	static void RegisterSurveyMenuEntries()
	{
		UToolMenus* ToolMenus = UToolMenus::Get();
		if (!ToolMenus)
		{
			return; // ToolMenus not up yet (e.g. an early cvar-set fired this); the startup callback will run it
		}
		UToolMenu* Menu = ToolMenus->ExtendMenu(TEXT("LevelEditor.MainMenu.Window"));
		if (!Menu)
		{
			return;
		}

		// Idempotent: drop any prior add so toggling Survey.ShowDevMenu adds/removes the menu cleanly.
		Menu->RemoveSection(TEXT("Survey"));

		// Dev gate: these are dev test tools, so only present them when Survey.ShowDevMenu is set. Default
		// off so the menu never appears in release. (Gates ONLY this menu - the survey itself is unaffected.)
		if (GShowSurveyDevMenu == 0)
		{
			return;
		}

		FToolMenuSection& Section = Menu->FindOrAddSection(TEXT("Survey"));
		Section.AddSubMenu(
			TEXT("SurveySamples"),
			LOCTEXT("SurveySamples", "Survey Samples"),
			LOCTEXT("SurveySamplesTip", "Launch a sample survey configuration as a toast or window (dev test)."),
			FNewToolMenuDelegate::CreateLambda([](UToolMenu* SubMenu)
			{
				FToolMenuSection& SamplesSection = SubMenu->FindOrAddSection(TEXT("Samples"));
				for (const FSurveySample& Sample : GetSurveySamples())
				{
					SamplesSection.AddSubMenu(
						Sample.MenuName,
						Sample.Label,
						Sample.Tooltip,
						FNewToolMenuDelegate::CreateLambda([Sample](UToolMenu* SurfaceMenu)
						{
							BuildSampleSurfaceMenu(SurfaceMenu, Sample);
						}));
				}
			}),
			false,
			FSlateIcon(FAppStyle::GetAppStyleSetName(), "Icons.Plus"));

		// Sibling entry: the live query/inspect tool (real /target request -> raw JSON -> optional present).
		Section.AddMenuEntry(
			TEXT("SurveyQueryDebug"),
			LOCTEXT("SurveyQueryDebug", "Query Targeting (dev)..."),
			LOCTEXT("SurveyQueryDebugTip", "Run the real /target query with editable eligibility params and inspect the raw JSON response before piping it through the system."),
			FSlateIcon(FAppStyle::GetAppStyleSetName(), "Icons.Search"),
			FUIAction(FExecuteAction::CreateStatic(&OpenQueryDebugWindow)));
	}

	// Toggling the gate re-runs the extension and refreshes open menus so it works live, not just at startup.
	// RegisterSurveyMenuEntries clears its section first, so re-running it is idempotent.
	static void HandleShowSurveyDevMenuChanged(IConsoleVariable*)
	{
		RegisterSurveyMenuEntries();
		if (UToolMenus* ToolMenus = UToolMenus::Get())
		{
			ToolMenus->RefreshAllWidgets();
		}
	}

	static FAutoConsoleVariableRef CVarShowSurveyDevMenu(
		TEXT("Survey.ShowDevMenu"),
		GShowSurveyDevMenu,
		TEXT("Dev only: when non-zero, shows the Survey dev menu (samples + Query Targeting tool) under the Window menu. Off (0) by default so it stays hidden."),
		FConsoleVariableDelegate::CreateStatic(&HandleShowSurveyDevMenuChanged),
		ECVF_Default);
#endif // !UE_BUILD_SHIPPING

	void Register()
	{
#if !UE_BUILD_SHIPPING
		// RegisterStartupCallback runs the delegate immediately if ToolMenus is already up, otherwise
		// defers it until ToolMenus initializes - so this is safe to call from StartupModule.
		UToolMenus::RegisterStartupCallback(
			FSimpleMulticastDelegate::FDelegate::CreateStatic(&RegisterSurveyMenuEntries));
#endif // !UE_BUILD_SHIPPING
	}
}

#undef LOCTEXT_NAMESPACE
