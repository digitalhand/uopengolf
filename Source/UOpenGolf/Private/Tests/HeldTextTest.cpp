// SPDX-License-Identifier: MIT
#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "UI/Common/HeldText.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHeldTextTest, "UOpenGolf.Hud.HeldText",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FHeldTextTest::RunTest(const FString&)
{
    FHeldText Held;
    const FText First = Held.Get(TEXT(""));
    TestTrue(TEXT("An empty string shows no text"), First.IsEmpty());
    const FText Name = Held.Get(TEXT("Alex"));
    TestEqual(TEXT("A string shows as its text"), Name.ToString(), FString(TEXT("Alex")));
    // IdenticalTo without flags compares the text's data, so it holds only for the same text, not an equal one.
    TestTrue(TEXT("The same string gives the same text, not a new one"), Held.Get(TEXT("Alex")).IdenticalTo(Name));
    const FText Changed = Held.Get(TEXT("Sam"));
    TestEqual(TEXT("A new string shows at once"), Changed.ToString(), FString(TEXT("Sam")));
    TestFalse(TEXT("A new string gives a new text"), Changed.IdenticalTo(Name));
    TestTrue(TEXT("Going back to empty shows no text"), Held.Get(TEXT("")).IsEmpty());
    return true;
}
#endif
