// SPDX-License-Identifier: MIT
#if WITH_DEV_AUTOMATION_TESTS
#include "Algo/AnyOf.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Course/CourseDownloads.h"
#include "Course/CourseLoadingSubsystem.h"
#include "Course/GolfCourseSubsystem.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GolfCourseDefinition.h"
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Materials/MaterialInterface.h"
#include "OpenGolfTerrain.h"
#include "OpenGolfTurfStreamer.h"
#include "Tests/TestCourses.h"
#include "UOpenGolfGameMode.h"
#include "UOpenGolfPlayerController.h"
#include "UOpenGolfRange.h"

namespace
{
    /**
     * What a course drew without, by name. Content that neither the course pack nor the base game ships loads as
     * null, so this checks the terrain's surface presets and their materials, and every material slot of the rendered
     * meshes a course build generated (ground squares, lakes, baked vegetation). Any course, not only Hunter Ranch.
     */
    TArray<FString> UnresolvedCourseContent(UWorld& W, const AOpenGolfTerrainArea& Terrain)
    {
        const UOpenGolfTerrainDefinition* Definition = Terrain.Definition;
        if (!Definition)
            return {TEXT("the terrain definition")};
        TArray<FString> Missing;
        auto CheckPreset = [&Missing](const UOpenGolfSurfacePreset* Preset, const FString& Where)
        {
            if (!Preset)
                Missing.Add(Where + TEXT(": surface preset"));
            else if (!Preset->Material)
                Missing.Add(Where + TEXT(": material of ") + Preset->GetName());
        };
        CheckPreset(Definition->DefaultSurface, TEXT("default surface"));
        for (const FOpenGolfTerrainRegion& Region : Definition->Regions)
            CheckPreset(Region.Surface, Region.Name.ToString());
        for (TActorIterator<AActor> It(&W); It; ++It)
        {
            if (!It->ActorHasTag(AOpenGolfTerrainArea::GeneratedTag))
                continue;
            TInlineComponentArray<UStaticMeshComponent*> Meshes(*It);
            for (const UStaticMeshComponent* Mesh : Meshes)
            {
                if (!Mesh->ShouldRender())
                    continue;
                if (!Mesh->GetStaticMesh())
                {
                    Missing.Add(It->GetName() + TEXT(": mesh"));
                    continue;
                }
                for (int32 Slot = 0; Slot < Mesh->GetNumMaterials(); ++Slot)
                    if (!Mesh->GetMaterial(Slot))
                        Missing.Add(FString::Printf(TEXT("%s: material %d"), *Mesh->GetStaticMesh()->GetName(), Slot));
            }
        }
        return Missing;
    }

    /**
     * One step of the packaged download check, run in a fresh game process each time (check_course_install.py):
     * absent, install (then play at once, without a restart), play (offline, next start), update (download a catalog
     * version for the next start) and remove. With -CourseTestVersion=, play also checks which version is installed.
     */
    class FCheckCourseDownload : public IAutomationLatentCommand
    {
    public:
        FCheckCourseDownload(FAutomationTestBase* Owner, FString InAction, FString InVersion)
            : Test(Owner), Action(MoveTemp(InAction)), ExpectedVersion(MoveTemp(InVersion))
        {
            FParse::Value(FCommandLine::Get(), TEXT("CourseTestId="), Id);
            FParse::Value(FCommandLine::Get(), TEXT("CourseTestDefinition="), Definition);
            FParse::Value(FCommandLine::Get(), TEXT("CourseTestHoles="), ExpectedHoles);
        }

        virtual bool Update() override
        {
            if (GetCurrentRunTime() > 120)
            {
                Test->AddError(TEXT("Timed out checking the packaged course."));
                return true;
            }
            for (const auto& Context : GEngine->GetWorldContexts())
            {
                UWorld* W = Context.World();
                if (!W || W->WorldType != EWorldType::Game || !W->HasBegunPlay())
                    continue;
                auto* Library = W->GetGameInstance()->GetSubsystem<UCourseDownloads>();
                auto* Courses = W->GetGameInstance()->GetSubsystem<UGolfCourseSubsystem>();
                if (!Courses->IsLoaded())
                    return false;
                return Check(*W, *Library, *Courses);
            }
            return false;
        }

    private:
        FString Id = TEXT("HunterRanch");
        FString Definition = TestCourses::HunterPath;
        int32 ExpectedHoles = 0;

