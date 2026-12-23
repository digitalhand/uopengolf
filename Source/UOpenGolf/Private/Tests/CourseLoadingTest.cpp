// SPDX-License-Identifier: MIT
// The course loading screen: its stages, what it shows, and the course facts it is given.
#if WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS

#include "AssetRegistry/IAssetRegistry.h"
#include "Course/CourseLoadingSubsystem.h"
#include "Course/CourseLoadProgress.h"
#include "Engine/Engine.h"
#include "Engine/Texture2D.h"
#include "Misc/AutomationTest.h"
#include "OpenGolfSettings.h"
#include "Tests/TestCourses.h"
#include "Tests/RenderedPlay.h"
#include "UI/Menu/CourseLoadingScreen.h"
#include "UOpenGolfRange.h"
#include "Widgets/Text/STextBlock.h"

namespace CourseLoadingTestDetail
{
    FString TextOf(const TSharedRef<SWidget>& Root, FName Tag)
    {
        const TSharedPtr<SWidget> Found = RenderedPlay::WithTag(Root, Tag);
        return Found ? StaticCastSharedPtr<STextBlock>(Found)->GetText().ToString() : FString();
    }

    TSharedRef<FCourseLoadState> StateAt(ECourseLoadStage Stage, ELaunchMonitorConnectionState Monitor, float Opacity = 1.0f)
    {
        const TSharedRef<FCourseLoadState> State = MakeShared<FCourseLoadState>();
        FCourseLoadSnapshot Snapshot;
        Snapshot.Stage = Stage;
        Snapshot.Monitor = Monitor;
        Snapshot.Opacity = Opacity;
        State->Set(Snapshot);
        return State;
    }
} // namespace CourseLoadingTestDetail

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCourseLoadingProgressTest, "UOpenGolf.Loading.Progress",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCourseLoadingProgressTest::RunTest(const FString& Parameters)
{
    float Total = 0.0f;
    for (int32 Index = 0; Index < CourseLoad::StageCount; ++Index)
        Total += CourseLoad::Weight(static_cast<ECourseLoadStage>(Index));
    TestEqual(TEXT("The stages fill the whole bar"), Total, 1.0f, 1e-5f);
    TestEqual(TEXT("Nothing is filled while the level loads"), CourseLoad::FractionBefore(ECourseLoadStage::Map), 0.0f);
    TestEqual(TEXT("The level is half the bar"), CourseLoad::FractionBefore(ECourseLoadStage::Hole), 0.5f, 1e-5f);
    TestEqual(TEXT("The six stages after it share the other half: the hole map is the last"), CourseLoad::FractionBefore(ECourseLoadStage::HoleMap),
        1.0f - 0.5f / 6, 1e-5f);
    TestEqual(TEXT("Done fills the bar"), CourseLoad::FractionBefore(ECourseLoadStage::Done), 1.0f);

    TestEqual(TEXT("The grass is placed once the course's assets are in, step 4 of 7"), CourseLoad::StepText(ECourseLoadStage::Turf).ToString(),
        FString(TEXT("4 of 7")));
    TestTrue(TEXT("...before the shaders, which its blades need"), ECourseLoadStage::Turf == static_cast<ECourseLoadStage>(static_cast<int32>(ECourseLoadStage::Shaders) - 1)
        && ECourseLoadStage::Assets == static_cast<ECourseLoadStage>(static_cast<int32>(ECourseLoadStage::Turf) - 1));
    TestEqual(TEXT("The grass stage"), CourseLoad::StatusText(ECourseLoadStage::Turf, 1).ToString(), FString(TEXT("Placing the grass…")));
    TestEqual(TEXT("Shaders are step 5 of 7"), CourseLoad::StepText(ECourseLoadStage::Shaders).ToString(), FString(TEXT("5 of 7")));
    TestTrue(TEXT("Done has no step"), CourseLoad::StepText(ECourseLoadStage::Done).IsEmpty());
    TestEqual(TEXT("The hole stage names the first hole"), CourseLoad::StatusText(ECourseLoadStage::Hole, 10).ToString(), FString(TEXT("Setting up hole 10…")));
    TestEqual(TEXT("The hole map stage"), CourseLoad::StatusText(ECourseLoadStage::HoleMap, 1).ToString(), FString(TEXT("Drawing the hole map…")));

    // What the engine is still preparing joins the status line, in place of its own text in the corner.
    const FText Textures = FText::FromString(TEXT("Textures"));
    const FText Shaders = FText::FromString(TEXT("Shaders"));
    const FText Meshes = FText::FromString(TEXT("Static Meshes"));
    TestTrue(TEXT("An empty list reads nothing"), CourseLoad::ListText({}).IsEmpty());
    TestEqual(TEXT("One kind"), CourseLoad::ListText({Textures}).ToString(), FString(TEXT("Textures")));
    TestEqual(TEXT("Two kinds"), CourseLoad::ListText({Textures, Shaders}).ToString(), FString(TEXT("Textures and Shaders")));
    const FText Three = CourseLoad::ListText({Textures, Shaders, Meshes});
    TestEqual(TEXT("Three kinds"), Three.ToString(), FString(TEXT("Textures, Shaders, and Static Meshes")));
    TestEqual(TEXT("The level load names what is being prepared"), CourseLoad::StatusText(ECourseLoadStage::Map, 1, Three).ToString(),
        FString(TEXT("Loading the course. Preparing Textures, Shaders, and Static Meshes.")));
    TestEqual(TEXT("The shaders stage is the list alone, not \"Preparing shaders\" twice"),
        CourseLoad::StatusText(ECourseLoadStage::Shaders, 1, Three).ToString(), FString(TEXT("Preparing Textures, Shaders, and Static Meshes.")));
    TestEqual(TEXT("The shaders stage with nothing listed names itself"), CourseLoad::StatusText(ECourseLoadStage::Shaders, 1, FText::GetEmpty()).ToString(),
        FString(TEXT("Preparing shaders…")));
    TestEqual(TEXT("Nothing being prepared leaves the stage alone"), CourseLoad::StatusText(ECourseLoadStage::Map, 1, FText::GetEmpty()).ToString(),
        FString(TEXT("Loading the course…")));
    TestEqual(TEXT("A finished load reads Ready whatever is pending"), CourseLoad::StatusText(ECourseLoadStage::Done, 1, Three).ToString(),
        FString(TEXT("Ready")));

    for (int32 Index = static_cast<int32>(ECourseLoadStage::Hole); Index < CourseLoad::StageCount; ++Index)
    {
        const double Timeout = CourseLoad::StageTimeoutS(static_cast<ECourseLoadStage>(Index));
        TestTrue(FString::Printf(TEXT("Stage %d gives up within the cap"), Index), Timeout > 0.0 && Timeout <= CourseLoad::PostLoadCapS);
    }
    TestTrue(TEXT("The hole map waits past the range's own wait for a ready scene"),
        CourseLoad::StageTimeoutS(ECourseLoadStage::HoleMap) > AUOpenGolfRange::HoleMapReadyTimeoutS);

    TSet<FString> MonitorLines;
    for (const ELaunchMonitorConnectionState State : {ELaunchMonitorConnectionState::Disconnected, ELaunchMonitorConnectionState::Scanning,
             ELaunchMonitorConnectionState::Connecting, ELaunchMonitorConnectionState::Connected, ELaunchMonitorConnectionState::Ready})
        MonitorLines.Add(CourseLoad::MonitorText(State).ToString());
    TestEqual(TEXT("Every launch monitor state reads differently"), MonitorLines.Num(), 5);
    TestEqual(TEXT("A disconnected monitor says so"), CourseLoad::MonitorText(ELaunchMonitorConnectionState::Disconnected).ToString(),
        FString(TEXT("Launch monitor not connected")));

    // Every play client hides the corner text; whichever goes last puts back what was there before the first.
    for (const bool bBefore : {true, false})
    {
        const bool bWas = GAreScreenMessagesEnabled;
        GAreScreenMessagesEnabled = bBefore;
        CourseLoad::HoldScreenMessages();
        CourseLoad::HoldScreenMessages();
        TestFalse(TEXT("Held, the corner text is hidden"), GAreScreenMessagesEnabled);
        CourseLoad::ReleaseScreenMessages();
        TestFalse(TEXT("It stays hidden while another client holds it"), GAreScreenMessagesEnabled);
        CourseLoad::ReleaseScreenMessages();
        TestEqual(TEXT("The last release puts back what was there"), GAreScreenMessagesEnabled, bBefore);
        GAreScreenMessagesEnabled = bWas;
    }

    // The course facts: a single-hole course, played on the range's own tee and cup.
    if (const UGolfCourseDefinition* Course = TestCourses::RangeHole(); TestNotNull(TEXT("The test hole is made"), Course))
    {
        const FCourseLoadInfo Info = UCourseLoadingSubsystem::MakeInfo(*Course, OpenGolfPlay::FOpenGolfRoundSetup());
        TestEqual(TEXT("The screen names the course"), Info.Name.ToString(), Course->DisplayName.ToString());
        TestEqual(TEXT("A single-hole course"), Info.Detail.ToString(),
            FString::Printf(TEXT("1 hole  ·  Par %d  ·  %s"), Course->Par, *GolfSettings::RoundDistance(Course->LengthM)));
        TestEqual(TEXT("The round starts on hole 1"), Info.FirstHole, 1);
        TestEqual(TEXT("The card is the course's preview"), Info.Preview, Course->Preview.Get());

        // A course started before its preview has loaded (one installed a moment ago, whose preview loads in the
        // background) still shows its card.
        TArray<FAssetData> TextureAssets;
        IAssetRegistry::GetChecked().GetAssetsByClass(UTexture2D::StaticClass()->GetClassPathName(), TextureAssets);
        const FAssetData* Unloaded = TextureAssets.FindByPredicate([](const FAssetData& Asset)
            { return !Asset.IsAssetLoaded() && Asset.PackageName.ToString().StartsWith(TEXT("/OpenGolf")); });
        if (TestNotNull(TEXT("A texture not loaded yet is found"), Unloaded))
        {
            UGolfCourseDefinition* Installed = DuplicateObject(Course, GetTransientPackage());
            Installed->Preview = TSoftObjectPtr<UTexture2D>(Unloaded->GetSoftObjectPath());
            const FCourseLoadInfo Later = UCourseLoadingSubsystem::MakeInfo(*Installed, OpenGolfPlay::FOpenGolfRoundSetup());
            TestTrue(TEXT("A preview still loading is on the card"), Later.Preview != nullptr && Later.Preview == Installed->Preview.Get());
        }
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCourseLoadingWidgetTest, "UOpenGolf.Loading.Widget",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCourseLoadingWidgetTest::RunTest(const FString& Parameters)
{
    using namespace CourseLoadingTestDetail;
    FCourseLoadInfo Info;
    Info.Name = FText::FromString(TEXT("Test Links"));
    Info.Detail = FText::FromString(TEXT("18 holes  ·  Par 72  ·  6,512 yd"));
    Info.FirstHole = 10;

    const TSharedRef<FCourseLoadState> State = StateAt(ECourseLoadStage::HoleMap, ELaunchMonitorConnectionState::Ready, 0.4f);
    const TSharedRef<SCourseLoadingScreen> Screen = SNew(SCourseLoadingScreen).Info(Info).State(State);
    TestEqual(TEXT("The root carries the screen's tag"), Screen->GetTag(), SCourseLoadingScreen::WidgetTag);
    TestEqual(TEXT("The course name shows"), TextOf(Screen, TEXT("CourseLoadingName")), FString(TEXT("Test Links")));
    TestEqual(TEXT("The round's facts show"), TextOf(Screen, TEXT("CourseLoadingDetail")), FString(TEXT("18 holes  ·  Par 72  ·  6,512 yd")));
    TestEqual(TEXT("The status names the stage"), TextOf(Screen, TEXT("CourseLoadingStatus")), FString(TEXT("Drawing the hole map…")));
    TestEqual(TEXT("The step counts the stages"), Screen->GetStep().ToString(), FString(TEXT("7 of 7")));
    TestEqual(TEXT("The launch monitor line shows"), TextOf(Screen, TEXT("CourseLoadingMonitor")), FString(TEXT("Launch monitor ready")));
    TestEqual(TEXT("The screen takes the published opacity"), Screen->GetRenderOpacity(), 0.4f);
    const TSharedPtr<SWidget> Card = RenderedPlay::WithTag(Screen, TEXT("CourseLoadingCard"));
    TestTrue(TEXT("A course without a preview shows no card"), Card && Card->GetVisibility() == EVisibility::Collapsed);

    // What the engine is preparing joins the status line while it lasts.
    FCourseLoadSnapshot Preparing = State->Get();
    Preparing.Preparing = FText::FromString(TEXT("Textures and Shaders"));
    State->Set(Preparing);
    Screen->Tick(FGeometry(), 0.0, 0.016f);
    TestEqual(TEXT("The status names what is being prepared"), TextOf(Screen, TEXT("CourseLoadingStatus")),
        FString(TEXT("Drawing the hole map. Preparing Textures and Shaders.")));
    Preparing.Preparing = FText::GetEmpty();
    State->Set(Preparing);
    Screen->Tick(FGeometry(), 0.0, 0.016f);
    TestEqual(TEXT("Once prepared, the status names the stage alone"), TextOf(Screen, TEXT("CourseLoadingStatus")), FString(TEXT("Drawing the hole map…")));

    // The bar reaches the stage's share as the screen ticks, and fills once the load is done.
    Screen->Tick(FGeometry(), 0.0, 5.0f);
    TestEqual(TEXT("The bar reaches the hole map's share"), Screen->GetPercent().Get(0.0f), CourseLoad::FractionBefore(ECourseLoadStage::HoleMap), 1e-3f);
    FCourseLoadSnapshot Done = State->Get();
    Done.Stage = ECourseLoadStage::Done;
    State->Set(Done);
    Screen->Tick(FGeometry(), 0.0, 5.0f);
    TestEqual(TEXT("Done fills the bar"), Screen->GetPercent().Get(0.0f), 1.0f, 1e-3f);
    TestEqual(TEXT("Done reads Ready"), Screen->GetStatus().ToString(), FString(TEXT("Ready")));

    // While the level itself loads nothing reports progress: the bar is a marquee (still under Reduced motion).
    const TSharedRef<FCourseLoadState> MapState = StateAt(ECourseLoadStage::Map, ELaunchMonitorConnectionState::Disconnected);
    FCourseLoadSnapshot Map = MapState->Get();
    Map.MapStart = 100.0;
    MapState->Set(Map);
    const TSharedRef<SCourseLoadingScreen> Loading = SNew(SCourseLoadingScreen).Info(Info).State(MapState);
    TestEqual(TEXT("The level load shows a marquee"), Loading->GetPercent().IsSet(), GolfSettings::Get().ReducedMotion != 0);
    TestEqual(TEXT("The first stage is the level"), Loading->GetStatus().ToString(), FString(TEXT("Loading the course…")));
    TestEqual(TEXT("No monitor says so"), Loading->GetMonitor().ToString(), FString(TEXT("Launch monitor not connected")));
    Loading->Tick(FGeometry(), 102.0, 0.016f);
    TestEqual(TEXT("Short loads omit the timer"), Loading->GetStep().ToString(), FString(TEXT("1 of 7")));
    TestEqual(TEXT("Sweep starts at the left"), Loading->GetSweepPosition(), 0.0f, 1e-4f);
    Loading->Tick(FGeometry(), 103.0, 0.016f);
    TestEqual(TEXT("Slate time advances without game updates"), Loading->GetStep().ToString(), FString(TEXT("1 of 7 · 3s")));
    TestEqual(TEXT("Only normal motion moves the segment"), Loading->GetSweepPosition(), GolfSettings::Get().ReducedMotion ? 0.0f : 1.0f, 1e-4f);
    Map.MapStatus = FText::FromString(TEXT("Preparing course objects…"));
    MapState->Set(Map);
    Loading->Tick(FGeometry(), 108.9, 0.016f);
    TestEqual(TEXT("Map milestones update the status"), Loading->GetStatus().ToString(), Map.MapStatus.ToString());
    TestEqual(TEXT("Milestones preserve elapsed time"), Loading->GetStep().ToString(), FString(TEXT("1 of 7 · 8s")));
    Map.Stage = ECourseLoadStage::Hole;
    MapState->Set(Map);
    Loading->Tick(FGeometry(), 109.0, 0.016f);
    TestEqual(TEXT("The next stage drops the timer"), Loading->GetStep().ToString(), FString(TEXT("2 of 7")));
    TestEqual(TEXT("The next stage drops the milestone"), Loading->GetStatus().ToString(), FString(TEXT("Setting up hole 10…")));
    TestEqual(TEXT("The sweep gives way to measured progress"), Loading->GetPercent().Get(0.0f), CourseLoad::FractionBefore(ECourseLoadStage::Hole));
    const TSharedRef<FCourseLoadState> After = StateAt(ECourseLoadStage::Hole, ELaunchMonitorConnectionState::Disconnected);
    const TSharedRef<SCourseLoadingScreen> Settling = SNew(SCourseLoadingScreen).Info(Info).State(After);
    Settling->Tick(FGeometry(), 0.0, 0.016f);
    TestEqual(TEXT("A loaded level fills its half at once"), Settling->GetPercent().Get(0.0f), CourseLoad::FractionBefore(ECourseLoadStage::Hole), 1e-3f);
    TestEqual(TEXT("The hole stage names the first hole"), Settling->GetStatus().ToString(), FString(TEXT("Setting up hole 10…")));
    return true;
}

#endif
