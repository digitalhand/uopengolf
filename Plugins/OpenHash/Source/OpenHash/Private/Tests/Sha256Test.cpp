// SPDX-License-Identifier: MIT
// SHA-256 against the FIPS 180-4 example vectors, and of a file read in chunks.
#if WITH_DEV_AUTOMATION_TESTS
#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "OpenHash/Sha256.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOpenHashSha256Test, "OpenHash.Sha256",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FOpenHashSha256Test::RunTest(const FString&)
{
    auto Hex = [](const char* Text) { return OpenHash::Sha256Hex(TConstArrayView<uint8>(reinterpret_cast<const uint8*>(Text), FCStringAnsi::Strlen(Text))); };
    TestEqual(TEXT("Empty"), Hex(""), FString(TEXT("e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855")));
    TestEqual(TEXT("abc"), Hex("abc"), FString(TEXT("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad")));
    // Two blocks, so the length lands in the second.
    TestEqual(TEXT("56 bytes"), Hex("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq"),
        FString(TEXT("248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1")));
    TArray<uint8> Million;
    Million.Init('a', 1000000);
    TestEqual(TEXT("A million a's"), OpenHash::Sha256Hex(Million), FString(TEXT("cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0")));
    // Fed in uneven pieces, the digest is the same.
    OpenHash::FSha256 Pieces;
    for (int32 At = 0; At < Million.Num(); At += 777)
        Pieces.Update(Million.GetData() + At, FMath::Min(777, Million.Num() - At));
    TestEqual(TEXT("In pieces"), Pieces.FinalHex(), FString(TEXT("cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0")));
    const FString File = FPaths::ProjectSavedDir() / TEXT("Automation") / (FGuid::NewGuid().ToString() + TEXT(".bin"));
    TestTrue(TEXT("Write test file"), FFileHelper::SaveArrayToFile(Million, *File));
    TestEqual(TEXT("File hash matches"), OpenHash::Sha256OfFile(File), OpenHash::Sha256Hex(Million));
    IFileManager::Get().Delete(*File);
    TestTrue(TEXT("Missing file"), OpenHash::Sha256OfFile(File).IsEmpty());
    return true;
}
#endif
