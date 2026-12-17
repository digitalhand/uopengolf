// SPDX-License-Identifier: MIT
// Settings › Game of SMainMenu: how play runs, as opposed to who is playing (Player). The round's starting choices,
// the fairway speed and Training's wind, then the play assists.
#include "UI/Menu/MainMenu.h"
#include "Course/RoundConditions.h"
#include "GolfCourseDefinition.h"
#include "Play/OpenGolfFastForward.h"
#include "UOpenGolfGameMode.h"
#include "UOpenGolfPlayerController.h"
#include "Engine/World.h"
#include "Widgets/SBoxPanel.h"

namespace
{
    /** The game mode of a course round; null in Training. */
    AUOpenGolfGameMode* RoundMode(const AUOpenGolfPlayerController* Controller)
    {
        const UWorld* World = Controller ? Controller->GetWorld() : nullptr;
        AUOpenGolfGameMode* Mode = World ? World->GetAuthGameMode<AUOpenGolfGameMode>() : nullptr;
        return Mode && Mode->GetCourse() ? Mode : nullptr;
    }
}

void SMainMenu::BuildGame(TSharedRef<SVerticalBox> Rows)
{
    using P = GolfSettings::FPreferences;
    if (RoundMode(Controller.Get()))
    {
        // In a round the row shows the round's Gimmie; a change applies to it from the next putt and starts new rounds.
        AddChoice(Rows, TEXT("Gimmie radius"), TEXT("This round from the next putt, and the starting choice for new rounds: on the green, inside the ring adds one conceded putt."),
            {TEXT("Off"), TEXT("3 ft"), TEXT("6 ft")}, {0, 3, 6},
            [this]
            {
                const AUOpenGolfGameMode* Mode = RoundMode(Controller.Get());
                return Mode ? Mode->GetRoundSetup().AppliedGimmieFeet() : Prefs.GimmieFeet;
            },
            [this](int32 Feet)
            {
                if (AUOpenGolfGameMode* Mode = RoundMode(Controller.Get()))
                    Mode->SetRoundGimmie(Feet);
                Prefs.GimmieFeet = Feet;
                SaveNow();
            });
    }
    else
        AddPreference(Rows, TEXT("Gimmie radius"), TEXT("Starting choice for new rounds: on the green, inside the ring adds one conceded putt."), &P::GimmieFeet,
            {TEXT("Off"), TEXT("3 ft"), TEXT("6 ft")}, {0, 3, 6});
    AddPreference(Rows, TEXT("Stimp"), TEXT("Green speed for Training and the starting choice for new rounds. Higher stimp means faster greens."), &P::Stimp,
        {TEXT("8 ft"), TEXT("9 ft"), TEXT("10 ft"), TEXT("11 ft"), TEXT("12 ft"), TEXT("13 ft"), TEXT("14 ft"), TEXT("15 ft")}, {8, 9, 10, 11, 12, 13, 14, 15});
    AddPreference(Rows, TEXT("Fairway speed"), TEXT("Fairway speed for Training and the starting choice for new rounds."), &P::FairwayStimpTenths,
        {TEXT("2.5 ft"), TEXT("3.0 ft"), TEXT("3.5 ft"), TEXT("4.0 ft"), TEXT("4.5 ft"), TEXT("5.0 ft"), TEXT("5.5 ft"), TEXT("6.0 ft")}, {25, 30, 35, 40, 45, 50, 55, 60});
    // In a round the wind is the round's own, shown but not changed here.
    if (const AUOpenGolfGameMode* Mode = RoundMode(Controller.Get()))
        AddChoice(Rows, TEXT("Wind"), FString::Printf(TEXT("Random for each round and fixed over the course; read against hole %d's tee shot."), Mode->GetHoleNumber()),
            {Mode->GetCourse() ? RoundConditions::WindLabel(Mode->GetRoundSetup(), *Mode->GetCourse(), Mode->GetHoleLayoutIndex()) : FString()}, {0},
            [] { return 0; }, [](int32) {}, false);
    else
        AddPreference(Rows, TEXT("Wind"), TEXT("Starting wind speed for Training."), &P::WindMph,
            {TEXT("Course default"), TEXT("Calm"), TEXT("Light (5 mph)"), TEXT("Moderate (10 mph)"), TEXT("Strong (20 mph)")}, {-1, 0, 5, 10, 20});

    // The play assists.
    AddPreference(Rows, TEXT("Auto club"), TEXT("Course rounds pick a club from the lie and the distance to the pin."), &P::AutoClub,
        {TEXT("Off"), TEXT("On")}, {0, 1});
    AddPreference(Rows, TEXT("Auto tee delay"), TEXT("After the next shot stops. Manual uses R to reset."), &P::AutoTee,
        {TEXT("3 seconds"), TEXT("5 seconds"), TEXT("8 seconds"), TEXT("Manual")}, {3, 5, 8, 0});
    // Off, then every delay the shared rule allows, in its steps.
    TArray<FString> SkipLabels = {TEXT("Off")};
    TArray<int32> SkipValues = {0};
    for (double Seconds = OpenGolfPlay::AutoSkipMinSeconds; Seconds <= OpenGolfPlay::AutoSkipMaxSeconds + 1e-6; Seconds += OpenGolfPlay::AutoSkipStepSeconds)
    {
        SkipLabels.Add(FString::SanitizeFloat(Seconds, 0) + TEXT(" seconds"));
        SkipValues.Add(FMath::RoundToInt(Seconds * 10.0));
    }
    AddPreference(Rows, TEXT("Auto fast-forward"), TEXT("Skip a long roll to where the ball stops after this long on the ground. Never on the green."),
        &P::AutoFastForwardTenths, SkipLabels, SkipValues);
    // Each choice names the unit it shows, from Settings › Player's Putting and Distance units.
    AddPreference(Rows, TEXT("Green distances"), TEXT("Shot results, distance to the pin and the map's distances while putting."), &P::GreenUnits,
        {Prefs.PuttingUnits ? TEXT("Meters") : TEXT("Feet"), Prefs.DistanceUnits ? TEXT("Meters") : TEXT("Yards")}, {0, 1});

    Disabled(Rows, TEXT("Mulligans"), TEXT("This gameplay setting is not implemented yet."));
}