        bool Check(UWorld& W, UCourseDownloads& Library, UGolfCourseSubsystem& Courses)
        {
            const auto* Course = UGolfCourseSubsystem::FindCourse(TEXT("?Course=") + FSoftObjectPath(Definition).GetAssetName());
            if (Course && !Test->TestEqual(TEXT("Registered course definition"), Course->GetPathName(), Definition))
                return true;
            if (Action == TEXT("absent"))
            {
                Test->TestFalse(TEXT("Pack is absent"), Library.IsInstalled(Id));
                Test->TestNull(TEXT("Selected course is absent from the base game"), Course);
                return true;
            }
            if (Action == TEXT("install"))
                return Install(W, Library, Courses, Course);
            if (Action == TEXT("remove-incompatible"))
            {
                if (Library.Busy()) return false;
                Test->TestNull(TEXT("Incompatible definition stays unmounted"), Course);
                Test->TestTrue(TEXT("Offline browser has the incompatible receipt"), Library.IncompatiblePacks().Contains(Id));
                Library.Uninstall(Id);
                Test->TestFalse(TEXT("Incompatible pack removed"), Library.IsInstalled(Id));
                return true;
            }
            if (!Test->TestNotNull(TEXT("Installed course resolves offline"), Course))
                return true;
            if (Action == TEXT("update"))
                return Update(Library, Courses, *Course);
            if (!ExpectedVersion.IsEmpty())
            {
                const FCoursePack* Pack = Library.Local().Find(Id);
                Test->TestEqual(TEXT("The installed version is the one expected"), Pack ? Pack->Version : FString(), ExpectedVersion);
            }
            if (Action == TEXT("remove"))
            {
                Library.Uninstall(Id);
                Test->TestFalse(TEXT("Uninstalled course leaves the list at once"), Courses.GetCourses().Contains(Course));
                Test->AddInfo(Library.Message());
                return true;
            }
            if (Action == TEXT("play"))
            {
                if (Step == 0)
                {
                    if (Library.Busy())
                        return false;
                    Test->TestTrue(TEXT("Course preview is loaded on startup before reinstall"), Course->Preview.IsValid());
                    Library.Uninstall(Id);
                    Test->TestTrue(TEXT("Removed pack offers a local reinstall offline"), Library.PendingRemovals().Contains(Id));
                    Test->TestFalse(TEXT("Removed pack leaves the playable list"), Courses.GetCourses().Contains(Course));
                    Library.Install(Id);
                    Test->TestFalse(TEXT("Reinstall clears pending removal"), Library.IsPendingRemoval(Id));
                    Test->TestTrue(TEXT("Reinstalled course is available immediately"), Courses.GetCourses().Contains(Course));
                    Test->TestTrue(TEXT("The installed receipt is available"), Library.IsInstalled(Id));
                    ++Step;
                }
                return Play(W, *Course);
            }
            return true;
        }

        bool Install(UWorld& W, UCourseDownloads& Library, UGolfCourseSubsystem& Courses, const UGolfCourseDefinition* Course)
        {
            if (Step == 0)
            {
                Library.Refresh();
                ++Step;
                return false;
            }
            if (Library.Busy())
                return false;
            if (Step == 1)
            {
                if (!Test->TestNotNull(TEXT("Public catalog lists the selected course"), Library.FindEntry(Id)))
                    return true;
                Library.Install(Id);
                ++Step;
                return false;
            }
            if (Step == 2)
            {
                Test->AddInfo(Library.Message());
                if (!Test->TestTrue(TEXT("Pack installed"), Library.IsInstalled(Id)) ||
                    !Test->TestNotNull(TEXT("Installed course plays without a restart"), Course))
                    return true;
                Test->TestTrue(TEXT("Installed course joins the list"), Courses.GetCourses().Contains(Course));
                ++Step;
            }
            return Play(W, *Course);
        }

        /** Downloads the catalog's version of an installed, mounted course; it is opened at the next start. */
        bool Update(UCourseDownloads& Library, UGolfCourseSubsystem& Courses, const UGolfCourseDefinition& Course)
        {
            if (Step == 0)
            {
                Library.Refresh();
                ++Step;
                return false;
            }
            if (Library.Busy())
                return false;
            const FCoursePack* Entry = Library.FindEntry(Id);
            if (Step == 1)
            {
                if (!Test->TestNotNull(TEXT("The catalog lists an update"), Entry))
                    return true;
                Test->TestFalse(TEXT("The update is a new version"), Library.IsCurrent(*Entry));
                Library.Install(Id);
                ++Step;
                return false;
            }
            Test->AddInfo(Library.Message());
            Test->TestTrue(TEXT("The update is downloaded for the next start"), Entry && Library.IsCurrent(*Entry));
            Test->TestNotNull(TEXT("The mounted card keeps its actions after staging"), Library.FindInstalledDefinition(Course.GetPathName()));
            Library.Uninstall(Id);
            Test->TestFalse(TEXT("Removal hides the mounted revision"), Courses.GetCourses().Contains(&Course));
            Library.Install(Id);
            Test->TestTrue(TEXT("Reinstall restores the mounted revision"), Courses.GetCourses().Contains(&Course));
            Test->TestFalse(TEXT("Reinstall clears the removal marker"), Library.IsPendingRemoval(Id));
            Test->TestTrue(TEXT("The staged update survives reinstall"), Entry && Library.IsCurrent(*Entry));
            return true;
        }

