// SPDX-License-Identifier: MIT
// An avatar whose texture is missing (a build that left the avatars out) is looked for once, not on every request:
// the menus and the round's seats ask for the player's avatar each time they are drawn.
#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Engine/Texture2D.h"
#include "Profile/AvatarCatalog.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAvatarLookupTest, "UOpenGolf.Profile.AvatarLookups",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAvatarLookupTest::RunTest(const FString&)
{
    // Not in the catalogue, so its texture does not exist; static, so the lookup cache keys on one address.
    static constexpr AvatarCatalog::FAvatar Missing{TEXT("NotImportedForTest"), TEXT("Not imported")};
    int32 Lookups = 0;
    auto Count = [&](const FSoftObjectPath& Path) -> UObject*
    {
        ++Lookups;
        TestEqual(TEXT("The lookup names the avatar's texture"), Path, AvatarCatalog::TexturePath(Missing));
        return nullptr;
    };
    for (int32 Request = 0; Request < 3; ++Request)
        TestNull(TEXT("A missing texture gives no texture"), AvatarCatalog::LoadTexture(Missing, Count));
    TestEqual(TEXT("A missing texture is looked for once"), Lookups, 1);

    // A texture that is found is kept while something holds it, and found again after it is released.
    static constexpr AvatarCatalog::FAvatar Found{TEXT("FoundForTest"), TEXT("Found")};
    UTexture2D* Texture = NewObject<UTexture2D>(GetTransientPackage());
    Lookups = 0;
    auto Give = [&](const FSoftObjectPath&) -> UObject* { ++Lookups; return Texture; };
    TestTrue(TEXT("A found texture is given"), AvatarCatalog::LoadTexture(Found, Give) == Texture);
    TestTrue(TEXT("It is given again"), AvatarCatalog::LoadTexture(Found, Give) == Texture);
    TestEqual(TEXT("A found texture is looked for once"), Lookups, 1);
    return true;
}
#endif
