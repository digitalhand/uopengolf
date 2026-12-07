// SPDX-License-Identifier: MIT
// The course loading screen: its stages, what it shows, and the course facts it is given.
#if WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS

#include "Course/CourseLoadingSubsystem.h"
#include "Misc/AutomationTest.h"
#include "OpenGolfSettings.h"
#include "Tests/BundledCourse.h"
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
    TestEqual(TEXT("The hole map is the last tenth"), CourseLoad::FractionBefore(ECourseLoadStage::HoleMap), 0.9f, 1e-5f);
    TestEqual(TEXT("Done fills the bar"), CourseLoad::FractionBefore(ECourseLoadStage::Done), 1.0f);

    TestEqual(TEXT("Shaders are step 4 of 6"), CourseLoad::StepText(ECourseLoadStage::Shaders).ToString(), FString(TEXT("4 of 6")));
    TestTrue(TEXT("Done has no step"), CourseLoad::StepText(ECourseLoadStage::Done).IsEmpty());
    TestEqual(TEXT("The hole stage names the first hole"), CourseLoad::StatusText(ECourseLoadStage::Hole, 10).ToString(), FString(TEXT("Setting up hole 10…")));
    TestEqual(TEXT("The hole map stage"), CourseLoad::StatusText(ECourseLoadStage::HoleMap, 1).ToString(), FString(TEXT("Drawing the hole map…")));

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

    // The course facts: the bundled course is a single hole played on the range's own tee and cup.
    if (const UGolfCourseDefinition* Course = BundledCourse::Load(); TestNotNull(TEXT("The bundled course loads"), Course))
    {
        const FCourseLoadInfo Info = UCourseLoadingSubsystem::MakeInfo(*Course, OpenGolfPlay::FOpenGolfRoundSetup());
        TestEqual(TEXT("The screen names the course"), Info.Name.ToString(), Course->DisplayName.ToString());
        TestEqual(TEXT("A single-hole course"), Info.Detail.ToString(),
            FString::Printf(TEXT("1 hole  ·  Par %d  ·  %s"), Course->Par, *GolfSettings::RoundDistance(Course->LengthM)));
        TestEqual(TEXT("The round starts on hole 1"), Info.FirstHole, 1);
        TestEqual(TEXT("The card is the course's preview"), Info.Preview, Course->Preview.Get());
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
    TestEqual(TEXT("The step counts the stages"), Screen->GetStep().ToString(), FString(TEXT("6 of 6")));
    TestEqual(TEXT("The launch monitor line shows"), TextOf(Screen, TEXT("CourseLoadingMonitor")), FString(TEXT("Launch monitor ready")));
    TestEqual(TEXT("The screen takes the published opacity"), Screen->GetRenderOpacity(), 0.4f);
    const TSharedPtr<SWidget> Card = RenderedPlay::WithTag(Screen, TEXT("CourseLoadingCard"));
    TestTrue(TEXT("A course without a preview shows no card"), Card && Card->GetVisibility() == EVisibility::Collapsed);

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
    const TSharedRef<SCourseLoadingScreen> Loading = SNew(SCourseLoadingScreen).Info(Info).State(StateAt(ECourseLoadStage::Map, ELaunchMonitorConnectionState::Disconnected));
    TestEqual(TEXT("The level load shows a marquee"), Loading->GetPercent().IsSet(), GolfSettings::Get().ReducedMotion != 0);
    TestEqual(TEXT("The first stage is the level"), Loading->GetStatus().ToString(), FString(TEXT("Loading the course…")));
    TestEqual(TEXT("No monitor says so"), Loading->GetMonitor().ToString(), FString(TEXT("Launch monitor not connected")));
    const TSharedRef<FCourseLoadState> After = StateAt(ECourseLoadStage::Hole, ELaunchMonitorConnectionState::Disconnected);
    const TSharedRef<SCourseLoadingScreen> Settling = SNew(SCourseLoadingScreen).Info(Info).State(After);
    Settling->Tick(FGeometry(), 0.0, 0.016f);
    TestEqual(TEXT("A loaded level fills its half at once"), Settling->GetPercent().Get(0.0f), CourseLoad::FractionBefore(ECourseLoadStage::Hole), 1e-3f);
    TestEqual(TEXT("The hole stage names the first hole"), Settling->GetStatus().ToString(), FString(TEXT("Setting up hole 10…")));
    return true;
}

#endif