        bool Play(UWorld& W, const UGolfCourseDefinition& Course)
        {
            if (!bStarted)
            {
                auto* Controller = Cast<AUOpenGolfPlayerController>(W.GetFirstPlayerController());
                if (!Controller)
                    return false;
                OpenGolfPlay::FOpenGolfRoundSetup Setup;
                if (!Test->TestTrue(TEXT("First hole has tees"), !Course.Layout.IsEmpty() && !Course.Layout[0].Tees.IsEmpty()))
                    return true;
                Setup.TeeIndex = Course.Layout[0].Tees.Num() - 1;
                Controller->StartCourse(Course, Setup);
                const UCourseLoadingSubsystem* Loading = Controller->GetGameInstance()->GetSubsystem<UCourseLoadingSubsystem>();
                Test->TestTrue(TEXT("The loading screen covers the course load"), Loading && Loading->IsShowing());
                // A course installed a moment ago loads its preview in the background; the loading screen still shows it.
                Test->TestTrue(TEXT("Course preview is loaded when the round starts"), Course.Preview.IsValid());
                Test->TestFalse(TEXT("The engine's corner text is hidden while the game runs"), GAreScreenMessagesEnabled);
                bStarted = true;
                return false;
            }
            auto* Mode = W.GetAuthGameMode<AUOpenGolfGameMode>();
            if (!Mode || Mode->GetCourse() != &Course)
                return false;
            // The screen closes on its own once the course has settled (at most CourseLoad::PostLoadCapS after the level loads).
            if (const UCourseLoadingSubsystem* Loading = W.GetGameInstance()->GetSubsystem<UCourseLoadingSubsystem>(); Loading && Loading->IsShowing())
                return false;
            if (ExpectedHoles > 0)
                Test->TestEqual(TEXT("Downloaded hole count matches the recipe"), Course.Layout.Num(), ExpectedHoles);
            Test->TestEqual(TEXT("Selected tee loaded"), Mode->GetHoleLengthM(), Course.Layout[0].Tees.Last().PublishedYards * 0.9144f);
            Test->TestTrue(TEXT("Ball starts on the tee"), Mode->IsBallOnTee());
            const AOpenGolfTerrainArea* Terrain = Mode->GetRange() ? Mode->GetRange()->Terrain.Get() : nullptr;
            if (Test->TestNotNull(TEXT("Downloaded course has its terrain"), Terrain))
            {
                const TArray<FString> Missing = UnresolvedCourseContent(W, *Terrain);
                if (!Missing.IsEmpty())
                    Test->AddError(FString::Printf(TEXT("%d course references do not load (not in the pack or the base game), such as %s"),
                        Missing.Num(), *FString::Join(TArrayView<const FString>(Missing).Left(10), TEXT("; "))));
                // A course whose blades are placed while playing: its presets come from the base game, and the loading
                // screen waited for the blades round the first tee.
                if (!Terrain->TurfPresets.IsEmpty())
                {
                    Test->TestFalse(TEXT("The course's blade presets load"),
                        Algo::AnyOf(Terrain->TurfPresets, [](const TObjectPtr<UOpenGolfVegetationPreset>& Preset) { return !Preset; }));
                    int32 Blades = 0, Unresolved = 0;
                    for (TActorIterator<AActor> It(&W); It; ++It)
                    {
                        if (!It->ActorHasTag(FOpenGolfTurfStreamer::ActorTag))
                            continue;
                        TInlineComponentArray<UInstancedStaticMeshComponent*> Meshes(*It);
                        for (const UInstancedStaticMeshComponent* Mesh : Meshes)
                        {
                            Blades += Mesh->GetInstanceCount();
                            Unresolved += !Mesh->GetStaticMesh() || Algo::AnyOf(Mesh->GetMaterials(), [](const UMaterialInterface* Material) { return !Material; });
                        }
                    }
                    Test->AddInfo(FString::Printf(TEXT("Blades placed round the first tee: %d, from %d presets"), Blades, Terrain->TurfPresets.Num()));
                    Test->TestTrue(TEXT("Blades are placed round the first tee"), Blades > 0);
                    Test->TestEqual(TEXT("Every placed blade component has its mesh and materials"), Unresolved, 0);
                }
            }
            return true;
        }

        FAutomationTestBase* Test;
        FString Action;
        FString ExpectedVersion;
        int32 Step = 0;
        bool bStarted = false;
    };
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCourseDownloadTest,"UOpenGolf.Course.PackagedDownload",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FCourseDownloadTest::RunTest(const FString&)
{
    FString Action;
    if (!FParse::Value(FCommandLine::Get(),TEXT("CourseTestAction="),Action))
    {
        AddInfo(TEXT("Supply -CourseTestAction=absent, install, play, update or remove for the packaged course test."));
        return true;
    }
    FString Version;
    FParse::Value(FCommandLine::Get(), TEXT("CourseTestVersion="), Version);
    FAutomationTestFramework::Get().EnqueueLatentCommand(MakeShared<FCheckCourseDownload>(this, Action, Version));
    return true;
}
#endif
